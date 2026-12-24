#pragma once

#include <cstdint>

namespace Testing {

// The test program allocates through the operator new of FailingAllocations.cpp, which counts the allocations and makes
// one of them fail on demand. False where the program already has another operator new.
[[nodiscard]] bool canAllocationsFail() noexcept;
[[nodiscard]] std::int64_t allocationCount() noexcept;
// The blocks allocated and not freed yet.
[[nodiscard]] std::int64_t blocksInUse() noexcept;

enum class Shortage {
    OneAllocation,
    EveryAllocationFromThere,
};

// While it lives, the allocation of this rank, 1 for the next one, throws std::bad_alloc.
class FailingAllocation {
public:
    explicit FailingAllocation(std::int64_t rank, Shortage shortage = Shortage::OneAllocation) noexcept;
    ~FailingAllocation();
    FailingAllocation(const FailingAllocation&) = delete;
    FailingAllocation& operator=(const FailingAllocation&) = delete;
};

}
