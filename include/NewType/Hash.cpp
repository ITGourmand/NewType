#include "NewType/Hash.hpp"

#include "NewType/Immortal.hpp"
#include "NewType/LimbArithmetic.hpp"
#include "NewType/Magnitude.hpp"
#include "NewType/ModularArithmetic.hpp"
#include "NewType/Number.hpp"

#include <optional>

namespace NewType::Internal {

namespace {

// The prime of Python, 2^61 - 1, or 2^31 - 1 where a hash has 32 bits.
constexpr int modulusBits = sizeof(std::size_t) == sizeof(std::uint64_t) ? 61 : 31;
constexpr std::uint64_t modulus = (std::uint64_t{1} << modulusBits) - 1;
// What Python gives to the fractions whose denominator is a multiple of the modulus.
constexpr std::uint64_t residueOfInfinity = 314159;

std::uint64_t reduced(Uint128 value) noexcept
{
    const std::uint64_t sum = (static_cast<std::uint64_t>(value) & modulus) + static_cast<std::uint64_t>(value >> modulusBits);
    return sum >= modulus ? sum - modulus : sum;
}

std::uint64_t multiply(std::uint64_t left, std::uint64_t right) noexcept { return reduced(static_cast<Uint128>(left) * right); }

std::uint64_t power(std::uint64_t base, std::uint64_t exponent) noexcept
{
    std::uint64_t result = 1;
    for (; exponent != 0; exponent >>= 1) {
        if ((exponent & 1) != 0) {
            result = multiply(result, base);
        }
        base = multiply(base, base);
    }
    return result;
}

// 10^exponent, the exponents counting modulo modulus - 1.
std::uint64_t powerOfTenResidue(const Integer& exponent)
{
    static const Immortal order{Integer(modulus - 1)};
    return power(10, modulo(exponent, *order).toUint64());
}

std::uint64_t residueOf(const Magnitude& magnitude)
{
    if (magnitude.isIntegerBelowLimbBase()) {
        const std::uint64_t integer = magnitude.integerBelowLimbBase();
        return modulus > limbBase ? integer : integer % modulus;
    }
    static constexpr PreparedDivisor divisor(modulus);
    const std::uint64_t residue = remainderOfLimbs(magnitude, divisor);
    const std::int64_t lowest = magnitude.lowestPosition();
    return lowest == 0 ? residue : multiply(residue, powerOfTenResidue(Integer(lowest * digitsPerLimb)));
}

// Nothing when the denominator is a multiple of the modulus.
std::optional<std::uint64_t> residueOf(const Rational& value)
{
    const std::uint64_t numerator = residueOf(value.numerator().internalValue().magnitude());
    if (value.isInteger()) {
        return numerator;
    }
    const std::uint64_t denominator = residueOf(value.denominator().internalValue().magnitude());
    if (denominator == 0) {
        return std::nullopt;
    }
    return multiply(numerator, power(denominator, modulus - 2));
}

std::size_t withSign(bool isNegative, std::uint64_t residue) noexcept
{
    return static_cast<std::size_t>(isNegative ? std::uint64_t{0} - residue : residue);
}

}

std::size_t hashOf(const Value& value) { return withSign(value.isNegative(), residueOf(value.magnitude())); }

std::size_t hashOf(const Rational& value) { return withSign(value.isNegative(), residueOf(value).value_or(residueOfInfinity)); }

std::size_t hashOf(const Giant& value)
{
    std::uint64_t sum = 0;
    for (const Giant::Term& term : value.terms()) {
        const std::optional<std::uint64_t> coefficient = residueOf(term.coefficient);
        if (!coefficient) {
            return withSign(value.isNegative(), residueOfInfinity);
        }
        const std::uint64_t residue = multiply(*coefficient, powerOfTenResidue(term.exponent));
        const bool isSubtracted = term.coefficient.isNegative() != value.isNegative();
        sum = reduced(static_cast<Uint128>(sum) + (isSubtracted ? modulus - residue : residue));
    }
    return withSign(value.isNegative(), sum);
}

std::size_t hashOf(const Real& value)
{
    if (const std::optional<Rational> rational = value.asRational()) {
        return hashOf(*rational);
    }
    constexpr std::int64_t digitsRead = 20;
    return hashOf(value.toDecimal(Precision::significantDigits(digitsRead)).internalValue());
}

std::size_t hashOf(const Number& value)
{
    if (value.isRational()) {
        return hashOf(value.rational());
    }
    return value.isGiant() ? hashOf(value.giant()) : hashOf(value.real());
}

}
