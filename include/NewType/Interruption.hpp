#pragma once

#include <atomic>
#include <exception>

namespace NewType {

// Thrown by a computation that was asked to stop. Its operands keep their values.
class Interrupted : public std::exception {
public:
    [[nodiscard]] const char* what() const noexcept override { return "NewType: the computation was interrupted"; }
};

// The function that the long computations call now and then, each on its own thread, and that stops them by throwing
// Interrupted or any other exception. nullptr, as at the start, for none.
using InterruptionCheck = void (*)();
void setInterruptionCheck(InterruptionCheck check) noexcept;

}

namespace NewType::Internal {

extern std::atomic<InterruptionCheck> interruptionCheck;

// Throws Interrupted on a thread that helps a computation given up by the others, one of their tasks having failed.
void stopIfGivenUp();

// A place where a computation may stop: the allocations, the tasks of the threads, the calls of the functions of the
// language, the streams.
inline void stopIfInterrupted()
{
    if (const InterruptionCheck check = interruptionCheck.load(std::memory_order_relaxed)) [[unlikely]] {
        check();
    }
    stopIfGivenUp();
}

}
