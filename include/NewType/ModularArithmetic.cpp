#include "NewType/ModularArithmetic.hpp"

#include "NewType/Immortal.hpp"
#include "NewType/IntegerFactorization.hpp"
#include "NewType/Interruption.hpp"
#include "NewType/LimbArithmetic.hpp"
#include "NewType/Magnitude.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/NumberTheory.hpp"

#include <array>
#include <limits>

namespace NewType::Internal {

namespace {

constexpr int bitsOfALimb = 60;

const Integer& wordLimit()
{
    static const Immortal limit{Integer("18446744073709551616")};
    return *limit;
}

std::optional<std::uint64_t> asWord(const Integer& value) { return value < wordLimit() ? std::optional(value.toUint64()) : std::nullopt; }

// base^exponent, `multiply` being the product modulo something, for an exponent of any length read by limbs from the
// highest one: result = result^(10^18) base^limb.
template <class Residue, class Multiply>
Residue powerByLimbs(const Residue& one, const Residue& base, const Integer& exponent, Multiply&& multiply)
{
    const Magnitude& magnitude = exponent.internalValue().magnitude();
    std::array<Residue, bitsOfALimb> squares;
    squares[0] = base;
    for (int bit = 1; bit < bitsOfALimb; ++bit) {
        squares[static_cast<std::size_t>(bit)] = multiply(squares[static_cast<std::size_t>(bit - 1)], squares[static_cast<std::size_t>(bit - 1)]);
    }
    const auto baseTo = [&](Limb limb, Residue result) {
        for (int bit = 0; limb != 0; ++bit, limb >>= 1) {
            if ((limb & 1) != 0) {
                result = multiply(result, squares[static_cast<std::size_t>(bit)]);
            }
        }
        return result;
    };
    const auto toLimbBase = [&](const Residue& value) {
        Residue result = one;
        for (int bit = bitsOfALimb - 1; bit >= 0; --bit) {
            result = multiply(result, result);
            if (((limbBase >> bit) & 1) != 0) {
                result = multiply(result, value);
            }
        }
        return result;
    };
    Residue result = baseTo(magnitude.limbAt(magnitude.highestPosition()), one);
    for (std::int64_t position = magnitude.highestPosition() - 1; position >= 0; --position) {
        stopIfInterrupted();
        result = baseTo(magnitude.limbAt(position), toLimbBase(result));
    }
    return result;
}

std::uint64_t powerModuloWord(std::uint64_t base, Integer exponent, std::uint64_t modulus)
{
    // Euler: from phi(modulus) on, the powers of any base repeat every phi(modulus) exponents. That is worth a
    // factorization for a long exponent.
    constexpr std::int64_t digitsWorthAFactorization = 10'000;
    if (exponent.leadingDigitExponent() >= digitsWorthAFactorization) {
        const Integer totient(eulerTotient(primeFactorization(modulus)));
        exponent = exponent % totient + totient;
    }
    if (const std::optional<std::uint64_t> shortExponent = asWord(exponent)) {
        return powerModulo(base, *shortExponent, modulus);
    }
    return powerByLimbs<std::uint64_t>(1, base, exponent, [&](std::uint64_t left, std::uint64_t right) { return multiplyModulo(left, right, modulus); });
}

// The order modulo a prime power p^exponent.
Integer orderModuloPrimePower(std::uint64_t prime, std::uint64_t exponent)
{
    const Integer base(prime);
    Integer order(multiplicativeOrderOfTen(prime));
    // Modulo p, ..., p^v the order is the same, v being the power of p that divides 10^order - 1. Each power beyond
    // multiplies it by p.
    std::uint64_t sharedPowers = 1;
    Integer power = base;
    while (sharedPowers < exponent) {
        power *= base;
        if (!(powerModulo(Integer(10), order, power) == 1)) {
            break;
        }
        ++sharedPowers;
    }
    return order * Math::power(base, exponent - sharedPowers);
}

// The remainders 1, 10, 100, ... followed back to 1.
std::optional<std::uint64_t> orderByFollowingRemainders(const Integer& modulus, std::uint64_t mostSteps)
{
    const Magnitude& magnitude = modulus.internalValue().magnitude();
    Limbs modulusLimbs = toLimbs(magnitude, 0, magnitude.highestPosition());
    removeLeadingZeros(modulusLimbs);
    Limbs remainder{1};
    for (std::uint64_t step = 1; step <= mostSteps; ++step) {
        stopIfInterrupted();
        const Limb high = multiplyByLimb(remainder, remainder, 10);
        if (high != 0) {
            remainder.push_back(high);
        }
        while (compareLimbs(remainder, modulusLimbs) >= 0) {
            (void)subtractLimbs(remainder, remainder, modulusLimbs);
            removeLeadingZeros(remainder);
        }
        if (remainder.size() == 1 && remainder[0] == 1) {
            return step;
        }
    }
    return std::nullopt;
}

Integer leastCommonMultiple(const Integer& left, const Integer& right)
{
    const Integer divisor = Integer::fromInternalValue(Value(false, greatestCommonDivisor(left.internalValue().magnitude(), right.internalValue().magnitude())));
    return left / divisor * right;
}

}

FloorDivision floorDivide(const Integer& dividend, const Integer& positiveDivisor)
{
    FloorDivision division{dividend / positiveDivisor, dividend % positiveDivisor};
    if (division.remainder.isNegative()) {
        division.quotient -= 1;
        division.remainder += positiveDivisor;
    }
    return division;
}

Integer modulo(const Integer& value, const Integer& modulus)
{
    Integer remainder = value % modulus;
    if (remainder.isNegative()) {
        remainder += modulus;
    }
    return remainder;
}

Integer powerModulo(const Integer& base, const Integer& exponent, const Integer& modulus)
{
    if (modulus == 1) {
        return Integer(0);
    }
    if (exponent.isZero()) {
        return Integer(1);
    }
    const Integer reduced = modulo(base, modulus);
    if (const std::optional<std::uint64_t> word = asWord(modulus)) {
        return Integer(powerModuloWord(reduced.toUint64(), exponent, *word));
    }
    const auto multiply = [&](const Integer& left, const Integer& right) { return left * right % modulus; };
    if (const std::optional<std::uint64_t> shortExponent = asWord(exponent)) {
        Integer result(1);
        Integer square = reduced;
        for (std::uint64_t remaining = *shortExponent; remaining != 0;) {
            if ((remaining & 1) != 0) {
                result = multiply(result, square);
            }
            remaining >>= 1;
            if (remaining != 0) {
                square = multiply(square, square);
            }
        }
        return result;
    }
    return powerByLimbs<Integer>(Integer(1), reduced, exponent, multiply);
}

std::optional<std::uint64_t> multiplicativeOrderOfTen(const Integer& modulus, std::uint64_t mostSteps)
{
    if (const std::optional<std::uint64_t> word = asWord(modulus)) {
        return multiplicativeOrderOfTen(*word);
    }
    // The order modulo a product of coprime factors is the least common multiple of the orders.
    Integer order(1);
    for (const IntegerFactor& factor : factorsOf(modulus)) {
        const std::optional<std::uint64_t> base = asWord(factor.base);
        if (base && isPrime(*base)) {
            order = leastCommonMultiple(order, orderModuloPrimePower(*base, factor.exponent));
            continue;
        }
        const std::optional<std::uint64_t> followed = orderByFollowingRemainders(Math::power(factor.base, factor.exponent), mostSteps);
        if (!followed) {
            return std::nullopt;
        }
        order = leastCommonMultiple(order, Integer(*followed));
    }
    return asWord(order);
}

}
