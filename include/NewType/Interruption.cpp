#include "NewType/Interruption.hpp"

namespace NewType {

constinit std::atomic<InterruptionCheck> Internal::interruptionCheck{nullptr};

void setInterruptionCheck(InterruptionCheck check) noexcept { Internal::interruptionCheck.store(check, std::memory_order_relaxed); }

}
