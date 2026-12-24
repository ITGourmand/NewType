#pragma once

#include "NewType/Value.hpp"

#include <cstdint>
#include <optional>
#include <stdexcept>

namespace NewType::Internal {

// Thrown by the operations on balls when an operand is too wide for the result to mean anything: a divisor that
// may be zero, the logarithm of a number that may be negative. The computation starts again with more digits.
class InsufficientPrecision : public std::runtime_error {
public:
    InsufficientPrecision()
        : std::runtime_error("NewType: more digits are needed")
    {
    }
};

// The first digits of a number that is not zero: mantissa * 10^exponent with the mantissa in [1, 10), within a
// relative error of 10^-14.
struct LeadingDigits {
    double mantissa;
    std::int64_t exponent;
};
[[nodiscard]] LeadingDigits leadingDigitsOf(const Value& value) noexcept;

// An upper bound of a real that is not negative: mantissa * 10^exponent with the mantissa in [1, 10), or zero.
// Every operation rounds up.
class ErrorBound {
public:
    constexpr ErrorBound() noexcept = default;
    // Any mantissa that is not negative.
    ErrorBound(double mantissa, std::int64_t exponent) noexcept;
    [[nodiscard]] static ErrorBound powerOfTen(std::int64_t exponent) noexcept;
    // At least |value|.
    [[nodiscard]] static ErrorBound above(const Value& value) noexcept;
    // At least 1 / |value|, for a value that is not zero.
    [[nodiscard]] static ErrorBound aboveReciprocalOf(const LeadingDigits& value) noexcept;

    [[nodiscard]] bool isZero() const noexcept { return mantissa_ == 0; }
    [[nodiscard]] double mantissa() const noexcept { return mantissa_; }
    [[nodiscard]] std::int64_t exponent() const noexcept { return exponent_; }

    friend ErrorBound operator+(const ErrorBound& left, const ErrorBound& right) noexcept;
    friend ErrorBound operator*(const ErrorBound& left, const ErrorBound& right) noexcept;
    [[nodiscard]] ErrorBound timesPowerOfTen(std::int64_t shift) const noexcept { return isZero() ? *this : ErrorBound(mantissa_, exponent_ + shift); }
    [[nodiscard]] ErrorBound squareRoot() const noexcept;
    // True when the bound is certainly at most fraction * |value|.
    [[nodiscard]] bool isAtMost(const LeadingDigits& value, double fraction) const noexcept;
    // A decimal with three digits, at or above the bound.
    [[nodiscard]] Value asValue() const;

private:
    double mantissa_ = 0;
    std::int64_t exponent_ = 0;
};

// The real numbers within `radius` of `mid`. Operations keep `digits` significant digits of the middle and add
// what they cut, and what their operands leave uncertain, to the radius: the exact result is always in the ball.
class Ball {
public:
    Ball() = default;
    explicit Ball(Value exact)
        : mid_(std::move(exact))
    {
    }
    Ball(Value mid, ErrorBound radius)
        : mid_(std::move(mid))
        , radius_(radius)
    {
    }

    [[nodiscard]] const Value& mid() const noexcept { return mid_; }
    [[nodiscard]] const ErrorBound& radius() const noexcept { return radius_; }
    [[nodiscard]] bool isExact() const noexcept { return radius_.isZero(); }
    // 1 or -1 when every number of the ball has that sign, 0 for the exact zero, nothing when the ball holds zero
    // among other numbers.
    [[nodiscard]] std::optional<int> sign() const noexcept;
    // At least |x| for every x of the ball.
    [[nodiscard]] ErrorBound magnitudeAbove() const noexcept { return ErrorBound::above(mid_) + radius_; }
    [[nodiscard]] Value lowerEnd() const { return Value::subtract(mid_, radius_.asValue()); }
    [[nodiscard]] Value upperEnd() const { return Value::add(mid_, radius_.asValue()); }

    [[nodiscard]] Ball negated() const { return Ball(mid_.negated(), radius_); }
    [[nodiscard]] Ball absolute() const { return Ball(mid_.absolute(), radius_); }
    [[nodiscard]] Ball timesPowerOfTen(std::int64_t exponent) const;
    [[nodiscard]] Ball withLargerRadius(const ErrorBound& extra) const { return Ball(mid_, radius_ + extra); }
    // The middle cut to `digits` significant digits, and never below a hundredth of the radius.
    [[nodiscard]] Ball rounded(std::int64_t digits) const;

    [[nodiscard]] static Ball add(const Ball& left, const Ball& right, std::int64_t digits);
    [[nodiscard]] static Ball subtract(const Ball& left, const Ball& right, std::int64_t digits);
    [[nodiscard]] static Ball multiply(const Ball& left, const Ball& right, std::int64_t digits);
    // Throws DivisionByZero for the exact zero divisor, InsufficientPrecision for a divisor that may be zero.
    [[nodiscard]] static Ball divide(const Ball& dividend, const Ball& divisor, std::int64_t digits);
    [[nodiscard]] static Ball multiplyByInteger(const Ball& operand, std::int64_t factor, std::int64_t digits);
    [[nodiscard]] static Ball divideByInteger(const Ball& operand, std::uint64_t divisor, std::int64_t digits);
    // The numbers of the ball below zero count as zero; throws std::domain_error when all of them are negative.
    [[nodiscard]] static Ball squareRoot(const Ball& operand, std::int64_t digits);
    [[nodiscard]] static Ball power(const Ball& base, std::uint64_t exponent, std::int64_t digits);

private:
    Value mid_;
    ErrorBound radius_;
};

}
