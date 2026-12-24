#include "FailingAllocations.hpp"

#include <atomic>
#include <cstdlib>
#include <limits>
#include <new>

// The library brings mimalloc's operator new to the programs for Windows that have it.
#if defined(_WIN32) && __has_include(<mimalloc.h>)
#define TESTING_HAS_ITS_OPERATOR_NEW 0
#else
#define TESTING_HAS_ITS_OPERATOR_NEW 1
#endif

namespace {

constexpr std::int64_t never = std::numeric_limits<std::int64_t>::max();

constinit std::atomic<std::int64_t> allocations{0};
constinit std::atomic<std::int64_t> blocks{0};
constinit std::atomic<std::int64_t> firstFailure{never};
constinit std::atomic<std::int64_t> lastFailure{never};

#if TESTING_HAS_ITS_OPERATOR_NEW

void* allocated(std::size_t bytes) noexcept
{
    const std::int64_t rank = allocations.fetch_add(1) + 1;
    if (rank >= firstFailure && rank <= lastFailure) {
        return nullptr;
    }
    void* const memory = std::malloc(bytes != 0 ? bytes : 1);
    blocks += memory != nullptr ? 1 : 0;
    return memory;
}

void* allocatedOrThrow(std::size_t bytes)
{
    void* const memory = allocated(bytes);
    return memory != nullptr ? memory : throw std::bad_alloc();
}

void freed(void* memory) noexcept
{
    blocks -= memory != nullptr ? 1 : 0;
    std::free(memory);
}

#endif

}

#if TESTING_HAS_ITS_OPERATOR_NEW

void* operator new(std::size_t bytes) { return allocatedOrThrow(bytes); }
void* operator new[](std::size_t bytes) { return allocatedOrThrow(bytes); }
void* operator new(std::size_t bytes, const std::nothrow_t&) noexcept { return allocated(bytes); }
void* operator new[](std::size_t bytes, const std::nothrow_t&) noexcept { return allocated(bytes); }
void operator delete(void* memory) noexcept { freed(memory); }
void operator delete[](void* memory) noexcept { freed(memory); }
void operator delete(void* memory, std::size_t) noexcept { freed(memory); }
void operator delete[](void* memory, std::size_t) noexcept { freed(memory); }
void operator delete(void* memory, const std::nothrow_t&) noexcept { freed(memory); }
void operator delete[](void* memory, const std::nothrow_t&) noexcept { freed(memory); }

#endif

namespace Testing {

bool canAllocationsFail() noexcept { return TESTING_HAS_ITS_OPERATOR_NEW != 0; }
std::int64_t allocationCount() noexcept { return allocations; }
std::int64_t blocksInUse() noexcept { return blocks; }

FailingAllocation::FailingAllocation(std::int64_t rank, Shortage shortage) noexcept
{
    const std::int64_t first = allocations + rank;
    lastFailure = shortage == Shortage::OneAllocation ? first : never;
    firstFailure = first;
}

FailingAllocation::~FailingAllocation() { firstFailure = never; }

}
