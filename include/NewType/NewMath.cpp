#include "NewType/NewMath.hpp"

#include "NewType/BallFunctions.hpp"
#include "NewType/Constants.hpp"
#include "NewType/Errors.hpp"
#include "NewType/FixedPointFunctions.hpp"
#include "NewType/Immortal.hpp"
#include "NewType/IntegerRoots.hpp"
#include "NewType/Preview.hpp"
#include "NewType/RealForm.hpp"
#include "NewType/RealSettings.hpp"
#include "NewType/ValueArithmetic.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace NewType::Internal::Functions {

namespace {

using std::int64_t;

Decimal decimalOf(Value value) { return Decimal::fromInternalValue(std::move(value)); }

// The digits that tell f(x) from its neighbours grow with those of x and with its distance to 1: exp(10^-5000) is
// 1 + 10^-5000 + ..., and sin(10^-5000) is 10^-5000 - 10^-15000 / 6 + ...
int64_t digitsAround(const Decimal& argument)
{
    if (argument.isZero()) {
        return 0;
    }
    const int64_t exponent = argument.leadingDigitExponent();
    return 4 * ((exponent < 0 ? -exponent : exponent) + static_cast<int64_t>(argument.significantDigitCount()));
}

// The digits of a ball that nearly always tell which way it rounds, for a value that is not far from 1.
int64_t digitsForOneRounding(const Precision& precision) { return precision.count() + 4; }

// The rounding of the value, unless it takes more digits or a proof to tell which way it goes.
template <class Evaluate>
std::optional<Decimal> roundedAtOnce(Evaluate&& evaluate, const Precision& precision)
{
    if (precision.count() <= 0 || precision.count() > mostDigitsInFixedPoint) {
        return std::nullopt;
    }
    try {
        std::optional<Value> rounded = roundedIfCertain(evaluate(digitsForOneRounding(precision)), precision);
        return rounded ? std::optional<Decimal>(decimalOf(std::move(*rounded))) : std::nullopt;
    } catch (const InsufficientPrecision&) {
        return std::nullopt;
    }
}

// The value of a function that is never a finite decimal here: its ball ends up on one side of every boundary.
template <class Evaluate>
Decimal roundedOnce(const Decimal& argument, Evaluate&& evaluate, const Precision& precision)
{
    if (std::optional<Decimal> rounded = roundedAtOnce(evaluate, precision)) {
        return std::move(*rounded);
    }
    return decimalOf(Internal::roundedOnce(std::forward<Evaluate>(evaluate), precision, decisionDigits() + digitsAround(argument)));
}

Ball ballOf(const Decimal& value) { return Ball(value.internalValue()); }
Ball unitBall() { return Ball(integerValue(1)); }

// The exponent k when the value is exactly base^k, for base 2 or 10.
std::optional<int64_t> exponentIfPowerOf(const Decimal& value, std::uint64_t base)
{
    const Rational fraction(value);
    const bool below = fraction < Rational(1);
    const Integer& whole = below ? fraction.denominator() : fraction.numerator();
    if (!((below ? fraction.numerator() : fraction.denominator()) == 1)) {
        return std::nullopt;
    }
    if (whole == 1) {
        return 0;
    }
    int64_t exponent = 0;
    if (base == 10) {
        exponent = whole.leadingDigitExponent();
        if (whole.significantDigitCount() != 1 || !(whole == Math::power(10, exponent))) {
            return std::nullopt;
        }
    } else {
        // A power of two does not end with a zero.
        if (lowestDigitPower(whole.internalValue().magnitude()) != 0) {
            return std::nullopt;
        }
        const FactorsOfTwoAndFive factors = splitOffFactorsOfTwoAndFive(whole.internalValue().magnitude());
        if (factors.fiveCount != 0 || !(factors.remainingFactor == Magnitude::fromUnsigned(1))) {
            return std::nullopt;
        }
        exponent = static_cast<int64_t>(factors.twoCount);
    }
    return below ? -exponent : exponent;
}

std::optional<Decimal> exactRoot(const Decimal& positive, std::uint64_t degree)
{
    std::optional<Value> root = Internal::exactRoot(positive.internalValue(), degree);
    return root ? std::optional<Decimal>(decimalOf(std::move(*root))) : std::nullopt;
}

Decimal rootOfPositive(const Decimal& positive, std::uint64_t degree, const Precision& precision)
{
    const auto evaluate = [&](int64_t digits) { return rootOf(ballOf(positive), degree, digits); };
    if (std::optional<Decimal> rounded = roundedAtOnce(evaluate, precision)) {
        return std::move(*rounded);
    }
    if (const std::optional<Decimal> exact = exactRoot(positive, degree)) {
        return exact->rounded(precision);
    }
    return roundedOnce(positive, evaluate, precision);
}

// The digits of the exact power base^exponent, about.
Uint128 digitsOfPower(std::uint64_t digitsOfBase, std::uint64_t exponent) { return static_cast<Uint128>(digitsOfBase) * exponent; }

// The significant digits that the precision keeps of base^exponent, about.
int64_t digitsKeptOfPower(const Decimal& base, double exponent, const Precision& precision)
{
    if (precision.kind() == Precision::Kind::SignificantDigits) {
        return precision.count();
    }
    const LeadingDigits leading = leadingDigitsOf(base.internalValue());
    const double leadingPower = (std::log10(leading.mantissa) + static_cast<double>(leading.exponent)) * exponent;
    constexpr double most = 1e17;
    return static_cast<int64_t>(std::clamp(leadingPower + static_cast<double>(precision.count()) + 1, 0.0, most));
}

// A power much longer than the digits kept is not written out. Its own digits, whose last one is not zero, end far
// beyond them: it is neither on a rounding boundary nor so close to one that its ball cannot tell.
bool isWorthWritingOut(std::uint64_t digitsOfBase, std::uint64_t exponent, int64_t digitsKept)
{
    return digitsOfPower(digitsOfBase, exponent) <= 8 * static_cast<Uint128>(digitsKept) + 2000;
}

Decimal integerPower(const Decimal& base, int64_t exponent, const Precision& precision)
{
    if (exponent == 0) {
        return Decimal(1).rounded(precision);
    }
    if (base.isZero()) {
        if (exponent < 0) {
            throw DivisionByZero("NewType: zero raised to a negative power");
        }
        return Decimal();
    }
    const std::uint64_t count = exponent < 0 ? static_cast<std::uint64_t>(-(exponent + 1)) + 1 : static_cast<std::uint64_t>(exponent);
    const bool isPowerOfTen = base.significantDigitCount() == 1 && Math::abs(base) == Math::power(Decimal(10), base.leadingDigitExponent());
    if (isPowerOfTen || isWorthWritingOut(base.significantDigitCount(), count, digitsKeptOfPower(base, static_cast<double>(exponent), precision))) {
        if (exponent > 0) {
            return Math::power(base, exponent).rounded(precision);
        }
        return Math::power(Rational(base), exponent).toDecimal(precision);
    }
    return roundedOnce(base, [&](int64_t digits) {
        const Ball power = Ball::power(ballOf(base), count, digits);
        return exponent < 0 ? Ball::divide(unitBall(), power, digits) : power; }, precision);
}

Decimal sineOrCosine(const Decimal& angle, const Precision& precision, bool wantSine)
{
    if (angle.isZero()) {
        return wantSine ? Decimal() : Decimal(1).rounded(precision);
    }
    return roundedOnce(angle, [&](int64_t digits) {
        SineAndCosine both = sineAndCosineOf(ballOf(angle), digits);
        return wantSine ? std::move(both.sine) : std::move(both.cosine); }, precision);
}

// sqrt(1 - x^2) = sqrt((1 - x)(1 + x)) for a number x between -1 and 1.
Ball cosineOfArcsine(const Decimal& sine, int64_t digits)
{
    const int64_t working = digits + 4;
    return Ball::squareRoot(Ball::multiply(ballOf(Decimal(1) - sine).rounded(working), ballOf(Decimal(1) + sine).rounded(working), working), digits);
}

// sinh(x) and cosh(x).
SineAndCosine hyperbolicSineAndCosineOf(const Decimal& value, int64_t digits)
{
    const int64_t zeros = std::max<int64_t>(0, -value.leadingDigitExponent());
    if (zeros > mostZerosOfAnArgument && digits <= mostDigitsInFixedPoint) {
        return hyperbolicSineAndCosineOfSmall(value.internalValue(), digits);
    }
    // The difference of e^x and e^-x loses as many digits as x has zeros.
    const int64_t working = digits + zeros + 2;
    const Ball rising = exponentialOf(ballOf(value), working);
    const Ball falling = Ball::divide(unitBall(), rising, working);
    const Ball half(Value::parse("0.5"));
    return {Ball::multiply(Ball::subtract(rising, falling, working), half, digits + 2), Ball::multiply(Ball::add(rising, falling, working), half, digits + 2)};
}

// An integer exponent in 64 bits. A longer one becomes the largest of its parity: the powers of 0, 1 and -1 are the same, and
// those of the other numbers are too long to be stored either way.
int64_t in64Bits(const Integer& exponent)
{
    constexpr int64_t largest = std::numeric_limits<int64_t>::max();
    if (Math::abs(exponent) <= largest) {
        return exponent.toInt64();
    }
    const int64_t clamped = (exponent % 2).isZero() ? largest - 1 : largest;
    return exponent.isNegative() ? -clamped : clamped;
}

std::uint64_t digitCountOf(const Integer& integer)
{
    return integer.isZero() ? 1 : static_cast<std::uint64_t>(integer.leadingDigitExponent()) + 1;
}

// |base|^|exponent| has floor(|exponent| log10 |base|) + 1 digits, counted without computing it.
Integer digitCountOfPower(const Integer& base, const Integer& exponent)
{
    const Integer magnitude = Math::abs(base);
    if (magnitude == 1) {
        return 1;
    }
    // Longer counts are not written out. Only a power of ten has a logarithm that ends.
    constexpr std::uint64_t mostDigitsOfACount = 100;
    constexpr std::int64_t guardDigits = 30;
    const auto precision = Precision::significantDigits(static_cast<std::int64_t>(std::min(digitCountOf(exponent), mostDigitsOfACount)) + guardDigits, RoundingMode::TowardZero);
    const Decimal logarithm = Math::log10(Decimal(magnitude).rounded(precision), precision);
    return Integer(Math::abs(exponent) * logarithm) + 1;
}

Integer digitCountOfPower(const Rational& base, const Integer& exponent)
{
    const Integer ofNumerator = digitCountOfPower(base.numerator(), exponent);
    return base.isInteger() ? ofNumerator : ofNumerator + digitCountOfPower(base.denominator(), exponent);
}

// The root of a giant of one term when it is exact: sqrt(4 * 10^(2n)) is 2 * 10^n.
Number rootOfGiant(const Giant& radicand, std::uint64_t degree)
{
    const auto refuse = [] { return std::invalid_argument("Number: a root that is not exact of a number too long to be stored is not supported"); };
    if (radicand.terms().size() != 1) {
        throw refuse();
    }
    const Giant::Term& term = radicand.terms().front();
    const Integer degreeInteger(degree);
    if (!(term.exponent % degreeInteger).isZero()) {
        throw refuse();
    }
    const std::optional<Rational> coefficientRoot = Math::root(term.coefficient, degree).asRational();
    if (!coefficientRoot) {
        throw refuse();
    }
    return Giant(*coefficientRoot, term.exponent / degreeInteger);
}

// A number to an integer power.
Number integerPowerOf(const Number& base, const Integer& exponent)
{
    if (exponent.isZero()) {
        return Rational(1);
    }
    if (base.isZero()) {
        if (exponent.isNegative()) {
            throw DivisionByZero("Number: zero raised to a negative power");
        }
        return {};
    }
    if (base.isReal()) {
        return Math::power(base.real(), exponent);
    }
    if (base.isGiant()) {
        return Math::power(base.giant(), exponent);
    }
    const Rational& fraction = base.rational();
    const std::uint64_t digitsPerFactor = digitCountOf(fraction.numerator()) + digitCountOf(fraction.denominator());
    const Integer mostDigitsStored(Number::maximumStoredPowerDigits);
    if (Math::abs(exponent) * digitsPerFactor <= mostDigitsStored || (Math::abs(fraction) != 1 && digitCountOfPower(fraction, exponent) <= mostDigitsStored)) {
        return Math::power(fraction, exponent);
    }
    // A longer power is kept as a power of ten times a fraction, when the fraction stays short.
    const Giant asGiant(fraction);
    if (digitCountOfPower(asGiant.terms().front().coefficient, exponent) > mostDigitsStored) {
        throw std::length_error("Number: the result would have " + countText(digitCountOfPower(fraction, exponent)) + " digits; only powers of ten can be represented beyond " + std::to_string(Number::maximumStoredPowerDigits) + " digits");
    }
    return Math::power(asGiant, exponent);
}

// False too when a few digits do not tell.
bool isClearlyNegative(const Real& value)
{
    constexpr std::int64_t digitsRead = 30;
    try {
        return evaluate(value.form(), digitsRead).sign() == -1;
    } catch (const InsufficientPrecision&) {
    } catch (const std::overflow_error&) {
    } catch (const std::out_of_range&) {
    }
    return false;
}

}

// ─── Powers ──────────────────────────────────────────────────────────────────

Integer power(const Integer& base, const Integer& exponent)
{
    if (exponent.isNegative() && !base.isZero() && Math::abs(base) != 1) {
        throw std::domain_error("NewType: the negative power of an Integer is not an Integer; raise a Rational or a Decimal: Math::power(Rational(2), -1)");
    }
    return Integer::fromInternalValue(base.internalValue().raisedTo(in64Bits(exponent)));
}

Rational power(const Rational& base, const Integer& exponent)
{
    return Rational::fromInternalFraction(base.internalFraction().raisedTo(in64Bits(exponent)));
}

Decimal power(const Decimal& base, const Decimal& exponent)
{
    if (exponent.isNegative() || !exponent.internalValue().isInteger()) {
        return power(base, exponent, fiftyDigits);
    }
    return decimalOf(base.internalValue().raisedTo(in64Bits(Integer(exponent))));
}

Decimal power(const Decimal& base, const Decimal& exponent, const Precision& precision)
{
    if (exponent.isZero()) {
        return Decimal(1).rounded(precision);
    }
    const bool exponentIsInteger = exponent.internalValue().isInteger();
    if (exponentIsInteger) {
        try {
            return integerPower(base, exponent.toInt64(), precision);
        } catch (const std::out_of_range&) {
            // An integer exponent beyond 64 bits: the numbers next to 1 still have such a power in range.
        }
    }
    if (base.isZero()) {
        if (exponent.isNegative()) {
            throw DivisionByZero("NewType: zero raised to a negative power");
        }
        return Decimal();
    }
    if (base.isNegative()) {
        if (!exponentIsInteger) {
            throw std::domain_error("NewType: a negative number raised to a power that is not an integer");
        }
        const bool isEven = (Integer(exponent) % 2).isZero();
        return isEven ? power(-base, exponent, precision) : -power(-base, exponent, precision.with(mirrored(precision.mode())));
    }
    if (base == 1) {
        return Decimal(1).rounded(precision);
    }
    // exp(y ln(x)): the product needs as many digits more as it has before the point.
    constexpr int64_t mostDigitsBeforeThePoint = 20;
    const int64_t digitsBeforePoint = Ball::multiply(ballOf(exponent), naturalLogarithmOf(ballOf(base), 20), 20).magnitudeAbove().exponent() + 1;
    if (digitsBeforePoint > mostDigitsBeforeThePoint) {
        throw std::overflow_error("NewType: exponent out of range");
    }
    const auto evaluate = [&](int64_t digits) {
        const int64_t working = digits + std::max<int64_t>(0, digitsBeforePoint) + 6;
        return exponentialOf(Ball::multiply(ballOf(exponent), naturalLogarithmOf(ballOf(base), working), working), digits + 2);
    };
    if (std::optional<Decimal> rounded = roundedAtOnce(evaluate, precision)) {
        return std::move(*rounded);
    }
    // base^(a / b) is rational when the base is the b-th power of a rational.
    const Rational fraction(exponent);
    const Integer degree = fraction.denominator();
    if (!exponentIsInteger && degree < Integer(std::uint64_t{1} << 32)) {
        if (const std::optional<Decimal> exact = exactRoot(base, degree.toUint64())) {
            const Integer numerator = fraction.numerator();
            const bool isShort = Math::abs(numerator) < std::int64_t{1} << 62;
            if (isShort && isWorthWritingOut(exact->significantDigitCount(), Math::abs(numerator).toUint64(), digitsKeptOfPower(base, exponent.toDouble(), precision))) {
                return Math::power(Rational(*exact), numerator).toDecimal(precision);
            }
        }
    }
    return roundedOnce(digitsAround(base) > digitsAround(exponent) ? base : exponent, evaluate, precision);
}

Real power(const Real& base, const Real& exponent) { return Real::fromForm(Internal::power(base.form(), exponent.form())); }

Giant power(const Giant& base, const Integer& exponent)
{
    const std::vector<Giant::Term>& terms = base.terms();
    if (exponent.isZero()) {
        return Giant(Rational(1));
    }
    if (base.isZero()) {
        if (exponent.isNegative()) {
            throw DivisionByZero("Giant: zero raised to a negative power");
        }
        return {};
    }
    if (terms.size() == 1) {
        return Giant(power(terms.front().coefficient, exponent), terms.front().exponent * exponent);
    }
    if (exponent.isNegative()) {
        throw std::invalid_argument("Giant: a negative power of a sum of several powers of ten is not supported");
    }
    if (exponent > Integer(static_cast<std::uint64_t>(Giant::maximumTerms))) {
        throw std::length_error("Giant: the power has too many terms");
    }
    Giant result(Rational(1));
    Giant square = base;
    for (std::uint64_t remaining = exponent.toUint64(); remaining != 0;) {
        if ((remaining & 1) != 0) {
            result = result * square;
        }
        remaining >>= 1;
        if (remaining != 0) {
            square = square * square;
        }
    }
    return result;
}

Number power(const Number& base, const Number& exponent)
{
    if (exponent.isRational() && exponent.rational().isInteger()) {
        return integerPowerOf(base, exponent.rational().numerator());
    }
    if (exponent.isGiant()) {
        if (base.isRational() && base.rational() == Rational(1)) {
            return base;
        }
        if (base.isRational() && base.rational() == Rational(-1) && exponent.giant().isInteger()) {
            return exponent.giant().digitAtPower(Integer(0)) % 2 == 0 ? Number(1) : base;
        }
        if (base.isZero()) {
            if (exponent.isNegative()) {
                throw DivisionByZero("Number: zero raised to a negative power");
            }
            return base;
        }
        if (exponent.giant().isInteger() && base.exponentIfPowerOfTen()) {
            throw std::length_error("Number: the exponent of this power of ten has too many digits to be stored");
        }
        throw std::invalid_argument("Number: the exponent has too many digits");
    }
    if (base.isGiant()) {
        throw std::invalid_argument("Number: a power that is not an integer of a number too long to be stored is not supported");
    }
    return power(base.toReal(), exponent.toReal());
}

// ─── On a Decimal ────────────────────────────────────────────────────────────

Decimal sqrt(const Decimal& value, const Precision& precision)
{
    if (value.isNegative()) {
        throw std::domain_error("NewType: square root of a negative number");
    }
    if (value.isZero()) {
        return Decimal();
    }
    if (precision.count() > mostDigitsInFixedPoint && value.significantDigitCount() <= static_cast<std::uint64_t>(precision.count())) {
        // An exact root has its few digits, however many are asked for.
        if (const std::optional<Decimal> exact = exactRoot(value, 2)) {
            return exact->rounded(precision);
        }
    }
    if (precision.count() > maximumDecimalExponent || precision.count() < -maximumDecimalExponent) {
        throw std::overflow_error("NewType: exponent out of range");
    }
    // The digits of the root down to one below the last place asked, then one rounding.
    int64_t neededDigits = precision.count() + 1;
    if (precision.kind() == Precision::Kind::DecimalPlaces) {
        // The first digit of the root has the weight 10^floor(e / 2), where 10^e is the weight of the first digit of the value.
        neededDigits = floorDiv(value.leadingDigitExponent(), 2) + precision.count() + 2;
        if (neededDigits < 1) {
            return decimalOf(Value::roundedFromTruncation(false, Magnitude(), true, precision));
        }
    }
    const TruncatedRoot root = squareRootTruncated(value.internalValue(), neededDigits);
    return decimalOf(Value::roundedFromTruncation(false, root.root.magnitude(), !root.isExact, precision));
}

Decimal cbrt(const Decimal& value, const Precision& precision) { return root(value, 3, precision); }

Decimal root(const Decimal& value, std::uint64_t degree, const Precision& precision)
{
    if (degree == 0) {
        throw std::domain_error("NewType: a root of degree zero");
    }
    if (degree == 1 || value.isZero()) {
        return value.rounded(precision);
    }
    if (degree == 2) {
        return sqrt(value, precision);
    }
    if (!value.isNegative()) {
        return rootOfPositive(value, degree, precision);
    }
    if (degree % 2 == 0) {
        throw std::domain_error("NewType: an even root of a negative number");
    }
    return -rootOfPositive(-value, degree, precision.with(mirrored(precision.mode())));
}

Decimal exp(const Decimal& argument, const Precision& precision)
{
    if (argument.isZero()) {
        return Decimal(1).rounded(precision);
    }
    return roundedOnce(argument, [&](int64_t digits) { return exponentialOf(ballOf(argument), digits); }, precision);
}

Decimal ln(const Decimal& value, const Precision& precision)
{
    if (!(value > 0)) {
        throw std::domain_error("NewType: logarithm of a number that is not positive");
    }
    if (value == 1) {
        return Decimal();
    }
    return roundedOnce(value, [&](int64_t digits) { return naturalLogarithmOf(ballOf(value), digits); }, precision);
}

Decimal log10(const Decimal& value, const Precision& precision)
{
    if (!(value > 0)) {
        throw std::domain_error("NewType: logarithm of a number that is not positive");
    }
    if (const std::optional<int64_t> exponent = exponentIfPowerOf(value, 10)) {
        return Decimal(*exponent).rounded(precision);
    }
    return roundedOnce(value, [&](int64_t digits) { return Ball::divide(naturalLogarithmOf(ballOf(value), digits + 2), naturalLogarithmOf(Ball(integerValue(10)), digits + 2), digits + 2); }, precision);
}

Decimal log2(const Decimal& value, const Precision& precision)
{
    if (!(value > 0)) {
        throw std::domain_error("NewType: logarithm of a number that is not positive");
    }
    if (const std::optional<int64_t> exponent = exponentIfPowerOf(value, 2)) {
        return Decimal(*exponent).rounded(precision);
    }
    return roundedOnce(value, [&](int64_t digits) { return Ball::divide(naturalLogarithmOf(ballOf(value), digits + 2), naturalLogarithmOf(Ball(integerValue(2)), digits + 2), digits + 2); }, precision);
}

Decimal log(const Decimal& value, const Decimal& base, const Precision& precision)
{
    if (!(base > 0) || base == 1) {
        throw std::domain_error("NewType: the base of a logarithm is positive and is not 1");
    }
    return log(Real(value), Real(base)).toDecimal(precision);
}

Decimal sin(const Decimal& angle, const Precision& precision) { return sineOrCosine(angle, precision, true); }
Decimal cos(const Decimal& angle, const Precision& precision) { return sineOrCosine(angle, precision, false); }

Decimal tan(const Decimal& angle, const Precision& precision)
{
    if (angle.isZero()) {
        return Decimal();
    }
    return roundedOnce(angle, [&](int64_t digits) {
        const SineAndCosine both = sineAndCosineOf(ballOf(angle), digits + 2);
        return Ball::divide(both.sine, both.cosine, digits + 2); }, precision);
}

Decimal atan(const Decimal& value, const Precision& precision)
{
    if (value.isZero()) {
        return Decimal();
    }
    return roundedOnce(value, [&](int64_t digits) { return arctangentOf(ballOf(value), digits); }, precision);
}

Decimal asin(const Decimal& value, const Precision& precision)
{
    const Decimal size = Math::abs(value);
    if (size > 1) {
        throw std::domain_error("NewType: asin() and acos() take a number between -1 and 1");
    }
    if (value.isZero()) {
        return Decimal();
    }
    return roundedOnce(value, [&](int64_t digits) {
        const int64_t working = digits + 4;
        Ball result;
        if (size == 1) {
            result = Ball::multiply(piBall(working), Ball(Value::parse("0.5")), working);
        } else {
            // asin(x) = atan(x / sqrt(1 - x^2)).
            result = arctangentOf(Ball::divide(ballOf(size), cosineOfArcsine(size, working), working), working);
        }
        return value.isNegative() ? result.negated() : result; }, precision);
}

Decimal acos(const Decimal& value, const Precision& precision)
{
    if (Math::abs(value) > 1) {
        throw std::domain_error("NewType: asin() and acos() take a number between -1 and 1");
    }
    if (value == 1) {
        return Decimal();
    }
    return roundedOnce(value, [&](int64_t digits) {
        // acos(x) = 2 atan(sqrt(1 - x^2) / (1 + x)); pi at x = -1.
        const int64_t working = digits + 4;
        if (value == -1) {
            return piBall(working);
        }
        const Ball tangent = Ball::divide(cosineOfArcsine(value, working), ballOf(Decimal(1) + value), working);
        return Ball::multiplyByInteger(arctangentOf(tangent, working), 2, working); }, precision);
}

Decimal sinh(const Decimal& value, const Precision& precision)
{
    if (value.isZero()) {
        return Decimal();
    }
    return roundedOnce(value, [&](int64_t digits) { return hyperbolicSineAndCosineOf(value, digits).sine; }, precision);
}

Decimal cosh(const Decimal& value, const Precision& precision)
{
    if (value.isZero()) {
        return Decimal(1).rounded(precision);
    }
    return roundedOnce(value, [&](int64_t digits) { return hyperbolicSineAndCosineOf(value, digits).cosine; }, precision);
}

Decimal tanh(const Decimal& value, const Precision& precision)
{
    if (value.isZero()) {
        return Decimal();
    }
    // 1 - |tanh(x)| = 2 / (e^(2|x|) + 1) is below 10^(1 - 0.868 |x|): the point is followed by that many nines.
    const int64_t placesRead = std::max<int64_t>(precision.count(), 0);
    if (placesRead < maximumDecimalExponent && 0.868 * std::abs(value.toDouble()) - 1 > static_cast<double>(placesRead) + 1) {
        const int64_t ninesRead = placesRead + 1;
        const Value nines = Value::subtract(integerValue(1), Value(false, powerOfTen(-ninesRead)));
        return decimalOf(Value::roundedFromTruncation(value.isNegative(), nines.magnitude(), true, precision));
    }
    return roundedOnce(value, [&](int64_t digits) {
        const SineAndCosine both = hyperbolicSineAndCosineOf(value, digits + 2);
        return Ball::divide(both.sine, both.cosine, digits + 2); }, precision);
}

// ─── On a Real ───────────────────────────────────────────────────────────────

Real sqrt(const Real& value)
{
    if (value.signum() < 0) {
        throw std::domain_error("NewType: square root of a negative number");
    }
    return Real::fromForm(Internal::power(value.form(), Rational(Integer(1), Integer(2))));
}
Real cbrt(const Real& value) { return root(value, 3); }
Real root(const Real& value, std::uint64_t degree) { return Real::fromForm(Internal::root(value.form(), degree)); }
Real exp(const Real& value) { return Real::fromForm(exponentialOf(value.form())); }
Real ln(const Real& value) { return Real::fromForm(logarithmOf(value.form())); }

Real log(const Real& value, const Real& base)
{
    const Real baseLogarithm = ln(base);
    if (baseLogarithm.isZero()) {
        throw std::domain_error("NewType: a logarithm in base 1");
    }
    return ln(value) / baseLogarithm;
}

Real log10(const Real& value)
{
    static const Immortal logarithmOfTen{ln(Real(10))};
    return ln(value) / *logarithmOfTen;
}
Real log2(const Real& value)
{
    static const Immortal logarithmOfTwo{ln(Real(2))};
    return ln(value) / *logarithmOfTwo;
}
Real sin(const Real& angle) { return Real::fromForm(sineOf(angle.form())); }
Real cos(const Real& angle) { return Real::fromForm(cosineOf(angle.form())); }
Real tan(const Real& angle) { return Real::fromForm(tangentOf(angle.form())); }
Real asin(const Real& value) { return Real::fromForm(arcsineOf(value.form())); }
Real acos(const Real& value) { return Real::fromForm(arccosineOf(value.form())); }
Real atan(const Real& value) { return Real::fromForm(arctangentOf(value.form())); }

Real sinh(const Real& value)
{
    const Real exponential = exp(value);
    return (exponential - 1 / exponential) / 2;
}

Real cosh(const Real& value)
{
    const Real exponential = exp(value);
    return (exponential + 1 / exponential) / 2;
}

Real tanh(const Real& value)
{
    // 1 - 2 / (exp(2x) + 1) and 2 / (exp(-2x) + 1) - 1 are the same number: the last term of the first one is the distance
    // to 1 for x above zero, the first term of the other one is the distance to -1 below.
    const bool isNegative = isClearlyNegative(value);
    const Real distance = 2 / (exp(value * (isNegative ? -2 : 2)) + 1);
    return isNegative ? distance - 1 : 1 - distance;
}

// ─── On a Number ─────────────────────────────────────────────────────────────

Number root(const Number& value, std::uint64_t degree)
{
    if (degree == 0) {
        throw std::domain_error("Number: the degree of a root is at least 1");
    }
    if (value.isGiant()) {
        return rootOfGiant(value.giant(), degree);
    }
    return degree == 2 ? sqrt(value.toReal()) : root(value.toReal(), degree);
}

Number log(const Number& value, const Number& base)
{
    // The logarithm of a power of ten in base ten, however long the power.
    if (base == 10) {
        if (const std::optional<Integer> exponent = value.exponentIfPowerOfTen()) {
            return *exponent;
        }
    }
    return log(value.toReal(), base.toReal());
}

Number sqrt(const Number& value) { return root(value, 2); }
Number cbrt(const Number& value) { return root(value, 3); }
Number exp(const Number& value) { return exp(value.toReal()); }
Number ln(const Number& value) { return ln(value.toReal()); }
Number log10(const Number& value) { return log(value, Number(10)); }
Number log2(const Number& value) { return log2(value.toReal()); }
Number sin(const Number& angle) { return sin(angle.toReal()); }
Number cos(const Number& angle) { return cos(angle.toReal()); }
Number tan(const Number& angle) { return tan(angle.toReal()); }
Number asin(const Number& value) { return asin(value.toReal()); }
Number acos(const Number& value) { return acos(value.toReal()); }
Number atan(const Number& value) { return atan(value.toReal()); }
Number sinh(const Number& value) { return sinh(value.toReal()); }
Number cosh(const Number& value) { return cosh(value.toReal()); }
Number tanh(const Number& value) { return tanh(value.toReal()); }

}

namespace NewType::Math {

Real pi()
{
    static const Internal::Immortal value{Real::fromForm(Internal::piForm())};
    return *value;
}

Real e()
{
    static const Internal::Immortal value{Real::fromForm(Internal::eulerForm())};
    return *value;
}

Real ln2() { return ln(2); }
Real ln10() { return ln(10); }

Integer gcd(const Integer& first, const Integer& second)
{
    return Integer::fromInternalValue(Internal::Value::greatestCommonDivisor(first.internalValue(), second.internalValue()));
}

Integer lcm(const Integer& first, const Integer& second)
{
    return first.isZero() || second.isZero() ? Integer() : abs(first / gcd(first, second) * second);
}

Decimal divide(const Decimal& dividend, const Decimal& divisor, const Precision& precision)
{
    return Decimal::fromInternalValue(Internal::Value::divide(dividend.internalValue(), divisor.internalValue(), precision));
}

}
