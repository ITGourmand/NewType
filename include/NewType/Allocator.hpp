#pragma once

#include <cstddef>

namespace NewType::Internal {

// Only Allocator.cpp knows the allocator (jemalloc on Linux, mimalloc on Windows, the standard one with
// NEWTYPE_NO_CUSTOM_ALLOC). Both functions count the bytes against the memory budget, which may throw
// MemoryBudgetExceeded; the allocator may throw std::bad_alloc.
[[nodiscard]] void* allocateCounted(std::size_t bytes);
void freeCounted(void* memory, std::size_t bytes) noexcept;
// `bytes` must be a multiple of `alignment`.
[[nodiscard]] void* alignedAlloc(std::size_t alignment, std::size_t bytes);
void alignedFree(void* memory, std::size_t bytes) noexcept;

// Every thread keeps a few of the blocks that freeCounted() frees for its next numbers, which then cost no call of the
// allocator and no atomic operation. The budget still counts them, until this function gives them back; it returns
// whether there were some.
bool giveBackFreeBlocks() noexcept;
// The bytes that the calling thread keeps.
[[nodiscard]] std::size_t bytesInFreeBlocks() noexcept;

// The allocator of the containers of digits and of the parts of numbers, counted by the memory budget.
template <class Element>
class CountedAllocator {
public:
    using value_type = Element;

    CountedAllocator() noexcept = default;
    template <class Other>
    CountedAllocator(const CountedAllocator<Other>&) noexcept
    {
    }

    [[nodiscard]] Element* allocate(std::size_t count) { return static_cast<Element*>(allocateCounted(count * sizeof(Element))); }
    void deallocate(Element* memory, std::size_t count) noexcept { freeCounted(memory, count * sizeof(Element)); }

    template <class Other>
    friend bool operator==(const CountedAllocator&, const CountedAllocator<Other>&) noexcept
    {
        return true;
    }
};

}
