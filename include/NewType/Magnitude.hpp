#pragma once

#include "NewType/LimbArithmetic.hpp"
#include "NewType/MagnitudeStorage.hpp"

#include <cstdint>
#include <span>

namespace NewType::Internal {

// Operations on magnitudes (no sign). Comparison, addition and subtraction walk the pieces of their operands: a
// repeated limb costs one step whatever its length, and the limbs that do not change are shared with the operands,
// so that big + 1 copies nothing. Products, divisions and gcds run the kernels on dense limbs.

[[nodiscard]] Magnitude fromLimbs(std::int64_t position, std::span<const Limb> limbs);
// The same, which keeps the block when it has no long run of equal limbs.
[[nodiscard]] Magnitude fromWrittenBlock(std::int64_t position, SharedLimbs block);
[[nodiscard]] inline Magnitude fromUnsigned(std::uint64_t value) noexcept { return Magnitude::fromUnsigned(value); }
[[nodiscard]] Magnitude powerOfTen(std::int64_t power);
// The limbs of [lowest, highest], bounds included; throws std::length_error for an unreasonably large range.
[[nodiscard]] Limbs toLimbs(const Magnitude& magnitude, std::int64_t lowest, std::int64_t highest);
// As many limbs as there is room for, from position lowest on.
void writeLimbs(std::span<Limb> limbs, const Magnitude& magnitude, std::int64_t lowest) noexcept;

[[nodiscard]] int compareMagnitude(const Magnitude& left, const Magnitude& right);
[[nodiscard]] bool operator==(const Magnitude& left, const Magnitude& right);
[[nodiscard]] Magnitude addMagnitude(const Magnitude& left, const Magnitude& right);
// Precondition: minuend >= subtrahend, else std::logic_error.
[[nodiscard]] Magnitude subMagnitude(const Magnitude& minuend, const Magnitude& subtrahend);
// The same, known to be larger.
[[nodiscard]] Magnitude subtractSmaller(const Magnitude& minuend, const Magnitude& subtrahend);
// accumulator += addend, and accumulator = |accumulator - other| with true returned when other was the larger:
// without any allocation while the operands and the result are inline.
void addToMagnitude(Magnitude& accumulator, const Magnitude& addend);
[[nodiscard]] bool subtractFromMagnitude(Magnitude& accumulator, const Magnitude& other);
[[nodiscard]] Magnitude mulMagnitude(const Magnitude& left, const Magnitude& right);

struct DivMod {
    Magnitude quotient; // floor(dividend / divisor), an integer
    Magnitude remainder;
};
// Exact Euclidean division of any magnitudes, fractional ones too. Precondition: divisor is not zero.
[[nodiscard]] DivMod divModMagnitude(const Magnitude& dividend, const Magnitude& divisor);
// The quotient or the remainder alone, which costs less.
[[nodiscard]] Magnitude quotientMagnitude(const Magnitude& dividend, const Magnitude& divisor);
[[nodiscard]] Magnitude remainderMagnitude(const Magnitude& dividend, const Magnitude& divisor);

struct TruncatedQuotient {
    Magnitude quotient;
    // False when the exact quotient has more digits.
    bool isExact = true;
};
// The quotient truncated toward zero to significantDigits digits. Preconditions: divisor is not zero,
// significantDigits >= 1.
[[nodiscard]] TruncatedQuotient divideMagnitudeTruncated(const Magnitude& dividend, const Magnitude& divisor, std::int64_t significantDigits);
[[nodiscard]] Magnitude divideMagnitude(const Magnitude& dividend, const Magnitude& divisor, std::int64_t significantDigits);

// The following functions take integers (positions >= 0).

// gcd(0, x) = x.
[[nodiscard]] Magnitude greatestCommonDivisor(const Magnitude& first, const Magnitude& second);
// Precondition: divisor divides dividend.
[[nodiscard]] Magnitude divideExactly(const Magnitude& dividend, const Magnitude& divisor);
// base < 10^18.
[[nodiscard]] Magnitude powerOfSmallBase(std::uint64_t base, std::uint64_t exponent);
// Any magnitude, by squarings.
[[nodiscard]] Magnitude raiseMagnitude(const Magnitude& base, std::uint64_t exponent);

struct FactorsOfTwoAndFive {
    Magnitude remainingFactor;
    std::uint64_t twoCount = 0;
    std::uint64_t fiveCount = 0;
};
// integer = 2^twoCount * 5^fiveCount * remainingFactor, remainingFactor coprime with 10: 1/integer has a finite
// expansion exactly when remainingFactor is 1. Precondition: integer is not zero.
[[nodiscard]] FactorsOfTwoAndFive splitOffFactorsOfTwoAndFive(const Magnitude& integer);

struct PowerSplit {
    Magnitude remainingFactor;
    std::uint64_t count = 0;
};
// integer = base^count * remainingFactor, base not dividing remainingFactor. Divides by base, base^2, base^4, ... so
// that a count of millions costs a few divisions. Preconditions: integer >= 1, base >= 2.
[[nodiscard]] PowerSplit splitOffPowersOf(const Magnitude& integer, const Magnitude& base);

// The remainder of the integer that the limbs make from the lowest position on. A run of equal limbs or a repeated block
// counts once, whatever its length. Precondition: the magnitude is not zero.
[[nodiscard]] std::uint64_t remainderOfLimbs(const Magnitude& magnitude, const PreparedDivisor& divisor) noexcept;

// `power` is the exponent of the weight of a digit. Precondition of the digit queries: the magnitude is not zero.

[[nodiscard]] int digitAt(const Magnitude& magnitude, std::int64_t power) noexcept;
[[nodiscard]] std::int64_t highestDigitPower(const Magnitude& magnitude) noexcept;
[[nodiscard]] std::int64_t lowestDigitPower(const Magnitude& magnitude) noexcept;

[[nodiscard]] Magnitude keepAtOrAbove(const Magnitude& magnitude, std::int64_t power);
[[nodiscard]] Magnitude keepBelow(const Magnitude& magnitude, std::int64_t power);

}
