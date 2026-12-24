#include "NewType/Allocator.hpp"

#include "NewType/Interruption.hpp"
#include "NewType/MemoryBudget.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <new>

#if defined(_WIN32)
#include <malloc.h> // MinGW and MSVC have no std::aligned_alloc
#endif

#if defined(__SANITIZE_ADDRESS__)
#define NEWTYPE_CHECKS_ADDRESSES 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define NEWTYPE_CHECKS_ADDRESSES 1
#endif
#endif
#if defined(NEWTYPE_CHECKS_ADDRESSES)
#include <sanitizer/asan_interface.h>
#endif

#if !defined(NEWTYPE_NO_CUSTOM_ALLOC) && defined(_WIN32) && __has_include(<mimalloc.h>)
#define NEWTYPE_USE_MIMALLOC 1
#include <mimalloc.h>
// Compiled once per program, so the place where mimalloc replaces the global operator new and delete.
#include <mimalloc-new-delete.h>
#elif !defined(NEWTYPE_NO_CUSTOM_ALLOC) && defined(__linux__) && __has_include(<jemalloc/jemalloc.h>)
// The static jemalloc replaces malloc, free and aligned_alloc at link time.
#define NEWTYPE_USE_JEMALLOC 1
#include <jemalloc/jemalloc.h>
#endif

namespace NewType::Internal {

namespace {

void* allocateRaw(std::size_t alignment, std::size_t bytes)
{
#if defined(NEWTYPE_USE_MIMALLOC)
    return mi_aligned_alloc(alignment, bytes);
#elif defined(_WIN32)
    return _aligned_malloc(bytes, alignment);
#else
    return std::aligned_alloc(alignment, bytes);
#endif
}

void freeRaw(void* memory) noexcept
{
#if defined(NEWTYPE_USE_MIMALLOC)
    mi_free(memory);
#elif defined(_WIN32)
    _aligned_free(memory);
#else
    std::free(memory);
#endif
}

}

namespace {

// The sizes of the blocks that are kept: multiples of 16 bytes up to 512, then eight sizes from one power of two to the next.
constexpr std::size_t shortStep = 16;
constexpr std::size_t longestShortBlock = 512;
constexpr std::size_t longestKeptBlock = std::size_t{1} << 20;
constexpr std::size_t stepsToTheNextPowerOfTwo = 8;
constexpr std::size_t firstLongIndex = longestShortBlock / shortStep + 1;
constexpr std::size_t sizeCount = firstLongIndex + stepsToTheNextPowerOfTwo * static_cast<std::size_t>(std::countr_zero(longestKeptBlock / longestShortBlock));

constexpr std::size_t roundedSize(std::size_t bytes) noexcept
{
    const std::size_t step = bytes <= longestShortBlock ? shortStep : std::bit_floor(bytes - 1) / stepsToTheNextPowerOfTwo;
    return (bytes + step - 1) / step * step;
}

// Of a rounded size.
constexpr std::size_t indexOfSize(std::size_t size) noexcept
{
    if (size <= longestShortBlock) {
        return size / shortStep;
    }
    const std::size_t power = std::bit_floor(size - 1);
    return firstLongIndex + stepsToTheNextPowerOfTwo * static_cast<std::size_t>(std::countr_zero(power / longestShortBlock)) + (size - power) / (power / stepsToTheNextPowerOfTwo) - 1;
}

constexpr std::size_t sizeAt(std::size_t index) noexcept
{
    if (index < firstLongIndex) {
        return index * shortStep;
    }
    const std::size_t power = longestShortBlock << ((index - firstLongIndex) / stepsToTheNextPowerOfTwo);
    return power + power / stepsToTheNextPowerOfTwo * ((index - firstLongIndex) % stepsToTheNextPowerOfTwo + 1);
}

static_assert([] {
    for (std::size_t index = 1; index < sizeCount; ++index) {
        if (indexOfSize(sizeAt(index)) != index || roundedSize(sizeAt(index)) != sizeAt(index) || roundedSize(sizeAt(index - 1) + 1) != sizeAt(index)) {
            return false;
        }
    }
    return sizeAt(sizeCount - 1) == longestKeptBlock;
}());

// The free blocks of a thread: few of each size, and few megabytes of the long ones.
class FreeBlocks {
public:
    // Null when no block of this rounded size is kept.
    [[nodiscard]] void* take(std::size_t size) noexcept
    {
        Kept& kept = kept_[indexOfSize(size)];
        FreeBlock* const block = kept.first;
        if (block != nullptr) {
            kept.first = block->next;
            --kept.count;
            bytes_ -= size;
            longBytes_ -= size > longestShortBlock ? size : 0;
            block->allowUse(size);
        }
        return block;
    }

    // False when the block has to be freed instead.
    [[nodiscard]] bool keep(void* memory, std::size_t size) noexcept
    {
        Kept& kept = kept_[indexOfSize(size)];
        const bool isLong = size > longestShortBlock;
        if (kept.count >= (isLong ? mostLongBlocks : mostShortBlocks) || isClosed_) {
            return false;
        }
        if (isLong && longBytes_ + size > mostLongBytes) {
            // Among them are those of the sizes that are not used any more.
            giveBackFrom(firstLongIndex);
        }
        if (!hasAnEnd_) {
            hasAnEnd_ = true;
            giveBackAtTheEndOfTheThread();
        }
        kept.first = new (memory) FreeBlock{kept.first};
        kept.first->forbidUse(size);
        ++kept.count;
        bytes_ += size;
        longBytes_ += isLong ? size : 0;
        return true;
    }

    bool giveBack() noexcept
    {
        const bool hadSome = bytes_ != 0;
        giveBackFrom(0);
        return hadSome;
    }
    // From the end of the thread on, the numbers of its static objects do without.
    void close() noexcept
    {
        isClosed_ = true;
        giveBackFrom(0);
    }

    [[nodiscard]] std::size_t bytes() const noexcept { return bytes_; }

private:
    struct FreeBlock {
        FreeBlock* next;

        // The address sanitizer reports the use of a kept block as it does for a freed one.
        void forbidUse([[maybe_unused]] std::size_t size) noexcept
        {
#if defined(NEWTYPE_CHECKS_ADDRESSES)
            __asan_poison_memory_region(this + 1, size - sizeof(FreeBlock));
#endif
        }
        void allowUse([[maybe_unused]] std::size_t size) noexcept
        {
#if defined(NEWTYPE_CHECKS_ADDRESSES)
            __asan_unpoison_memory_region(this, size);
#endif
        }
    };
    struct Kept {
        FreeBlock* first = nullptr;
        std::uint32_t count = 0;
    };

    static constexpr std::uint32_t mostShortBlocks = 16;
    static constexpr std::uint32_t mostLongBlocks = 4;
    static constexpr std::size_t mostLongBytes = std::size_t{2} << 20;

    std::array<Kept, sizeCount> kept_{};
    std::size_t bytes_ = 0;
    std::size_t longBytes_ = 0;
    bool hasAnEnd_ = false;
    bool isClosed_ = false;

    void giveBackFrom(std::size_t firstIndex) noexcept
    {
        for (std::size_t index = firstIndex; index < sizeCount; ++index) {
            const std::size_t size = sizeAt(index);
            while (void* const memory = take(size)) {
                ::operator delete(memory);
                giveBackToMemoryBudget(size);
            }
        }
    }

    static void giveBackAtTheEndOfTheThread() noexcept;
};

constinit thread_local FreeBlocks freeBlocks;

void FreeBlocks::giveBackAtTheEndOfTheThread() noexcept
{
    struct End {
        ~End() { freeBlocks.close(); }
    };
    [[maybe_unused]] static thread_local const End end;
}

void* allocateFromTheSystem(std::size_t bytes)
{
    takeFromMemoryBudget(bytes);
    if (void* memory = ::operator new(bytes, std::nothrow)) {
        return memory;
    }
    giveBackToMemoryBudget(bytes);
    throw std::bad_alloc();
}

}

void* allocateCounted(std::size_t bytes)
{
    if (bytes > longestKeptBlock) {
        return allocateFromTheSystem(bytes);
    }
    const std::size_t size = roundedSize(bytes);
    stopIfInterrupted();
    void* const kept = freeBlocks.take(size);
    return kept != nullptr ? kept : allocateFromTheSystem(size);
}

void freeCounted(void* memory, std::size_t bytes) noexcept
{
    const std::size_t size = bytes > longestKeptBlock ? bytes : roundedSize(bytes);
    if (bytes > longestKeptBlock || !freeBlocks.keep(memory, size)) {
        ::operator delete(memory);
        giveBackToMemoryBudget(size);
    }
}

bool giveBackFreeBlocks() noexcept { return freeBlocks.giveBack(); }

std::size_t bytesInFreeBlocks() noexcept { return freeBlocks.bytes(); }

void* alignedAlloc(std::size_t alignment, std::size_t bytes)
{
    takeFromMemoryBudget(bytes);
    if (void* memory = allocateRaw(alignment, bytes)) {
        return memory;
    }
    giveBackToMemoryBudget(bytes);
    throw std::bad_alloc();
}

void alignedFree(void* memory, std::size_t bytes) noexcept
{
    freeRaw(memory);
    giveBackToMemoryBudget(bytes);
}

}
