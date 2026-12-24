#pragma once

#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>

namespace NewType::Internal {

// A callable passed down without copy or allocation; it must outlive the call that receives it.
template <class Signature>
class FunctionReference;

template <class Result, class... Arguments>
class FunctionReference<Result(Arguments...)> {
public:
    template <class Callable>
        requires(!std::is_same_v<std::remove_cvref_t<Callable>, FunctionReference>)
    FunctionReference(Callable&& callable) noexcept
        : object(const_cast<void*>(static_cast<const void*>(std::addressof(callable))))
        , call([](void* object, Arguments... arguments) -> Result { return (*static_cast<std::remove_reference_t<Callable>*>(object))(std::forward<Arguments>(arguments)...); })
    {
    }

    Result operator()(Arguments... arguments) const { return call(object, std::forward<Arguments>(arguments)...); }

private:
    void* object;
    Result (*call)(void*, Arguments...);
};

// Runs task(index) for every index below taskCount on the calling thread and on the workers of a shared pool,
// then rethrows the first exception of a task, if any: the other tasks stop where they may be interrupted. A task may
// call runInParallel again: its caller runs the new tasks itself when no worker is free, so nesting never waits on a
// busy pool.
void runInParallel(std::size_t taskCount, FunctionReference<void(std::size_t)> task);

// Threads that runInParallel may use, the caller included: 1 where the platform has none.
[[nodiscard]] std::size_t parallelism() noexcept;

// Uses at most threadCount threads, the caller included; 0 lifts the limit. For the tests and the measures.
void limitParallelism(std::size_t threadCount) noexcept;

}
