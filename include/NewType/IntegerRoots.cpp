#include "NewType/IntegerRoots.hpp"

#include "NewType/Ball.hpp"
#include "NewType/ColumnDivision.hpp"
#include "NewType/Division.hpp"
#include "NewType/MemoryBudget.hpp"
#include "NewType/ModularArithmetic.hpp"
#include "NewType/NumberTheory.hpp"
#include "NewType/SharedLimbs.hpp"
#include "NewType/ValueArithmetic.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <vector>

namespace NewType::Internal {

namespace {

// floor(value / 10^digits) for an integer that is not negative.
Value withoutLowestDigits(const Value& value, std::int64_t digits)
{
    return shifted(value.keepDigitsAtOrAbove(digits), -digits);
}

// The square root without its limbs below the position `lowest`, which is not above its highest one.
IntegerRoot rootDownTo(const Magnitude& square, std::int64_t lowest)
{
    const std::size_t length = static_cast<std::size_t>(floorDiv(square.highestPosition(), 2) - lowest) + 1;
    constexpr std::size_t longestOnStack = 32;
    std::array<Limb, 3 * longestOnStack> onStack;
    const bool isShort = length <= longestOnStack;
    const SharedLimbs block = isShort ? SharedLimbs() : SharedLimbs::ofSize(2 * length);
    const std::span<Limb> squareLimbs(isShort ? onStack.data() : block.get()->data(), 2 * length);
    writeLimbs(squareLimbs, square, 2 * lowest);
    const bool isWhole = square.lowestPosition() >= 2 * lowest;
    if (isShort) {
        const std::span<Limb> root(onStack.data() + 2 * length, length);
        const bool isExact = squareRootOfLimbs(root, squareLimbs);
        return {Value(false, Magnitude::fromFewLimbs(lowest, root)), isExact && isWhole};
    }
    SharedLimbs root = SharedLimbs::ofSize(length);
    const bool isExact = squareRootOfLimbs({root.get()->data(), length}, squareLimbs);
    return {Value(false, Magnitude::fromBlock(lowest, std::move(root))), isExact && isWhole};
}

// The square root down to its digit of weight 10^lastPower, the eighteenth one at most: the digits of the square that count
// fit in 128 bits.
TruncatedRoot shortSquareRoot(const Magnitude& square, std::int64_t lastPower)
{
    // floor(square / 10^(2 lastPower)): the limbs from the position `lowest` on, and the first digits of the one below.
    const std::int64_t lowest = -floorDiv(-2 * lastPower, digitsPerLimb);
    const auto digitsOfNextLimb = static_cast<unsigned>(floorMod(-2 * lastPower, digitsPerLimb));
    const Uint128 above = static_cast<Uint128>(square.limbAt(lowest + 1)) * limbBase + square.limbAt(lowest);
    const Limb unitOfNextLimb = powerOfTenAsUint64(static_cast<unsigned>(digitsPerLimb) - digitsOfNextLimb);
    const Limb nextLimb = square.limbAt(lowest - 1);
    const Uint128 digits = above * powerOfTenAsUint64(digitsOfNextLimb) + nextLimb / unitOfNextLimb;
    const Limb root = squareRootOfTwoLimbs(digits);
    const bool isExact = static_cast<Uint128>(root) * root == digits && nextLimb % unitOfNextLimb == 0 && square.lowestPosition() >= lowest - 1;

    const WordDivision limbs = divideByLimbBase(static_cast<Uint128>(root) * powerOfTenAsUint64(static_cast<unsigned>(floorMod(lastPower, digitsPerLimb))));
    const Limb placed[] = {limbs.remainder, limbs.quotient};
    return {Value(false, Magnitude::fromFewLimbs(floorDiv(lastPower, digitsPerLimb), placed)), isExact};
}

// A number of sixteen digits close to n^(1 / degree), from the first digits of n.
Value approximateRoot(const Value& n, std::uint64_t degree)
{
    const LeadingDigits leading = leadingDigitsOf(n);
    const double logarithm = (std::log10(leading.mantissa) + static_cast<double>(leading.exponent)) / static_cast<double>(degree);
    const double wholeDigits = std::floor(logarithm);
    const double mantissa = std::pow(10.0, logarithm - wholeDigits);
    if (wholeDigits < 15) {
        return Value::fromUnsigned(static_cast<std::uint64_t>(std::ceil(mantissa * std::pow(10.0, wholeDigits))) + 1);
    }
    return shifted(Value::fromUnsigned(static_cast<std::uint64_t>(std::ceil(mantissa * 1e15)) + 1), static_cast<std::int64_t>(wholeDigits) - 15);
}

}

IntegerRoot integerSquareRoot(const Value& n)
{
    assert(!n.isNegative() && isInteger(n));
    if (n.isZero()) {
        return {Value(), true};
    }
    // The root of c 10^(2k) is that of c with k zeros when it is exact: a long number may hold few digits.
    if (const std::int64_t zeros = lowestDigitPower(n.magnitude()) / 2; zeros > n.leadingDigitExponent() / 4) {
        if (IntegerRoot root = rootDownTo(shifted(n, -2 * zeros).magnitude(), 0); root.isExact) {
            return {shifted(root.root, zeros), true};
        }
    }
    requireMemoryForDigits(n.leadingDigitExponent() / 2 + 1);
    return rootDownTo(n.magnitude(), 0);
}

IntegerRoot integerRoot(const Value& n, std::uint64_t degree)
{
    assert(!n.isNegative() && isInteger(n) && degree >= 1);
    if (degree == 1 || n.isZero()) {
        return {n, true};
    }
    if (degree == 2) {
        return integerSquareRoot(n);
    }
    const Value one = integerValue(1);
    const std::int64_t digits = n.leadingDigitExponent() + 1;
    // n < 10^digits < 2^degree: the root is 1.
    if (static_cast<double>(degree) > 3.33 * static_cast<double>(digits) + 1) {
        return {one, n == one};
    }
    const auto power = static_cast<std::int64_t>(degree);
    const Value degreeValue = Value::fromUnsigned(degree);
    const Value degreeMinusOne = Value::fromUnsigned(degree - 1);
    // From anywhere, the step lands at the integer part of the root or above it.
    const auto newtonStep = [&](const Value& estimate) {
        return Value::divideInteger(degreeMinusOne * estimate + Value::divideInteger(n, estimate.raisedTo(power - 1)), degreeValue);
    };
    // The root of the high half of the digits is right to 10^lowDigits: one step makes it right to a unit.
    constexpr std::int64_t fewestLowDigits = 6;
    const std::int64_t lowDigits = ((digits - 1) / power - digitCount(degree)) / 2;
    const Value start = lowDigits >= fewestLowDigits ? shifted(integerRoot(withoutLowestDigits(n, power * lowDigits), degree).root + one, lowDigits) : approximateRoot(n, degree);
    Value root = newtonStep(start);
    Value raised = root.raisedTo(power);
    while (raised > n) {
        Value next = newtonStep(root);
        root = next < root ? std::move(next) : root - one;
        raised = root.raisedTo(power);
    }
    return {std::move(root), raised == n};
}

namespace {

// False when a remainder shows that a positive integer is not the degree-th power of another. Modulo a prime p with
// p = 1 (mod degree), one remainder out of `degree` is that of a power: sixteen primes or so leave little doubt.
bool mayBePower(const Magnitude& integer, std::uint64_t degree)
{
    constexpr int batchCount = 2;
    constexpr std::uint64_t largestProduct = std::uint64_t{1} << 62;
    std::uint64_t candidate = degree + 1;
    for (int batch = 0; batch < batchCount; ++batch) {
        std::uint64_t product = 1;
        std::vector<std::uint64_t> primes;
        for (; candidate < largestProduct / product; candidate += degree) {
            if (isPrime(candidate)) {
                product *= candidate;
                primes.push_back(candidate);
            }
        }
        if (primes.empty()) {
            return true;
        }
        const std::uint64_t remainder = remainderOfLimbs(integer, PreparedDivisor(product));
        for (const std::uint64_t prime : primes) {
            const Integer residue(remainder % prime);
            if (!residue.isZero() && !(powerModulo(residue, Integer((prime - 1) / degree), Integer(prime)) == 1)) {
                return false;
            }
        }
    }
    return true;
}

}

std::optional<Value> exactRoot(const Value& positive, std::uint64_t degree)
{
    assert(positive.signum() > 0 && degree >= 1);
    // The value is c 10^k with c an integer that 10 does not divide: k is a multiple of the degree when the root is exact,
    // since 2 or 5 does not divide c, and c is a power itself.
    const std::int64_t exponent = lowestDigitPower(positive.magnitude());
    const auto divisor = static_cast<std::int64_t>(std::min<std::uint64_t>(degree, maximumDecimalExponent + 1));
    if (exponent % divisor != 0) {
        return std::nullopt;
    }
    const Value integer = shifted(positive, -exponent);
    constexpr std::int64_t digitsWorthARemainder = 100;
    if (integer.leadingDigitExponent() >= digitsWorthARemainder && !mayBePower(integer.magnitude(), degree)) {
        return std::nullopt;
    }
    requireMemoryForDigits(integer.leadingDigitExponent() / divisor + 1);
    const IntegerRoot root = integerRoot(integer, degree);
    return root.isExact ? std::optional<Value>(shifted(root.root, exponent / divisor)) : std::nullopt;
}

TruncatedRoot squareRootTruncated(const Value& value, std::int64_t significantDigits)
{
    assert(!value.isNegative() && significantDigits >= 1);
    if (value.isZero()) {
        return {Value(), true};
    }
    requireMemoryForDigits(significantDigits);
    // The last digit kept of the root.
    const std::int64_t lastPower = floorDiv(value.leadingDigitExponent(), 2) - significantDigits + 1;
    if (significantDigits <= digitsPerLimb) {
        return shortSquareRoot(value.magnitude(), lastPower);
    }
    IntegerRoot root = rootDownTo(value.magnitude(), floorDiv(lastPower, digitsPerLimb));
    if (lowestDigitPower(root.root.magnitude()) < lastPower) {
        return {root.root.keepDigitsAtOrAbove(lastPower), false};
    }
    return {std::move(root.root), root.isExact};
}

}
