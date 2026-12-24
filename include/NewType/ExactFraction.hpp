#pragma once

#include "NewType/DecimalExpansion.hpp"
#include "NewType/MagnitudeStorage.hpp"
#include "NewType/Value.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace NewType::Internal {

struct ExpansionLimits {
    // The longest repeating block searched by simulation (large denominators) or written out as digits;
    // beyond it, std::length_error or nullopt.
    std::uint64_t maxRepeatingDigits = 10'000'000;
};

// numerator / denominator, always reduced, with a positive denominator; zero is 0/1. Operations follow Knuth's
// rational arithmetic (TAOCP 4.5.1): partial gcds reduce the operands before multiplying, instead of reducing a huge
// product at the end. The expansion is finite exactly when the denominator only has the factors 2 and 5; otherwise,
// with denominator = 2^a * 5^b * m, a prefix of max(a, b) digits is followed by a block whose length is the
// multiplicative order of 10 modulo m. A fraction moved away is zero.
class ExactFraction {
public:
    ExactFraction() noexcept
        : denominator_(Magnitude::fromUnsigned(1))
    {
    }
    ExactFraction(const ExactFraction&) noexcept = default;
    ExactFraction& operator=(const ExactFraction&) noexcept = default;
    ExactFraction(ExactFraction&& other) noexcept
        : numerator_(std::move(other.numerator_))
        , denominator_(std::move(other.denominator_))
    {
        other.denominator_.becomeInteger(1);
    }
    ExactFraction& operator=(ExactFraction&& other) noexcept
    {
        if (this != &other) {
            numerator_ = std::move(other.numerator_);
            denominator_ = std::move(other.denominator_);
            other.denominator_.becomeInteger(1);
        }
        return *this;
    }
    ~ExactFraction() = default;

    [[nodiscard]] static ExactFraction fromInteger(Value integer) noexcept { return ExactFraction(std::move(integer), Magnitude::fromUnsigned(1)); }
    // Without the search of a common factor: the caller knows that there is none, and that the denominator is positive.
    [[nodiscard]] static ExactFraction fromReduced(Value numerator, Magnitude denominator) noexcept { return ExactFraction(std::move(numerator), std::move(denominator)); }
    // Reduced; throws DivisionByZero for a zero denominator.
    [[nodiscard]] static ExactFraction fromIntegers(const Value& integerNumerator, const Magnitude& denominatorMagnitude);
    // 1.25 -> 5/4.
    [[nodiscard]] static ExactFraction fromDecimal(const Value& decimal);

    [[nodiscard]] const Value& numerator() const noexcept { return numerator_; }
    [[nodiscard]] const Magnitude& denominator() const noexcept { return denominator_; }
    [[nodiscard]] bool isZero() const noexcept { return numerator_.isZero(); }
    [[nodiscard]] bool isNegative() const noexcept { return numerator_.isNegative(); }
    [[nodiscard]] bool isInteger() const noexcept { return denominator_.isIntegerBelowLimbBase() && denominator_.integerBelowLimbBase() == 1; }

    [[nodiscard]] ExactFraction negated() const;
    [[nodiscard]] ExactFraction absolute() const;
    [[nodiscard]] ExactFraction reciprocal() const;
    [[nodiscard]] static int compare(const ExactFraction& left, const ExactFraction& right);
    [[nodiscard]] static bool equal(const ExactFraction& left, const ExactFraction& right);

    // In place; an operation that throws changes nothing. Integers cost here what they cost in an Integer, and
    // n/d + k = (n + kd)/d needs no reduction.
    void addInPlace(const ExactFraction& other)
    {
        if (!other.isInteger()) {
            *this = sumOfFractions(*this, other);
        } else if (isInteger()) {
            numerator_.addInPlace(other.numerator_);
        } else {
            numerator_.addInPlace(Value::multiply(other.numerator_, Value(false, denominator_)));
        }
    }
    void subtractInPlace(const ExactFraction& other)
    {
        if (!other.isInteger()) {
            *this = sumOfFractions(*this, other.negated());
        } else if (isInteger()) {
            numerator_.subtractInPlace(other.numerator_);
        } else {
            numerator_.subtractInPlace(Value::multiply(other.numerator_, Value(false, denominator_)));
        }
    }
    void multiplyInPlace(const ExactFraction& other)
    {
        if (isInteger() && other.isInteger()) {
            numerator_.multiplyInPlace(other.numerator_);
        } else {
            *this = productOfFractions(*this, other);
        }
    }
    // The same with a builtin integer given as a magnitude and a sign.
    void addBuiltinInteger(std::uint64_t magnitude, bool negative)
    {
        if (isInteger()) {
            numerator_.addBuiltinInteger(magnitude, negative);
        } else {
            addInPlace(fromInteger(Value(negative, Magnitude::fromUnsigned(magnitude))));
        }
    }
    void multiplyByBuiltinInteger(std::uint64_t magnitude, bool negative)
    {
        if (isInteger()) {
            numerator_.multiplyByBuiltinInteger(magnitude, negative);
        } else {
            multiplyInPlace(fromInteger(Value(negative, Magnitude::fromUnsigned(magnitude))));
        }
    }
    [[nodiscard]] int compareWithBuiltinInteger(std::uint64_t magnitude, bool negative) const
    {
        return isInteger() ? numerator_.compareWithBuiltinInteger(magnitude, negative) : compare(*this, fromInteger(Value(negative, Magnitude::fromUnsigned(magnitude))));
    }
    [[nodiscard]] static ExactFraction add(const ExactFraction& left, const ExactFraction& right)
    {
        ExactFraction sum = left;
        sum.addInPlace(right);
        return sum;
    }
    [[nodiscard]] static ExactFraction subtract(const ExactFraction& left, const ExactFraction& right)
    {
        ExactFraction difference = left;
        difference.subtractInPlace(right);
        return difference;
    }
    [[nodiscard]] static ExactFraction multiply(const ExactFraction& left, const ExactFraction& right)
    {
        ExactFraction product = left;
        product.multiplyInPlace(right);
        return product;
    }
    [[nodiscard]] static ExactFraction divide(const ExactFraction& dividend, const ExactFraction& divisor);
    // trunc(dividend / divisor), without the reduction of the quotient.
    [[nodiscard]] static Value integerQuotient(const ExactFraction& dividend, const ExactFraction& divisor);
    // dividend - divisor * trunc(dividend / divisor), with the sign of the dividend.
    [[nodiscard]] static ExactFraction remainder(const ExactFraction& dividend, const ExactFraction& divisor);
    [[nodiscard]] ExactFraction raisedTo(std::int64_t exponent) const;

    [[nodiscard]] Value integerPartTruncated() const;
    [[nodiscard]] ExactFraction fractionalPart() const;

    [[nodiscard]] std::optional<Value> toExactDecimal() const;
    // The exact value rounded once.
    [[nodiscard]] Value toDecimal(const Precision& precision) const { return Value::divide(numerator_, Value(false, denominator_), precision); }
    // "-123.4560": exactly decimalPlaces digits after the point.
    [[nodiscard]] std::string toFixedPlacesString(std::uint64_t decimalPlaces, RoundingMode mode) const;

    [[nodiscard]] bool hasFiniteDecimalExpansion() const;
    [[nodiscard]] std::uint64_t nonRepeatingFractionLength() const;
    // 0 for a finite expansion; nullopt when the block exceeds limits.maxRepeatingDigits and was not found.
    [[nodiscard]] std::optional<std::uint64_t> repeatingBlockLength(const ExpansionLimits& limits = {}) const;
    // Throws std::length_error when the block exceeds the limit.
    [[nodiscard]] DecimalExpansion decimalExpansion(const ExpansionLimits& limits = {}) const;

    // "n" or "n/d", the sign on the numerator.
    [[nodiscard]] std::string toString() const;

private:
    Value numerator_;
    Magnitude denominator_;

    [[nodiscard]] static ExactFraction sumOfFractions(const ExactFraction& left, const ExactFraction& right);
    [[nodiscard]] static ExactFraction productOfFractions(const ExactFraction& left, const ExactFraction& right);

    // The caller guarantees the reduced form.
    ExactFraction(Value reducedNumerator, Magnitude positiveDenominator) noexcept
        : numerator_(std::move(reducedNumerator))
        , denominator_(std::move(positiveDenominator))
    {
    }
};

}
