#include "NewType/SharedLimbs.hpp"

#include "NewType/Allocator.hpp"

#include <limits>
#include <new>
#include <stdexcept>

namespace NewType::Internal {

void requireLimbCount(std::uint64_t count)
{
    // Half of what the sizes can count, so that a sum of two lengths and a header do not go beyond.
    constexpr std::uint64_t mostLimbs = std::numeric_limits<std::size_t>::max() / sizeof(Limb) / 2;
    if (count > mostLimbs) {
        throw std::length_error("NewType: the number is too long for the memory of this machine");
    }
}

std::size_t LimbBlock::bytesFor(std::size_t capacity) noexcept { return sizeof(LimbBlock) + bytesForTable + capacity * sizeof(Limb); }

static_assert(alignof(LimbBlock) <= __STDCPP_DEFAULT_NEW_ALIGNMENT__);

LimbBlock* LimbBlock::create(std::uint64_t capacity)
{
    requireLimbCount(capacity);
    const auto limbs = static_cast<std::size_t>(capacity);
    return new (allocateCounted(bytesFor(limbs))) LimbBlock(limbs);
}

void LimbBlock::release() noexcept
{
    // Nobody else can copy the only reference.
    if (references.load(std::memory_order_acquire) == 1 || references.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        const std::size_t bytes = bytesFor(limbCapacity);
        this->~LimbBlock();
        freeCounted(this, bytes);
    }
}

}
