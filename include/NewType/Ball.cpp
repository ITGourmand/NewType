#include "NewType/Ball.hpp"

#include "NewType/Errors.hpp"
#include "NewType/IntegerRoots.hpp"
#include "NewType/ValueArithmetic.hpp"

#include <algorithm>
#include <cmath>

namespace NewType::Internal {

namespace {

// Covers the rounding of a few operations on doubles.
constexpr double roundingMargin = 1e-12;
constexpr double powersOfTenAsDoubles[] = {1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18};
// Beyond this distance between two exponents the smaller bound is below the rounding margin of the larger.
constexpr std::int64_t negligibleExponentGap = 30;

// The square root of a value that is not negative.
Ball rootOfExact(const Value& radicand, std::int64_t digits)
{
    Value root = squareRootTruncated(radicand, digits + 1).root;
    const ErrorBound radius = root.isZero() ? ErrorBound() : ErrorBound::powerOfTen(root.leadingDigitExponent() - digits);
    return Ball(std::move(root), radius);
}

}

LeadingDigits leadingDigitsOf(const Value& value) noexcept
{
    const Magnitude& magnitude = value.magnitude();
    const std::int64_t position = magnitude.highestPosition();
    const Limb top = magnitude.limbAt(position);
    const Limb next = magnitude.limbAt(position - 1);
    const int topDigits = digitCount(top);
    const double mantissa = (static_cast<double>(top) + static_cast<double>(next) * 1e-18) / powersOfTenAsDoubles[topDigits - 1];
    return {mantissa, position * digitsPerLimb + topDigits - 1};
}

ErrorBound::ErrorBound(double mantissa, std::int64_t exponent) noexcept
    : mantissa_(mantissa)
    , exponent_(exponent)
{
    if (mantissa_ <= 0) {
        mantissa_ = 0;
        exponent_ = 0;
        return;
    }
    while (mantissa_ >= 10) {
        mantissa_ = mantissa_ / 10 * (1 + roundingMargin);
        ++exponent_;
    }
    while (mantissa_ < 1) {
        mantissa_ = mantissa_ * 10 * (1 + roundingMargin);
        --exponent_;
    }
}

ErrorBound ErrorBound::powerOfTen(std::int64_t exponent) noexcept { return ErrorBound(1.0, exponent); }

ErrorBound ErrorBound::above(const Value& value) noexcept
{
    if (value.isZero()) {
        return {};
    }
    const LeadingDigits leading = leadingDigitsOf(value);
    return ErrorBound(leading.mantissa * (1 + roundingMargin), leading.exponent);
}

ErrorBound ErrorBound::aboveReciprocalOf(const LeadingDigits& value) noexcept
{
    return ErrorBound(1 / (value.mantissa * (1 - roundingMargin)) * (1 + roundingMargin), -value.exponent);
}

ErrorBound operator+(const ErrorBound& left, const ErrorBound& right) noexcept
{
    if (left.isZero()) {
        return right;
    }
    if (right.isZero()) {
        return left;
    }
    const ErrorBound& larger = left.exponent_ >= right.exponent_ ? left : right;
    const ErrorBound& smaller = left.exponent_ >= right.exponent_ ? right : left;
    const std::int64_t gap = larger.exponent_ - smaller.exponent_;
    if (gap > negligibleExponentGap) {
        return ErrorBound(larger.mantissa_ * (1 + roundingMargin), larger.exponent_);
    }
    return ErrorBound((larger.mantissa_ + smaller.mantissa_ * std::pow(10.0, -static_cast<double>(gap))) * (1 + roundingMargin), larger.exponent_);
}

ErrorBound operator*(const ErrorBound& left, const ErrorBound& right) noexcept
{
    if (left.isZero() || right.isZero()) {
        return {};
    }
    return ErrorBound(left.mantissa_ * right.mantissa_ * (1 + roundingMargin), left.exponent_ + right.exponent_);
}

ErrorBound ErrorBound::squareRoot() const noexcept
{
    if (isZero()) {
        return {};
    }
    // An even exponent under the root.
    const bool odd = exponent_ % 2 != 0;
    const double mantissa = odd ? mantissa_ * 10 : mantissa_;
    const std::int64_t exponent = odd ? exponent_ - 1 : exponent_;
    return ErrorBound(std::sqrt(mantissa) * (1 + roundingMargin), exponent / 2);
}

bool ErrorBound::isAtMost(const LeadingDigits& value, double fraction) const noexcept
{
    if (isZero()) {
        return true;
    }
    const std::int64_t gap = exponent_ - value.exponent;
    if (gap < -negligibleExponentGap) {
        return true;
    }
    if (gap > negligibleExponentGap) {
        return false;
    }
    return mantissa_ * std::pow(10.0, static_cast<double>(gap)) * (1 + roundingMargin) <= value.mantissa * fraction * (1 - roundingMargin);
}

Value ErrorBound::asValue() const
{
    if (isZero()) {
        return {};
    }
    const auto threeDigits = static_cast<std::uint64_t>(std::ceil(mantissa_ * 100 * (1 + roundingMargin)));
    return shifted(Value::fromUnsigned(threeDigits), exponent_ - 2);
}

std::optional<int> Ball::sign() const noexcept
{
    if (mid_.isZero()) {
        return isExact() ? std::optional<int>(0) : std::nullopt;
    }
    if (!radius_.isAtMost(leadingDigitsOf(mid_), 1.0)) {
        return std::nullopt;
    }
    return mid_.signum();
}

Ball Ball::timesPowerOfTen(std::int64_t exponent) const
{
    return Ball(shifted(mid_, exponent), radius_.timesPowerOfTen(exponent));
}

Ball Ball::rounded(std::int64_t digits) const
{
    if (mid_.isZero()) {
        return *this;
    }
    std::int64_t cut = mid_.leadingDigitExponent() - digits + 1;
    if (!radius_.isZero()) {
        cut = std::max(cut, radius_.exponent() - 2);
    }
    if (cut <= lowestDigitPower(mid_.magnitude())) {
        return *this;
    }
    return Ball(mid_.keepDigitsAtOrAbove(cut), radius_ + ErrorBound::powerOfTen(cut));
}

Ball Ball::add(const Ball& left, const Ball& right, std::int64_t digits)
{
    return Ball(left.mid_ + right.mid_, left.radius_ + right.radius_).rounded(digits);
}

Ball Ball::subtract(const Ball& left, const Ball& right, std::int64_t digits)
{
    return Ball(left.mid_ - right.mid_, left.radius_ + right.radius_).rounded(digits);
}

Ball Ball::multiply(const Ball& left, const Ball& right, std::int64_t digits)
{
    ErrorBound radius;
    if (!left.isExact() || !right.isExact()) {
        radius = ErrorBound::above(left.mid_) * right.radius_ + ErrorBound::above(right.mid_) * left.radius_ + left.radius_ * right.radius_;
    }
    return Ball(left.mid_ * right.mid_, radius).rounded(digits);
}

Ball Ball::divide(const Ball& dividend, const Ball& divisor, std::int64_t digits)
{
    if (divisor.mid_.isZero()) {
        if (divisor.isExact()) {
            throw DivisionByZero("NewType: division by zero");
        }
        throw InsufficientPrecision();
    }
    // A divisor much longer than the quotient only makes the division longer.
    const Magnitude& divisorDigits = divisor.mid_.magnitude();
    if (constexpr std::int64_t moreDigits = 4; (divisorDigits.highestPosition() - divisorDigits.lowestPosition() - moreDigits) * digitsPerLimb > digits) {
        return divide(dividend, divisor.rounded(digits + moreDigits), digits);
    }
    const LeadingDigits divisorLeading = leadingDigitsOf(divisor.mid_);
    // The divisor stays above half of its middle.
    if (!divisor.radius_.isAtMost(divisorLeading, 0.5)) {
        throw InsufficientPrecision();
    }
    Value quotient;
    ErrorBound radius;
    if (!dividend.mid_.isZero()) {
        quotient = Value::divide(dividend.mid_, divisor.mid_, digits + 1);
        radius = ErrorBound::powerOfTen(quotient.leadingDigitExponent() - digits);
    }
    if (!dividend.isExact() || !divisor.isExact()) {
        // |a / b - c / d| <= (|c| rb + |d| ra) / (|d| (|d| - rb)), and |d| - rb >= |d| / 2.
        const ErrorBound reciprocal = ErrorBound::aboveReciprocalOf(divisorLeading);
        const ErrorBound spread = ErrorBound::above(dividend.mid_) * divisor.radius_ + ErrorBound::above(divisor.mid_) * dividend.radius_;
        radius = radius + spread * reciprocal * reciprocal * ErrorBound(2.0, 0);
    }
    return Ball(std::move(quotient), radius);
}

Ball Ball::multiplyByInteger(const Ball& operand, std::int64_t factor, std::int64_t digits)
{
    const Value factorValue = integerValue(factor);
    return Ball(operand.mid_ * factorValue, operand.radius_ * ErrorBound::above(factorValue)).rounded(digits);
}

Ball Ball::divideByInteger(const Ball& operand, std::uint64_t divisor, std::int64_t digits)
{
    return divide(operand, Ball(Value::fromUnsigned(divisor)), digits);
}

Ball Ball::squareRoot(const Ball& operand, std::int64_t digits)
{
    const std::optional<int> sign = operand.sign();
    if (sign == -1) {
        throw std::domain_error("NewType: square root of a negative number");
    }
    if (sign == 0) {
        return {};
    }
    const Value middle = operand.mid_.isNegative() ? Value() : operand.mid_;
    const Ball root = rootOfExact(middle, digits);
    if (operand.isExact()) {
        return root;
    }
    if (sign == 1 && operand.radius_.isAtMost(leadingDigitsOf(operand.mid_), 0.25)) {
        // |sqrt(x) - sqrt(m)| = |x - m| / (sqrt(x) + sqrt(m)), where sqrt(x) + sqrt(m) is above 1.8 sqrt(m), and above the
        // middle found for sqrt(m).
        return root.withLargerRadius(operand.radius_ * ErrorBound::aboveReciprocalOf(leadingDigitsOf(root.mid_)));
    }
    // |sqrt(x) - sqrt(m)| <= sqrt(|x - m|) for x and m that are not negative.
    return root.withLargerRadius(operand.radius_.squareRoot());
}

Ball Ball::power(const Ball& base, std::uint64_t exponent, std::int64_t digits)
{
    Ball result(Value::fromUnsigned(1));
    Ball square = base;
    while (exponent != 0) {
        if ((exponent & 1) != 0) {
            result = multiply(result, square, digits);
        }
        exponent >>= 1;
        if (exponent != 0) {
            square = multiply(square, square, digits);
        }
    }
    return result;
}

}
