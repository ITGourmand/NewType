#pragma once

#include "NewType/Allocator.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace NewType::Internal {

// A limb holds 18 decimal digits, a value below 10^18. A number is a sequence of limbs, least significant first.
using Limb = std::uint64_t;
// Counted by the memory budget.
using Limbs = std::vector<Limb, CountedAllocator<Limb>>;
__extension__ typedef unsigned __int128 Uint128;
__extension__ typedef __int128 Int128;

inline constexpr Limb limbBase = 1'000'000'000'000'000'000;
inline constexpr int digitsPerLimb = 18;
inline constexpr Limb halfLimbBase = 1'000'000'000;

struct WordDivision {
    std::uint64_t quotient;
    std::uint64_t remainder;
};

// A 64-bit divisor prepared for dividing 128-bit numbers without a hardware division (Möller and Granlund,
// "Improved division by invariant integers", algorithm 4).
struct PreparedDivisor {
    constexpr explicit PreparedDivisor(std::uint64_t divisor) noexcept
        : shift(std::countl_zero(divisor))
        , normalizedDivisor(divisor << shift)
        , reciprocal(static_cast<std::uint64_t>(~Uint128{0} / normalizedDivisor))
    {
    }

    int shift;
    std::uint64_t normalizedDivisor;
    std::uint64_t reciprocal;
};

// dividend / divisor where dividend < divisor * 2^64, so that the quotient fits in 64 bits.
[[nodiscard]] constexpr WordDivision divideWide(Uint128 dividend, const PreparedDivisor& divisor) noexcept
{
    const Uint128 normalized = dividend << divisor.shift;
    const auto high = static_cast<std::uint64_t>(normalized >> 64);
    const auto low = static_cast<std::uint64_t>(normalized);
    const Uint128 estimate = static_cast<Uint128>(divisor.reciprocal) * high + ((static_cast<Uint128>(high + 1) << 64) | low);
    auto quotient = static_cast<std::uint64_t>(estimate >> 64);
    std::uint64_t remainder = low - quotient * divisor.normalizedDivisor;
    // Taken about half of the time, so computed without a branch.
    const std::uint64_t overshoot = remainder > static_cast<std::uint64_t>(estimate);
    quotient -= overshoot;
    remainder += divisor.normalizedDivisor & (0 - overshoot);
    if (remainder >= divisor.normalizedDivisor) [[unlikely]] {
        ++quotient;
        remainder -= divisor.normalizedDivisor;
    }
    return {quotient, remainder >> divisor.shift};
}

inline constexpr PreparedDivisor preparedLimbBase{limbBase};

// value / 10^18 where value < 10^18 * 2^64.
[[nodiscard]] constexpr WordDivision divideByLimbBase(Uint128 value) noexcept { return divideWide(value, preparedLimbBase); }

// floor(2^187 / 10^18), which has 128 bits.
inline constexpr Uint128 limbBaseReciprocal = [] {
    Uint128 quotient = 0;
    Limb remainder = 1;
    for (int bit = 0; bit < 187; ++bit) {
        remainder *= 2;
        quotient = 2 * quotient + (remainder >= limbBase ? 1 : 0);
        remainder -= remainder >= limbBase ? limbBase : 0;
    }
    return quotient;
}();
// floor(2^59 value / 10^18), or up to three units less.
[[nodiscard]] constexpr Uint128 scaledByLimbBaseReciprocal(Uint128 value) noexcept
{
    constexpr auto reciprocalHigh = static_cast<std::uint64_t>(limbBaseReciprocal >> 64);
    constexpr auto reciprocalLow = static_cast<std::uint64_t>(limbBaseReciprocal);
    const auto high = static_cast<std::uint64_t>(value >> 64);
    const auto low = static_cast<std::uint64_t>(value);
    return static_cast<Uint128>(high) * reciprocalHigh + static_cast<std::uint64_t>((static_cast<Uint128>(high) * reciprocalLow) >> 64) + static_cast<std::uint64_t>((static_cast<Uint128>(low) * reciprocalHigh) >> 64);
}

struct WideDivision {
    Uint128 quotient;
    Limb remainder;
};

// value / 10^18 for any 128-bit value.
[[nodiscard]] constexpr WideDivision divideAnyByLimbBase(Uint128 value) noexcept
{
    Uint128 quotient = scaledByLimbBaseReciprocal(value) >> 59;
    std::uint64_t remainder = static_cast<std::uint64_t>(value) - static_cast<std::uint64_t>(quotient) * limbBase;
    if (remainder >= limbBase) [[unlikely]] {
        remainder -= limbBase;
        ++quotient;
    }
    return {quotient, remainder};
}

// left + right + carry and left - right - borrow, a carry and a borrow being 0 or 1. No processor can foresee whether two
// limbs carry: the code does not branch on it, and only waits for the carry of the limb before when it changes this one,
// once in 10^18 limbs.
[[gnu::always_inline]] inline Limb addWithCarry(Limb left, Limb right, Limb& carry) noexcept
{
    const auto excess = static_cast<std::int64_t>(left + right - limbBase);
    const std::int64_t isBelow = excess >> 63;
    Limb sum = static_cast<Limb>(excess + (static_cast<std::int64_t>(limbBase) & isBelow)) + carry;
    carry = static_cast<Limb>(isBelow + 1);
    if (sum == limbBase) [[unlikely]] {
        sum = 0;
        carry = 1;
    }
    return sum;
}
[[gnu::always_inline]] inline Limb subtractWithBorrow(Limb left, Limb right, Limb& borrow) noexcept
{
    const auto difference = static_cast<std::int64_t>(left - right);
    const std::int64_t isNegative = difference >> 63;
    std::int64_t limb = difference + (static_cast<std::int64_t>(limbBase) & isNegative) - static_cast<std::int64_t>(borrow);
    borrow = static_cast<Limb>(-isNegative);
    if (limb < 0) [[unlikely]] {
        limb = static_cast<std::int64_t>(limbBase) - 1;
        borrow = 1;
    }
    return static_cast<Limb>(limb);
}

[[nodiscard]] std::size_t significantLength(std::span<const Limb> limbs) noexcept;
void removeLeadingZeros(Limbs& limbs) noexcept;
[[nodiscard]] bool isZero(std::span<const Limb> limbs) noexcept;
// Leading zero limbs are allowed.
[[nodiscard]] int compareLimbs(std::span<const Limb> left, std::span<const Limb> right) noexcept;

// The operations below write a result as long as their first operand, which may be the result itself, while the
// second operand is not longer. They return what leaves the top limb: a carry, a borrow or a high limb.
[[nodiscard]] Limb addLimbs(std::span<Limb> sum, std::span<const Limb> left, std::span<const Limb> right) noexcept;
[[nodiscard]] Limb subtractLimbs(std::span<Limb> difference, std::span<const Limb> left, std::span<const Limb> right) noexcept;
[[nodiscard]] Limb addLimb(std::span<Limb> sum, std::span<const Limb> left, Limb addend) noexcept;
[[nodiscard]] Limb subtractLimb(std::span<Limb> difference, std::span<const Limb> left, Limb subtrahend) noexcept;

// multiplier < 10^18.
[[nodiscard]] Limb multiplyByLimb(std::span<Limb> product, std::span<const Limb> factor, Limb multiplier) noexcept;

// accumulator += addend, growing as needed; accumulator -= subtrahend, then without leading zeros, when
// accumulator >= subtrahend.
void addInPlace(Limbs& accumulator, std::span<const Limb> addend);
void subtractInPlace(Limbs& accumulator, std::span<const Limb> subtrahend) noexcept;

// Any divisor of 64 bits but 0; returns the remainder.
[[nodiscard]] std::uint64_t divideByWord(std::span<Limb> quotient, std::span<const Limb> dividend, std::uint64_t divisor) noexcept;
[[nodiscard]] std::uint64_t remainderByWord(std::span<const Limb> dividend, std::uint64_t divisor) noexcept;

}
