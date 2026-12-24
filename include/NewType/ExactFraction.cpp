#include "NewType/ExactFraction.hpp"

#include "NewType/Codec.hpp"
#include "NewType/Errors.hpp"
#include "NewType/GreatestCommonDivisor.hpp"
#include "NewType/Magnitude.hpp"
#include "NewType/ModularArithmetic.hpp"
#include "NewType/Preview.hpp"
#include "NewType/TextStream.hpp"

#include <algorithm>
#include <stdexcept>

namespace NewType::Internal {

namespace {

bool isOne(const Magnitude& magnitude)
{
    return !magnitude.isZero() && magnitude.highestPosition() == 0 && magnitude.lowestPosition() == 0 && magnitude.limbAt(0) == 1;
}

Value positiveValue(const Magnitude& magnitude) { return Value(false, magnitude); }

// A fraction whose numerator and denominator are below 10^18: its sums and products fit in 128 bits.
bool isSmallFraction(const ExactFraction& fraction) noexcept
{
    return fraction.numerator().magnitude().isIntegerBelowLimbBase() && fraction.denominator().isIntegerBelowLimbBase();
}

Magnitude magnitudeOfWide(Uint128 value)
{
    if (value < limbBase) [[likely]] {
        return Magnitude::fromUnsigned(static_cast<std::uint64_t>(value));
    }
    const WideDivision low = divideAnyByLimbBase(value);
    const WideDivision high = divideAnyByLimbBase(low.quotient);
    const Limb limbs[3] = {low.remainder, high.remainder, static_cast<Limb>(high.quotient)};
    return Magnitude::fromFewLimbs(0, limbs);
}

std::uint64_t remainderOfWide(Uint128 value, std::uint64_t divisor) noexcept
{
    return (value >> 64) == 0 ? static_cast<std::uint64_t>(value) % divisor : static_cast<std::uint64_t>(value % divisor);
}

Uint128 quotientOfWide(Uint128 value, std::uint64_t divisor) noexcept
{
    return (value >> 64) == 0 ? Uint128{static_cast<std::uint64_t>(value) / divisor} : value / divisor;
}

std::string integerDigitsOf(const Magnitude& integerMagnitude)
{
    return integerMagnitude.isZero() ? "0" : formatDecimalString(integerMagnitude, false, false);
}

std::string padLeftWithZeros(std::string digits, std::uint64_t width)
{
    if (digits.size() < width) {
        digits.insert(0, static_cast<std::size_t>(width - digits.size()), '0');
    }
    return digits;
}

Magnitude productOfPowersOfTwoAndFive(std::uint64_t twoExponent, std::uint64_t fiveExponent)
{
    return mulMagnitude(powerOfSmallBase(2, twoExponent), powerOfSmallBase(5, fiveExponent));
}

}

ExactFraction ExactFraction::fromIntegers(const Value& integerNumerator, const Magnitude& denominatorMagnitude)
{
    if (denominatorMagnitude.isZero()) {
        throw DivisionByZero("NewType: zero denominator");
    }
    if (integerNumerator.isZero()) {
        return {};
    }

    const Magnitude commonDivisor = greatestCommonDivisor(integerNumerator.magnitude(), denominatorMagnitude);
    if (isOne(commonDivisor)) {
        return ExactFraction(integerNumerator, denominatorMagnitude);
    }
    return ExactFraction(Value(integerNumerator.isNegative(), divideExactly(integerNumerator.magnitude(), commonDivisor)),
        divideExactly(denominatorMagnitude, commonDivisor));
}

ExactFraction ExactFraction::fromDecimal(const Value& decimal)
{
    if (decimal.isZero()) {
        return {};
    }
    const Magnitude& magnitude = decimal.magnitude();
    const std::int64_t lowestPower = lowestDigitPower(magnitude);
    if (lowestPower >= 0) {
        return fromInteger(decimal);
    }

    // decimal = mantissa / 10^fractionDigits. The mantissa is an integer whose last digit is not 0: it shares factors 2
    // or factors 5 with the power of ten, never both.
    const std::uint64_t fractionDigits = static_cast<std::uint64_t>(-lowestPower);
    Magnitude mantissa = mulMagnitude(magnitude, powerOfTen(-lowestPower));
    const FactorsOfTwoAndFive factors = splitOffFactorsOfTwoAndFive(mantissa);
    const std::uint64_t commonTwos = std::min(factors.twoCount, fractionDigits);
    const std::uint64_t commonFives = std::min(factors.fiveCount, fractionDigits);

    Magnitude denominator;
    if (commonTwos > 0) { // 10^k / 2^a = 10^(k-a) * 5^a
        mantissa = divideExactly(mantissa, powerOfSmallBase(2, commonTwos));
        denominator = mulMagnitude(powerOfTen(static_cast<std::int64_t>(fractionDigits - commonTwos)), powerOfSmallBase(5, commonTwos));
    } else if (commonFives > 0) { // 10^k / 5^b = 10^(k-b) * 2^b
        mantissa = divideExactly(mantissa, powerOfSmallBase(5, commonFives));
        denominator = mulMagnitude(powerOfTen(static_cast<std::int64_t>(fractionDigits - commonFives)), powerOfSmallBase(2, commonFives));
    } else {
        denominator = powerOfTen(static_cast<std::int64_t>(fractionDigits));
    }
    return ExactFraction(Value(decimal.isNegative(), std::move(mantissa)), std::move(denominator));
}

ExactFraction ExactFraction::negated() const { return ExactFraction(numerator_.negated(), denominator_); }
ExactFraction ExactFraction::absolute() const { return ExactFraction(numerator_.absolute(), denominator_); }

ExactFraction ExactFraction::reciprocal() const
{
    if (isZero()) {
        throw DivisionByZero("NewType: division by zero");
    }
    return ExactFraction(Value(isNegative(), denominator_), numerator_.magnitude());
}

bool ExactFraction::equal(const ExactFraction& left, const ExactFraction& right)
{
    // Both are reduced.
    return Value::equal(left.numerator_, right.numerator_) && left.denominator_ == right.denominator_;
}

int ExactFraction::compare(const ExactFraction& left, const ExactFraction& right)
{
    if (left.numerator_.signum() != right.numerator_.signum()) {
        return left.numerator_.signum() < right.numerator_.signum() ? -1 : 1;
    }
    if (left.isZero()) {
        return 0;
    }
    if (isSmallFraction(left) && isSmallFraction(right)) {
        const Uint128 leftCross = static_cast<Uint128>(left.numerator_.magnitude().integerBelowLimbBase()) * right.denominator_.integerBelowLimbBase();
        const Uint128 rightCross = static_cast<Uint128>(right.numerator_.magnitude().integerBelowLimbBase()) * left.denominator_.integerBelowLimbBase();
        const int ordering = (leftCross > rightCross) - (leftCross < rightCross);
        return left.isNegative() ? -ordering : ordering;
    }
    if (left.denominator_ == right.denominator_) {
        return Value::compare(left.numerator_, right.numerator_);
    }
    // n/d is between 10^(p - 1) and 10^(p + 1) for the difference p of the leading powers: often enough to tell.
    const std::int64_t leftPower = highestDigitPower(left.numerator_.magnitude()) - highestDigitPower(left.denominator_);
    const std::int64_t rightPower = highestDigitPower(right.numerator_.magnitude()) - highestDigitPower(right.denominator_);
    if (leftPower > rightPower + 1 || rightPower > leftPower + 1) {
        return (leftPower > rightPower) != left.isNegative() ? 1 : -1;
    }
    // Positive denominators: a/b and c/d compare as a*d and c*b.
    return Value::compare(Value::multiply(left.numerator_, positiveValue(right.denominator_)),
        Value::multiply(right.numerator_, positiveValue(left.denominator_)));
}

ExactFraction ExactFraction::sumOfFractions(const ExactFraction& left, const ExactFraction& right)
{
    if (left.isZero()) {
        return right;
    }
    if (right.isZero()) {
        return left;
    }
    if (isSmallFraction(left) && isSmallFraction(right)) {
        const std::uint64_t leftDenominator = left.denominator_.integerBelowLimbBase();
        const std::uint64_t rightDenominator = right.denominator_.integerBelowLimbBase();
        const std::uint64_t denominatorGcd = wordGreatestCommonDivisor(leftDenominator, rightDenominator);
        const std::uint64_t leftDenominatorOverGcd = leftDenominator / denominatorGcd;
        const Uint128 leftTerm = static_cast<Uint128>(left.numerator_.magnitude().integerBelowLimbBase()) * (rightDenominator / denominatorGcd);
        const Uint128 rightTerm = static_cast<Uint128>(right.numerator_.magnitude().integerBelowLimbBase()) * leftDenominatorOverGcd;
        const bool sameSign = left.isNegative() == right.isNegative();
        if (!sameSign && leftTerm == rightTerm) {
            return {};
        }
        const bool leftIsLarger = leftTerm > rightTerm;
        const Uint128 partialSum = sameSign ? leftTerm + rightTerm : (leftIsLarger ? leftTerm - rightTerm : rightTerm - leftTerm);
        const bool negative = sameSign || leftIsLarger ? left.isNegative() : right.isNegative();
        const std::uint64_t sumGcd = denominatorGcd == 1 ? 1 : wordGreatestCommonDivisor(remainderOfWide(partialSum, denominatorGcd), denominatorGcd);
        return ExactFraction(Value(negative, magnitudeOfWide(sumGcd == 1 ? partialSum : quotientOfWide(partialSum, sumGcd))),
            magnitudeOfWide(static_cast<Uint128>(leftDenominatorOverGcd) * (rightDenominator / sumGcd)));
    }

    const Magnitude denominatorGcd = greatestCommonDivisor(left.denominator_, right.denominator_);
    if (isOne(denominatorGcd)) { // coprime denominators: the result is already reduced
        Value sum = Value::add(Value::multiply(left.numerator_, positiveValue(right.denominator_)),
            Value::multiply(right.numerator_, positiveValue(left.denominator_)));
        if (sum.isZero()) {
            return {};
        }
        return ExactFraction(std::move(sum), mulMagnitude(left.denominator_, right.denominator_));
    }

    const Magnitude leftDenominatorOverGcd = divideExactly(left.denominator_, denominatorGcd);
    const Magnitude rightDenominatorOverGcd = divideExactly(right.denominator_, denominatorGcd);
    Value partialSum = Value::add(Value::multiply(left.numerator_, positiveValue(rightDenominatorOverGcd)),
        Value::multiply(right.numerator_, positiveValue(leftDenominatorOverGcd)));
    if (partialSum.isZero()) {
        return {};
    }

    const Magnitude sumGcd = greatestCommonDivisor(partialSum.magnitude(), denominatorGcd);
    if (isOne(sumGcd)) {
        return ExactFraction(std::move(partialSum), mulMagnitude(leftDenominatorOverGcd, right.denominator_));
    }
    return ExactFraction(Value(partialSum.isNegative(), divideExactly(partialSum.magnitude(), sumGcd)),
        mulMagnitude(leftDenominatorOverGcd, divideExactly(right.denominator_, sumGcd)));
}

ExactFraction ExactFraction::productOfFractions(const ExactFraction& left, const ExactFraction& right)
{
    if (left.isZero() || right.isZero()) {
        return {};
    }
    if (isSmallFraction(left) && isSmallFraction(right)) {
        const std::uint64_t leftNumerator = left.numerator_.magnitude().integerBelowLimbBase();
        const std::uint64_t rightNumerator = right.numerator_.magnitude().integerBelowLimbBase();
        const std::uint64_t leftDenominator = left.denominator_.integerBelowLimbBase();
        const std::uint64_t rightDenominator = right.denominator_.integerBelowLimbBase();
        const std::uint64_t leftCrossGcd = wordGreatestCommonDivisor(leftNumerator, rightDenominator);
        const std::uint64_t rightCrossGcd = wordGreatestCommonDivisor(rightNumerator, leftDenominator);
        return ExactFraction(Value(left.isNegative() != right.isNegative(), magnitudeOfWide(static_cast<Uint128>(leftNumerator / leftCrossGcd) * (rightNumerator / rightCrossGcd))),
            magnitudeOfWide(static_cast<Uint128>(leftDenominator / rightCrossGcd) * (rightDenominator / leftCrossGcd)));
    }

    // Cross gcds: (a/b)(c/d) = (a/g2)(c/g1) / ((b/g2)(d/g1)) with g1 = gcd(a, d), g2 = gcd(c, b).
    const Magnitude leftNumeratorMagnitude = left.numerator_.magnitude();
    const Magnitude rightNumeratorMagnitude = right.numerator_.magnitude();
    const Magnitude gcdLeftNumeratorRightDenominator = greatestCommonDivisor(leftNumeratorMagnitude, right.denominator_);
    const Magnitude gcdRightNumeratorLeftDenominator = greatestCommonDivisor(rightNumeratorMagnitude, left.denominator_);

    auto reduceBy = [](const Magnitude& integer, const Magnitude& divisor) {
        return isOne(divisor) ? integer : divideExactly(integer, divisor);
    };
    Magnitude resultNumerator = mulMagnitude(reduceBy(leftNumeratorMagnitude, gcdLeftNumeratorRightDenominator),
        reduceBy(rightNumeratorMagnitude, gcdRightNumeratorLeftDenominator));
    Magnitude resultDenominator = mulMagnitude(reduceBy(left.denominator_, gcdRightNumeratorLeftDenominator),
        reduceBy(right.denominator_, gcdLeftNumeratorRightDenominator));
    return ExactFraction(Value(left.isNegative() != right.isNegative(), std::move(resultNumerator)), std::move(resultDenominator));
}

ExactFraction ExactFraction::divide(const ExactFraction& dividend, const ExactFraction& divisor)
{
    return multiply(dividend, divisor.reciprocal());
}

Value ExactFraction::integerQuotient(const ExactFraction& dividend, const ExactFraction& divisor)
{
    if (dividend.isInteger() && divisor.isInteger()) {
        return Value::divideInteger(dividend.numerator_, divisor.numerator_);
    }
    // (a/b) / (c/d) = (ad) / (bc)
    return Value::divideInteger(Value::multiply(dividend.numerator_, positiveValue(divisor.denominator_)), Value::multiply(divisor.numerator_, positiveValue(dividend.denominator_)));
}

ExactFraction ExactFraction::remainder(const ExactFraction& dividend, const ExactFraction& divisor)
{
    if (dividend.isInteger() && divisor.isInteger()) {
        return fromInteger(Value::remainder(dividend.numerator_, divisor.numerator_));
    }
    return subtract(dividend, multiply(divisor, fromInteger(integerQuotient(dividend, divisor))));
}

ExactFraction ExactFraction::raisedTo(std::int64_t exponent) const
{
    if (exponent == 0) {
        return fromInteger(Value::fromUnsigned(1));
    }
    const bool negativeExponent = exponent < 0;
    const std::uint64_t count = negativeExponent ? static_cast<std::uint64_t>(-(exponent + 1)) + 1 : static_cast<std::uint64_t>(exponent);
    if (isZero()) {
        if (negativeExponent) {
            throw DivisionByZero("NewType: zero raised to a negative power");
        }
        return {};
    }
    if (isOne(numerator_.magnitude()) && isOne(denominator_)) {
        return isNegative() && count % 2 == 0 ? negated() : *this;
    }
    if (count > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        throw std::length_error("NewType: the power is too long to be stored");
    }

    // The powers of coprime integers are coprime.
    const auto power = static_cast<std::int64_t>(count);
    Value numerator = numerator_.raisedTo(power);
    Value denominator = positiveValue(denominator_).raisedTo(power);
    if (negativeExponent) {
        return ExactFraction(numerator.isNegative() ? denominator.negated() : std::move(denominator), numerator.magnitude());
    }
    return ExactFraction(std::move(numerator), denominator.magnitude());
}

Value ExactFraction::integerPartTruncated() const
{
    if (isInteger()) {
        return numerator_;
    }
    return Value(isNegative(), quotientMagnitude(numerator_.magnitude(), denominator_));
}

ExactFraction ExactFraction::fractionalPart() const
{
    if (isInteger()) {
        return {};
    }
    Magnitude remainderMagnitude = divModMagnitude(numerator_.magnitude(), denominator_).remainder;
    if (remainderMagnitude.isZero()) {
        return {};
    }
    // gcd(remainder, d) = gcd(numerator, d) = 1: already reduced.
    return ExactFraction(Value(isNegative(), std::move(remainderMagnitude)), denominator_);
}

std::optional<Value> ExactFraction::toExactDecimal() const
{
    if (isZero()) {
        return Value();
    }
    const FactorsOfTwoAndFive factors = splitOffFactorsOfTwoAndFive(denominator_);
    if (!isOne(factors.remainingFactor)) {
        return std::nullopt;
    }

    // n / (2^a 5^b) = n * 2^(t-a) 5^(t-b) / 10^t with t = max(a, b)
    const std::uint64_t scale = std::max(factors.twoCount, factors.fiveCount);
    Magnitude scaledNumerator = mulMagnitude(numerator_.magnitude(),
        productOfPowersOfTwoAndFive(scale - factors.twoCount, scale - factors.fiveCount));
    return Value(isNegative(), mulMagnitude(scaledNumerator, powerOfTen(-static_cast<std::int64_t>(scale))));
}

std::string ExactFraction::toFixedPlacesString(std::uint64_t decimalPlaces, RoundingMode mode) const
{
    const std::int64_t leadingPower = isZero() ? 0 : highestDigitPower(numerator_.magnitude()) - highestDigitPower(denominator_);
    requireStringLength(decimalPlaces);
    requireStringLength(decimalPlaces + static_cast<std::uint64_t>(std::max<std::int64_t>(leadingPower, 0)));
    const auto places = static_cast<std::int64_t>(decimalPlaces);
    return withPlaces(toDecimal(Precision::decimalPlaces(places, mode)).toString(), places);
}

bool ExactFraction::hasFiniteDecimalExpansion() const
{
    if (isZero()) {
        return true;
    }
    return isOne(splitOffFactorsOfTwoAndFive(denominator_).remainingFactor);
}

std::uint64_t ExactFraction::nonRepeatingFractionLength() const
{
    if (isZero()) {
        return 0;
    }
    const FactorsOfTwoAndFive factors = splitOffFactorsOfTwoAndFive(denominator_);
    return std::max(factors.twoCount, factors.fiveCount);
}

std::optional<std::uint64_t> ExactFraction::repeatingBlockLength(const ExpansionLimits& limits) const
{
    if (isZero()) {
        return 0;
    }
    const FactorsOfTwoAndFive factors = splitOffFactorsOfTwoAndFive(denominator_);
    if (isOne(factors.remainingFactor)) {
        return 0;
    }
    return multiplicativeOrderOfTen(Integer::fromInternalValue(positiveValue(factors.remainingFactor)), limits.maxRepeatingDigits);
}

DecimalExpansion ExactFraction::decimalExpansion(const ExpansionLimits& limits) const
{
    DecimalExpansion expansion;
    expansion.isNegative = isNegative();

    const DivMod division = isZero() ? DivMod{} : divModMagnitude(numerator_.magnitude(), denominator_);
    expansion.integerDigits = integerDigitsOf(division.quotient);
    if (division.remainder.isZero()) {
        return expansion;
    }

    // denominator = 2^a * 5^b * m: the prefix has s = max(a, b) digits.
    const FactorsOfTwoAndFive factors = splitOffFactorsOfTwoAndFive(denominator_);
    const std::uint64_t prefixLength = std::max(factors.twoCount, factors.fiveCount);

    // remainder / d = scaledRemainder / (10^s * m) with scaledRemainder = remainder * 10^s / (2^a 5^b).
    const Magnitude scaledRemainder = mulMagnitude(
        division.remainder, productOfPowersOfTwoAndFive(prefixLength - factors.twoCount, prefixLength - factors.fiveCount));

    if (isOne(factors.remainingFactor)) { // finite: everything is in the prefix
        expansion.nonRepeatingFractionDigits = padLeftWithZeros(integerDigitsOf(scaledRemainder), prefixLength);
        return expansion;
    }

    const std::optional<std::uint64_t> period = repeatingBlockLength(limits);
    if (!period || *period > std::min<std::uint64_t>(limits.maxRepeatingDigits, defaultMaximumStringLength)) {
        throw std::length_error(period ? "NewType: the repeating block is too long to write out (" + std::to_string(*period) + " digits)"
                                       : "NewType: the repeating block is longer than the search limit");
    }

    // scaledRemainder = prefixValue * m + tail, tail / m = block / (10^period - 1)
    const DivMod split = divModMagnitude(scaledRemainder, factors.remainingFactor);
    expansion.nonRepeatingFractionDigits = prefixLength == 0 ? "" : padLeftWithZeros(integerDigitsOf(split.quotient), prefixLength);

    const Magnitude allNines = subMagnitude(powerOfTen(static_cast<std::int64_t>(*period)), fromUnsigned(1));
    const Magnitude blockValue = mulMagnitude(split.remainder, divideExactly(allNines, factors.remainingFactor));
    expansion.repeatingBlock = RepeatingBlock{padLeftWithZeros(integerDigitsOf(blockValue), *period), std::nullopt};
    return expansion;
}

std::string ExactFraction::toString() const
{
    std::string text = numerator_.toString();
    if (!isInteger()) {
        text += "/" + formatDecimalString(denominator_, false, false);
    }
    return text;
}

}
