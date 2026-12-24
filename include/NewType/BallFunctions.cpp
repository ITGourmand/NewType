#include "NewType/BallFunctions.hpp"

#include "NewType/BinarySplitting.hpp"
#include "NewType/Constants.hpp"
#include "NewType/FixedPointFunctions.hpp"
#include "NewType/Immortal.hpp"
#include "NewType/LogarithmByMeans.hpp"
#include "NewType/ValueArithmetic.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace NewType::Internal {

namespace {

constexpr double bitsPerDigit = 3.3219280948873626;
// exp(x) leaves the range of the exponents from |x| = 2^56 ln(10) = 1.66 10^17 on.
constexpr LeadingDigits largestExponentialArgument{1.7, 17};
// An angle needs as many digits of pi as it has digits before the point.
constexpr LeadingDigits largestAngle{1.0, 100'000'000};

// The logarithms of the integers without a prime factor above 7 are sums of constants that are already known.
constexpr std::int64_t digitsWorthKnownLogarithms = 150;
constexpr std::int64_t integersWithSmallFactors = 11;

const Value& one()
{
    static const Immortal value{integerValue(1)};
    return *value;
}

// value / 2^halvings, exactly: 1 / 2^h = 5^h / 10^h.
Ball halvedRepeatedly(const Ball& value, std::int64_t halvings, std::int64_t digits)
{
    if (halvings == 0) {
        return value.rounded(digits);
    }
    const Ball powerOfFive(Value(false, powerOfSmallBase(5, static_cast<std::uint64_t>(halvings))));
    return Ball::multiply(value, powerOfFive, digits).timesPowerOfTen(-halvings);
}

// Squarings double the relative error, three of them cost a digit.
std::int64_t digitsLostBy(std::int64_t doublings) { return doublings * 302 / 1000 + 1; }

// True when the middle is above this size and the radius below half of the middle.
bool isBeyond(const Ball& ball, const LeadingDigits& size) noexcept
{
    if (ball.mid().isZero()) {
        return false;
    }
    const LeadingDigits middle = leadingDigitsOf(ball.mid());
    const bool isLarger = middle.exponent != size.exponent ? middle.exponent > size.exponent : middle.mantissa > size.mantissa;
    return isLarger && ball.radius().isAtMost(middle, 0.5);
}

bool isKnownWithinOne(const Ball& ball) noexcept { return ball.isExact() || ball.radius().exponent() < 0; }

// At least |atan(x) - atan(m)| for the numbers x of a ball of positive numbers whose middle is m.
ErrorBound spreadOfArctangent(const Ball& argument) noexcept
{
    const ErrorBound& radius = argument.radius();
    if (radius.isZero()) {
        return radius;
    }
    const LeadingDigits leading = leadingDigitsOf(argument.mid());
    if (leading.exponent < 1) {
        return radius;
    }
    if (!radius.isAtMost(leading, 0.5)) {
        return ErrorBound(1.6, 0);
    }
    // The derivative is 1 / (1 + x^2), and x is above m / 2.
    const ErrorBound reciprocal = ErrorBound::aboveReciprocalOf(leading);
    return radius * reciprocal * reciprocal * ErrorBound(4.0, 0);
}

}

Ball exponentialOf(const Ball& argument, std::int64_t digits)
{
    const ErrorBound size = argument.magnitudeAbove();
    if (size.isZero()) {
        return Ball(one());
    }
    if (isBeyond(argument, largestExponentialArgument)) {
        throw std::overflow_error("NewType: exp() out of range");
    }
    if (!isKnownWithinOne(argument)) {
        throw InsufficientPrecision();
    }
    // exp(x + r) is exp(x) within 2 r exp(x) for r <= 1.
    const auto widened = [](const Ball& value, const ErrorBound& radius) { return radius.isZero() ? value : value.withLargerRadius(radius * ErrorBound(2.0, 0) * value.magnitudeAbove()); };
    if (digits < fewestDigitsForExponentialByMeans) {
        return widened(exponentialInFixedPoint(argument.mid(), digits), argument.radius());
    }
    // Binary splitting takes less time for an argument of few digits.
    const std::int64_t digitsOfArgument = argument.mid().isZero() ? 0 : argument.mid().leadingDigitExponent() - lowestDigitPower(argument.mid().magnitude());
    if (digits <= mostDigitsForExponentialByMeans && digitsOfArgument > digits / 8 && argument.mid().leadingDigitExponent() > -digits / 64) {
        return widened(exponentialByMeans(argument.mid(), digits), argument.radius());
    }
    const std::int64_t squarings = size.exponent() < 0 ? 0 : static_cast<std::int64_t>(std::ceil(std::log2(size.mantissa()) + static_cast<double>(size.exponent()) * bitsPerDigit)) + 1;
    const std::int64_t working = digits + digitsLostBy(squarings) + 12;
    const Ball reduced = halvedRepeatedly(argument, squarings, working);
    Ball result = widened(exponentialBySplitting(reduced.mid(), working), reduced.radius());
    for (std::int64_t squaring = 0; squaring < squarings; ++squaring) {
        result = Ball::multiply(result, result, working);
    }
    return result;
}

Ball naturalLogarithmOf(const Ball& argument, std::int64_t digits)
{
    const std::optional<int> sign = argument.sign();
    if (sign == -1 || sign == 0) {
        throw std::domain_error("NewType: logarithm of a number that is not positive");
    }
    if (!sign) {
        throw InsufficientPrecision();
    }
    const Value& middle = argument.mid();
    const bool isInFixedPoint = digits <= mostDigitsInFixedPoint;
    if (argument.isExact() && digits >= digitsWorthKnownLogarithms && isInteger(middle) && middle < integerValue(isInFixedPoint ? integersWithSmallFactors : largestIntegerWithAKnownLogarithm)) {
        return logarithmOfInteger(static_cast<std::uint64_t>(middle.toInt64()), digits);
    }
    const LeadingDigits leading = leadingDigitsOf(middle);
    if (!argument.radius().isAtMost(leading, 0.5)) {
        throw InsufficientPrecision();
    }
    const Ball result = digits < fewestDigitsForLogarithmByMeans ? logarithmInFixedPoint(middle, digits) : logarithmByMeans(middle, digits);
    // |ln(x) - ln(m)| <= r / (m - r) <= 2 r / m.
    return argument.isExact() ? result : result.withLargerRadius(argument.radius() * ErrorBound::aboveReciprocalOf(leading) * ErrorBound(2.0, 0));
}

SineAndCosine sineAndCosineOf(const Ball& angle, std::int64_t digits)
{
    const ErrorBound size = angle.magnitudeAbove();
    if (size.isZero()) {
        return {Ball(), Ball(one())};
    }
    if (isBeyond(angle, largestAngle)) {
        throw std::overflow_error("NewType: the angle is too large");
    }
    if (!isKnownWithinOne(angle)) {
        // Every sine and every cosine is between -1 and 1.
        const Ball anyValue(Value(), ErrorBound::powerOfTen(0));
        return {anyValue, anyValue};
    }
    const auto widened = [](const SineAndCosine& values, const ErrorBound& radius) { return SineAndCosine{values.sine.withLargerRadius(radius), values.cosine.withLargerRadius(radius)}; };
    if (angle.mid().isZero()) {
        return widened({Ball(), Ball(one())}, angle.radius());
    }
    const bool isInFixedPoint = digits <= mostDigitsInFixedPoint;
    if (isInFixedPoint && size.exponent() < digitsPerLimb) {
        return widened(sineAndCosineInFixedPoint(angle.mid(), digits), angle.radius());
    }

    // The angle minus a whole number of quarter turns.
    const std::int64_t working = digits + 12;
    Ball reduced = angle;
    std::int64_t quadrant = 0;
    if (size.exponent() >= 0 || (size.exponent() == -1 && size.mantissa() > 7)) {
        const std::int64_t piDigits = working + std::max<std::int64_t>(0, size.exponent()) + 6;
        const Ball quarterTurn = Ball::multiply(piBall(piDigits), Ball(Value::parse("0.5")), piDigits + 2);
        const Value turns = Value::divide(angle.mid(), quarterTurn.mid(), Precision::decimalPlaces(0));
        reduced = Ball::subtract(angle, Ball::multiply(Ball(turns), quarterTurn, piDigits + 2), piDigits + 2);
        quadrant = (Value::remainder(turns, integerValue(4)).toInt64() + 4) % 4;
    }
    SineAndCosine values{Ball(), Ball(one())};
    if (isInFixedPoint) {
        values = reduced.mid().isZero() ? values : sineAndCosineInFixedPoint(reduced.mid(), digits);
    } else {
        // The digits of a small sine are counted from its first one.
        const std::int64_t zeros = reduced.mid().isZero() ? 0 : std::max<std::int64_t>(0, -reduced.mid().leadingDigitExponent());
        values = sineAndCosineBySplitting(reduced.mid(), digits + zeros);
    }
    values = widened(values, reduced.radius());
    switch (quadrant) {
    case 1:
        return {values.cosine, values.sine.negated()};
    case 2:
        return {values.sine.negated(), values.cosine.negated()};
    case 3:
        return {values.cosine.negated(), values.sine};
    default:
        return values;
    }
}

Ball arctangentOf(const Ball& argument, std::int64_t digits)
{
    if (argument.mid().isZero() && argument.isExact()) {
        return {};
    }
    if (argument.mid().isNegative()) {
        return arctangentOf(argument.negated(), digits).negated();
    }
    if (!isKnownWithinOne(argument) && !argument.sign()) {
        throw InsufficientPrecision();
    }
    if (argument.mid().isZero()) {
        return argument;
    }
    if (digits <= mostDigitsInFixedPoint) {
        return arctangentInFixedPoint(argument.mid(), digits).withLargerRadius(spreadOfArctangent(argument));
    }
    // Above 1: atan(x) = pi / 2 - atan(1 / x).
    const std::int64_t working = digits + 14;
    const bool isInverted = argument.mid() > one();
    const Ball reduced = isInverted ? Ball::divide(Ball(one()), argument, working) : argument.rounded(working);
    const Ball angle = arctangentBySplitting(reduced.mid(), working).withLargerRadius(reduced.radius());
    return isInverted ? Ball::subtract(Ball::multiply(piBall(working), Ball(Value::parse("0.5")), working), angle, working) : angle;
}

namespace {

constexpr std::int64_t digitsOfADouble = 14;

// The digits of value^(1 / degree) that a double gives.
Value firstDigitsOfRoot(const Value& value, std::uint64_t degree)
{
    const LeadingDigits leading = leadingDigitsOf(value);
    const std::int64_t wholePower = floorDiv(leading.exponent, static_cast<std::int64_t>(degree));
    const std::int64_t remainingPower = floorMod(leading.exponent, static_cast<std::int64_t>(degree));
    const double logarithm = (std::log10(leading.mantissa) + static_cast<double>(remainingPower)) / static_cast<double>(degree);
    constexpr int digitsKept = 15;
    return shifted(integerValue(std::llround(std::pow(10.0, logarithm + digitsKept))), wholePower - digitsKept);
}

// Newton's method: the root r with half of the digits, then one correction. Where the radicand is r^n (1 + d), the
// root is r (1 + d)^(1/n), and |(1 + d)^(1/n) - 1 - d/n| is at most 2 d^2 / n while |d| is below 1/2.
Ball rootByNewton(const Ball& radicand, std::uint64_t degree, std::int64_t digits)
{
    const int degreeDigits = digitCount(degree);
    const std::int64_t halfDigits = (digits + degreeDigits + 4) / 2;
    const Value estimate = halfDigits <= digitsOfADouble ? firstDigitsOfRoot(radicand.mid(), degree) : rootByNewton(Ball(radicand.rounded(halfDigits + 4).mid()), degree, halfDigits).mid();

    const std::int64_t working = digits + degreeDigits + 4;
    const Ball one(integerValue(1));
    const Ball excess = Ball::subtract(Ball::divide(radicand, Ball::power(Ball(estimate), degree, working), working), one, working);
    const ErrorBound largestExcess = excess.magnitudeAbove();
    if (!largestExcess.isZero() && largestExcess.exponent() > -2) {
        throw InsufficientPrecision();
    }
    const ErrorBound neglected = largestExcess * largestExcess * ErrorBound(2.1 / static_cast<double>(degree), 0);
    const Ball correction = Ball::divideByInteger(excess, degree, working).withLargerRadius(neglected);
    return Ball::multiply(Ball(estimate), Ball::add(one, correction, working), digits + 2);
}

}

Ball rootOf(const Ball& radicand, std::uint64_t degree, std::int64_t digits)
{
    if (degree == 1) {
        return radicand;
    }
    if (degree == 2) {
        return Ball::squareRoot(radicand, digits);
    }
    if (degree <= largestDegreeInFixedPoint && digits <= mostDigitsInFixedPoint && radicand.sign() == 1) {
        const LeadingDigits leading = leadingDigitsOf(radicand.mid());
        if (!radicand.radius().isAtMost(leading, 0.25)) {
            throw InsufficientPrecision();
        }
        // |x^(1/n) - m^(1/n)| is below m^(1/n) |x - m| / m for x above 3/4 m.
        const Ball root = rootInFixedPoint(radicand.mid(), degree, digits);
        return radicand.isExact() ? root : root.withLargerRadius(root.magnitudeAbove() * radicand.radius() * ErrorBound::aboveReciprocalOf(leading));
    }
    // The powers of Newton's method take longer than a logarithm and an exponential beyond this degree, and at the
    // precisions of fixed point.
    constexpr std::uint64_t largestDegreeForNewton = 10'000;
    if (degree <= largestDegreeForNewton && digits > mostDigitsInFixedPoint && radicand.sign() == 1) {
        return rootByNewton(radicand, degree, digits);
    }
    const std::int64_t working = digits + 6;
    return exponentialOf(Ball::divideByInteger(naturalLogarithmOf(radicand, working), degree, working), working);
}

Ball quotientBall(const Value& numerator, const Value& denominator, std::int64_t digits)
{
    return Ball::divide(Ball(numerator), Ball(denominator), digits);
}

std::int64_t settledDigits(const Ball& ball) noexcept
{
    if (ball.isExact()) {
        return std::numeric_limits<std::int64_t>::max();
    }
    if (ball.mid().isZero()) {
        return std::numeric_limits<std::int64_t>::min() / 2;
    }
    return ball.mid().leadingDigitExponent() - ball.radius().exponent() - 1;
}

std::optional<Value> onlyBoundaryIn(const Ball& ball, const Precision& precision)
{
    // The boundaries have at most one digit more than the numbers they separate.
    if (!ball.sign()) {
        return ball.magnitudeAbove().exponent() < -(precision.count() + 1) ? std::optional<Value>(Value()) : std::nullopt;
    }
    const std::int64_t firstPlace = ball.mid().leadingDigitExponent();
    const std::int64_t places = precision.kind() == Precision::Kind::DecimalPlaces ? precision.count() + 1 : precision.count() - firstPlace;
    if (ball.radius().exponent() >= -(places + 1)) {
        return std::nullopt;
    }
    Value boundary = ball.mid().rounded(Precision::decimalPlaces(places));
    return ball.sign() == 0 || Ball(Value::subtract(ball.mid(), boundary), ball.radius()).sign() ? std::nullopt : std::optional<Value>(std::move(boundary));
}

Value roundedBeside(const Value& boundary, int side, const Precision& precision)
{
    if (side == 0) {
        return boundary.rounded(precision);
    }
    const bool isNegative = boundary.isZero() ? side < 0 : boundary.isNegative();
    if (boundary.isZero() || (side < 0) == isNegative) {
        return Value::roundedFromTruncation(isNegative, boundary.magnitude(), true, precision);
    }
    // Nearer to zero than the boundary: its digits are the ones of a number a little below it.
    const std::int64_t lastPlace = precision.kind() == Precision::Kind::DecimalPlaces ? precision.count() : precision.count() - boundary.leadingDigitExponent();
    const Value nearer = Value::subtract(boundary.absolute(), Value(false, powerOfTen(-(lastPlace + 3))));
    return Value::roundedFromTruncation(isNegative, nearer.magnitude(), true, precision);
}

namespace {

// True when the digits that the rounding cuts from the middle are far from the place where it turns: every number of
// the ball is rounded as the middle. False when it takes exact numbers to tell.
bool isRoundingSettled(const Ball& ball, const Precision& precision) noexcept
{
    const Value& middle = ball.mid();
    if (middle.isZero() || precision.count() > maximumDecimalExponent || precision.count() < -maximumDecimalExponent) {
        return false;
    }
    const std::int64_t unit = precision.kind() == Precision::Kind::SignificantDigits ? middle.leadingDigitExponent() - precision.count() + 1 : -precision.count();
    // Everything below is in units of the last digit kept.
    const std::int64_t radiusExponent = ball.radius().exponent() - unit;
    if (radiusExponent > -3) {
        return false;
    }
    const std::int64_t position = floorDiv(unit - 1, digitsPerLimb);
    const std::uint64_t scale = powerOfTenAsUint64(static_cast<unsigned>(unit - position * digitsPerLimb));
    const Magnitude& digits = middle.magnitude();
    const double cut = (static_cast<double>(digits.limbAt(position) % scale) + static_cast<double>(digits.limbAt(position - 1)) * 1e-18) / static_cast<double>(scale);
    const double margin = 1e-14 + ball.radius().mantissa() * (radiusExponent < -18 ? 1e-18 : 1 / static_cast<double>(powerOfTenAsUint64(static_cast<unsigned>(-radiusExponent))));
    switch (precision.mode()) {
    case RoundingMode::HalfEven:
    case RoundingMode::HalfAwayFromZero:
    case RoundingMode::HalfTowardZero:
        return std::abs(cut - 0.5) > margin;
    default:
        return cut > margin && cut < 1 - margin;
    }
}

}

std::optional<Value> roundedIfCertain(const Ball& ball, const Precision& precision)
{
    if (isRoundingSettled(ball, precision)) {
        return ball.mid().rounded(precision);
    }
    const Value low = ball.lowerEnd();
    const Value high = ball.upperEnd();
    if (precision.kind() == Precision::Kind::SignificantDigits && (low.signum() != high.signum() || low.isZero())) {
        return std::nullopt;
    }
    Value roundedLow = low.rounded(precision);
    if (!(roundedLow == high.rounded(precision))) {
        return std::nullopt;
    }
    return roundedLow;
}

}
