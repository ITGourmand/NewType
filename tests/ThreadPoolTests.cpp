#include "NewType/ThreadPool.hpp"

#include "tools/Testing.hpp"

#include <atomic>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace NewType::Internal;

TEST_CASE(threadPoolRunsEveryTaskOnce)
{
    for (std::size_t taskCount : {0u, 1u, 2u, 3u, 7u, 64u, 1000u}) {
        std::vector<std::atomic<int>> runs(taskCount);
        runInParallel(taskCount, [&](std::size_t index) { runs[index].fetch_add(1); });
        for (std::size_t index = 0; index < taskCount; ++index) {
            Testing::expectEqual(runs[index].load(), 1);
        }
    }
    Testing::expectTrue(parallelism() >= 1, "parallelism() >= 1");
}

TEST_CASE(threadPoolRunsNestedTasks)
{
    std::atomic<std::size_t> innerRuns{0};
    runInParallel(8, [&](std::size_t) {
        runInParallel(8, [&](std::size_t) {
            runInParallel(4, [&](std::size_t) { innerRuns.fetch_add(1); });
        });
    });
    Testing::expectEqual(innerRuns.load(), std::size_t{256});
}

TEST_CASE(threadPoolRethrowsTheFirstFailure)
{
    std::atomic<std::size_t> runs{0};
    Testing::expectThrows<std::runtime_error>(
        [&] {
            runInParallel(50, [&](std::size_t index) {
                runs.fetch_add(1);
                if (index == 10) {
                    throw std::runtime_error("task 10 failed");
                }
            });
        },
        "a failing task");
    Testing::expectTrue(runs.load() >= 1 && runs.load() <= 50, "the tasks ran at most once");
    std::atomic<std::size_t> laterRuns{0};
    runInParallel(20, [&](std::size_t) { laterRuns.fetch_add(1); });
    Testing::expectEqual(laterRuns.load(), std::size_t{20});
}

TEST_CASE(threadPoolLimitedToOneThreadStaysOnTheCaller)
{
    limitParallelism(1);
    const std::thread::id caller = std::this_thread::get_id();
    std::atomic<bool> allOnCaller{true};
    runInParallel(100, [&](std::size_t) {
        if (std::this_thread::get_id() != caller) {
            allOnCaller = false;
        }
    });
    limitParallelism(0);
    Testing::expectTrue(allOnCaller.load(), "every task ran on the caller");
    Testing::expectEqual(parallelism() >= 1, true);
}
