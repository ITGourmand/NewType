#include "NewType/ThreadPool.hpp"

#include "NewType/Allocator.hpp"
#include "NewType/Interruption.hpp"

#include <algorithm>
#include <atomic>
#include <exception>

// Without threads: Emscripten without -pthread, MinGW with the win32 thread model, or NEWTYPE_NO_THREADS.
#if defined(NEWTYPE_NO_THREADS) || (defined(__GLIBCXX__) && !defined(_GLIBCXX_HAS_GTHREADS)) || (defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__))
#define NEWTYPE_SEQUENTIAL 1
#else
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>
#include <utility>
#include <vector>
#if defined(__unix__) || defined(__APPLE__)
#define NEWTYPE_PROCESSES_FORK 1
#include <pthread.h>
#endif
#if defined(__x86_64__) || defined(__i386__)
#include <immintrin.h>
#endif
#endif

namespace NewType::Internal {

namespace {

std::atomic<std::size_t> parallelismLimit{0};

#if defined(NEWTYPE_SEQUENTIAL)

std::size_t availableThreads() noexcept { return 1; }

#else

// Falling asleep and being woken take a thread about this long: it first looks for as long whether what it waits for comes.
constexpr std::chrono::microseconds watchDuration{40};

void relax() noexcept
{
#if defined(__x86_64__) || defined(__i386__)
    _mm_pause();
#elif defined(__aarch64__)
    __asm__ __volatile__("isb");
#endif
}

// Returns whether the condition was seen true.
template <class Condition>
bool watchFor(const Condition& condition) noexcept
{
    constexpr int looksBetweenTimes = 32;
    const auto end = std::chrono::steady_clock::now() + watchDuration;
    do {
        for (int look = 0; look < looksBetweenTimes; ++look) {
            if (condition()) {
                return true;
            }
            relax();
        }
    } while (std::chrono::steady_clock::now() < end);
    return false;
}

class ParallelJob;

// The job whose tasks the thread runs, null outside of them.
constinit thread_local const ParallelJob* currentJob = nullptr;

class ParallelJob {
public:
    ParallelJob(FunctionReference<void(std::size_t)> task, std::size_t taskCount, std::size_t helperLimit) noexcept
        : helperLimit(helperLimit)
        , task(task)
        , taskCount(taskCount)
        , outerJob(currentJob)
    {
    }

    // Claims and runs tasks until none is left. After a task failed, the others are claimed but not run, and those in
    // progress on other threads stop at the first place where they may.
    void runAvailableTasks() noexcept
    {
        const ParallelJob* const previousJob = std::exchange(currentJob, this);
        for (std::size_t index = nextIndex.fetch_add(1, std::memory_order_relaxed); index < taskCount; index = nextIndex.fetch_add(1, std::memory_order_relaxed)) {
            if (!failed.load(std::memory_order_relaxed)) {
                try {
                    stopIfInterrupted();
                    task(index);
                } catch (...) {
                    if (!failed.exchange(true, std::memory_order_acq_rel)) {
                        firstException = std::current_exception();
                    }
                }
            }
        }
        currentJob = previousJob;
    }

    // Whether a task has failed here or in one of the jobs that wait for this one.
    [[nodiscard]] bool isGivenUp() const noexcept
    {
        for (const ParallelJob* job = this; job != nullptr; job = job->outerJob) {
            if (job->failed.load(std::memory_order_relaxed)) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool hasTasksToClaim() const noexcept { return nextIndex.load(std::memory_order_relaxed) < taskCount; }

    void rethrowFirstException() const
    {
        if (firstException) {
            std::rethrow_exception(firstException);
        }
    }

    // Changes under the mutex of the pool, which outlives every job.
    std::atomic<std::size_t> helperCount{0};
    const std::size_t helperLimit;

private:
    FunctionReference<void(std::size_t)> task;
    const std::size_t taskCount;
    // One of its tasks made this job, and waits for it.
    const ParallelJob* const outerJob;
    std::atomic<std::size_t> nextIndex{0};
    std::atomic<bool> failed{false};
    std::exception_ptr firstException;
};

// Workers wait until a job is posted, watchful for a moment then asleep, help the latest job that still has tasks, and
// live until the process ends.
class WorkerPool {
public:
    explicit WorkerPool(std::size_t wantedWorkerCount)
    {
        try {
            workers.reserve(wantedWorkerCount);
            for (std::size_t index = 0; index < wantedWorkerCount; ++index) {
                workers.emplace_back([this] { work(); });
                ++startedWorkerCount;
            }
        } catch (const std::exception&) {
            // Without threads or memory for the others, the workers that started are enough.
        }
    }

    [[nodiscard]] std::size_t workerCount() const noexcept { return startedWorkerCount; }

    void post(ParallelJob& job)
    {
        std::size_t wakeUpCount = 0;
        {
            const std::lock_guard lock(mutex);
            jobs.push_back(&job);
            wakeUpCount = std::min(sleepingWorkerCount, job.helperLimit - std::min(job.helperLimit, watchfulWorkerCount));
        }
        postedJobCount.fetch_add(1, std::memory_order_release);
        for (; wakeUpCount > 0; --wakeUpCount) {
            jobPosted.notify_one();
        }
    }

    // No worker starts helping the job after this, and the ones helping have finished their tasks when it returns:
    // once the caller ran out of tasks to claim, every task has run.
    void withdraw(ParallelJob& job)
    {
        {
            const std::lock_guard lock(mutex);
            std::erase(jobs, &job);
        }
        const auto isAlone = [&] { return job.helperCount.load(std::memory_order_acquire) == 0; };
        if (!watchFor(isAlone)) {
            std::unique_lock lock(mutex);
            helperLeft.wait(lock, isAlone);
        }
    }

private:
    void work()
    {
        for (;;) {
            ParallelJob* const job = nextJobToHelp();
            job->runAvailableTasks();
            giveBackFreeBlocks();
            bool isLastHelper = false;
            {
                const std::lock_guard lock(mutex);
                if (!job->hasTasksToClaim()) {
                    std::erase(jobs, job);
                }
                isLastHelper = job->helperCount.fetch_sub(1, std::memory_order_release) == 1;
            }
            if (isLastHelper) {
                helperLeft.notify_all();
            }
        }
    }

    ParallelJob* nextJobToHelp()
    {
        std::unique_lock lock(mutex);
        ParallelJob* job = jobToHelp();
        if (job == nullptr) {
            ++watchfulWorkerCount;
            do {
                const std::size_t knownJobCount = postedJobCount.load(std::memory_order_relaxed);
                lock.unlock();
                const bool isPosted = watchFor([&] { return postedJobCount.load(std::memory_order_acquire) != knownJobCount; });
                lock.lock();
                job = jobToHelp();
                if (!isPosted) {
                    break;
                }
            } while (job == nullptr);
            --watchfulWorkerCount;
        }
        if (job == nullptr) {
            ++sleepingWorkerCount;
            jobPosted.wait(lock, [&] {
                job = jobToHelp();
                return job != nullptr;
            });
            --sleepingWorkerCount;
        }
        job->helperCount.fetch_add(1, std::memory_order_relaxed);
        return job;
    }

    // The latest job is preferred: it is the innermost when tasks nest.
    ParallelJob* jobToHelp() const noexcept
    {
        for (auto job = jobs.rbegin(); job != jobs.rend(); ++job) {
            if ((*job)->hasTasksToClaim() && (*job)->helperCount.load(std::memory_order_relaxed) < (*job)->helperLimit) {
                return *job;
            }
        }
        return nullptr;
    }

    std::mutex mutex;
    std::condition_variable jobPosted;
    std::condition_variable helperLeft;
    std::vector<ParallelJob*> jobs;
    std::size_t watchfulWorkerCount = 0;
    std::size_t sleepingWorkerCount = 0;
    std::atomic<std::size_t> postedJobCount{0};
    std::vector<std::thread> workers;
    std::size_t startedWorkerCount = 0;
};

// The pool of the process, made at the first need. Never destroyed: joining threads while the process exits can
// deadlock, on Windows above all.
std::mutex poolCreation;
constinit std::atomic<WorkerPool*> poolOfTheProcess{nullptr};

// fork() copies the pool without its workers, and with its mutex locked if a worker held it at that time: the child
// process makes a pool of its own.
void renewPoolInChildProcesses()
{
#if defined(NEWTYPE_PROCESSES_FORK)
    [[maybe_unused]] static const int registered = pthread_atfork(
        [] { poolCreation.lock(); },
        [] { poolCreation.unlock(); },
        [] {
            poolOfTheProcess.store(nullptr, std::memory_order_relaxed);
            poolCreation.unlock();
        });
#endif
}

WorkerPool& sharedPool()
{
    WorkerPool* current = poolOfTheProcess.load(std::memory_order_acquire);
    if (current == nullptr) {
        const std::lock_guard lock(poolCreation);
        current = poolOfTheProcess.load(std::memory_order_relaxed);
        if (current == nullptr) {
            renewPoolInChildProcesses();
            const unsigned hardwareThreads = std::thread::hardware_concurrency();
            current = new WorkerPool(hardwareThreads > 1 ? std::min<std::size_t>(hardwareThreads - 1, 255) : 0);
            poolOfTheProcess.store(current, std::memory_order_release);
        }
    }
    return *current;
}

std::size_t availableThreads() noexcept
{
    try {
        return sharedPool().workerCount() + 1;
    } catch (const std::bad_alloc&) {
        return 1;
    }
}

#endif

}

std::size_t parallelism() noexcept
{
    const std::size_t limit = parallelismLimit.load(std::memory_order_relaxed);
    const std::size_t available = availableThreads();
    return limit == 0 ? available : std::min(limit, available);
}

void limitParallelism(std::size_t threadCount) noexcept { parallelismLimit.store(threadCount, std::memory_order_relaxed); }

void stopIfGivenUp()
{
#if !defined(NEWTYPE_SEQUENTIAL)
    if (currentJob != nullptr && currentJob->isGivenUp()) {
        throw Interrupted();
    }
#endif
}

void runInParallel(std::size_t taskCount, FunctionReference<void(std::size_t)> task)
{
    const std::size_t threadCount = std::min(parallelism(), taskCount);
    if (threadCount <= 1) {
        for (std::size_t index = 0; index < taskCount; ++index) {
            stopIfInterrupted();
            task(index);
        }
        return;
    }
#if !defined(NEWTYPE_SEQUENTIAL)
    WorkerPool& pool = sharedPool();
    ParallelJob job(task, taskCount, threadCount - 1);
    pool.post(job);
    job.runAvailableTasks();
    pool.withdraw(job);
    job.rethrowFirstException();
#endif
}

}
