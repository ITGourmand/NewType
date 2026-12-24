#pragma once

#include "NewType/LimbArithmetic.hpp"

#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace NewType::Internal {

// Throws std::length_error for more limbs than one allocation can hold: 2^28 in WebAssembly, whose sizes have 32 bits.
void requireLimbCount(std::uint64_t count);

// Limbs in one allocation, counted by the memory budget and shared by the magnitudes that use them: written while
// their creator holds the only reference, read-only once shared. The allocation begins with room for the segment table
// of a magnitude made of this block alone, which then takes no other one.
class alignas(Limb) LimbBlock {
public:
    // No limb in use yet; throws MemoryBudgetExceeded, or std::length_error as requireLimbCount does.
    [[nodiscard]] static LimbBlock* create(std::uint64_t capacity);

    LimbBlock(const LimbBlock&) = delete;
    LimbBlock& operator=(const LimbBlock&) = delete;

    void retain() noexcept { references.fetch_add(1, std::memory_order_relaxed); }
    void release() noexcept;
    [[nodiscard]] bool isShared() const noexcept { return references.load(std::memory_order_acquire) > 1; }

    [[nodiscard]] std::size_t size() const noexcept { return limbCount; }
    [[nodiscard]] std::size_t capacity() const noexcept { return limbCapacity; }
    [[nodiscard]] Limb* data() noexcept { return reinterpret_cast<Limb*>(this + 1) + limbsForTable; }
    [[nodiscard]] const Limb* data() const noexcept { return reinterpret_cast<const Limb*>(this + 1) + limbsForTable; }
    static constexpr std::size_t bytesForTable = 64;
    // Free while the block has one reference that is not the one of a table.
    [[nodiscard]] void* roomForTable() noexcept { return this + 1; }
    void resize(std::size_t size) noexcept
    {
        assert(size <= limbCapacity);
        limbCount = size;
    }

private:
    explicit LimbBlock(std::size_t capacity) noexcept
        : limbCapacity(capacity)
    {
    }
    ~LimbBlock() = default;

    static constexpr std::size_t limbsForTable = bytesForTable / sizeof(Limb);

    [[nodiscard]] static std::size_t bytesFor(std::size_t capacity) noexcept;

    std::atomic<std::size_t> references{1};
    std::size_t limbCount = 0;
    std::size_t limbCapacity;
};

// A reference to a LimbBlock.
class SharedLimbs {
public:
    SharedLimbs() noexcept = default;
    // Takes over the reference of a new block.
    explicit SharedLimbs(LimbBlock* adopted) noexcept
        : block(adopted)
    {
    }
    // A new block with all its limbs in use, for its creator to write.
    [[nodiscard]] static SharedLimbs ofSize(std::uint64_t count)
    {
        SharedLimbs created(LimbBlock::create(count));
        created.block->resize(static_cast<std::size_t>(count));
        return created;
    }
    SharedLimbs(const SharedLimbs& other) noexcept
        : block(other.block)
    {
        if (block != nullptr) {
            block->retain();
        }
    }
    SharedLimbs(SharedLimbs&& other) noexcept
        : block(std::exchange(other.block, nullptr))
    {
    }
    SharedLimbs& operator=(SharedLimbs other) noexcept
    {
        std::swap(block, other.block);
        return *this;
    }
    ~SharedLimbs()
    {
        if (block != nullptr) {
            block->release();
        }
    }

    [[nodiscard]] LimbBlock* get() const noexcept { return block; }
    [[nodiscard]] const Limb* data() const noexcept { return block->data(); }
    [[nodiscard]] std::size_t size() const noexcept { return block->size(); }
    explicit operator bool() const noexcept { return block != nullptr; }

private:
    LimbBlock* block = nullptr;
};

}
