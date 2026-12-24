#pragma once

#include "NewType/MagnitudeStorage.hpp"
#include "NewType/Rounding.hpp"

#include <cstdint>
#include <iosfwd>
#include <string>
#include <string_view>
#include <utility>

namespace NewType::Internal {

// An exact signed decimal, shared by Decimal, Integer and Fractional, which apply their own rule on top.
// Zero is never negative, and a value moved away is zero.
class Value {
public:
    Value() = default;
    Value(bool negative, Magnitude magnitude) noexcept
        : negative_(negative && !magnitude.isZero())
        , magnitude_(std::move(magnitude))
    {
    }
    Value(const Value&) noexcept = default;
    Value& operator=(const Value&) noexcept = default;
    Value(Value&& other) noexcept
        : negative_(std::exchange(other.negative_, false))
        , magnitude_(std::move(other.magnitude_))
    {
    }
    Value& operator=(Value&& other) noexcept
    {
        const bool negative = std::exchange(other.negative_, false);
        magnitude_ = std::move(other.magnitude_);
        negative_ = negative;
        return *this;
    }
    ~Value() = default;

    // A decimal ("-12.5", "1e-3") or a power with an integer exponent ("10^19", "2**64", "0.5^-3").
    [[nodiscard]] static Value parse(std::string_view text);
    [[nodiscard]] static Value fromSigned(std::int64_t value) noexcept
    {
        // -(value + 1) + 1 does not overflow for INT64_MIN.
        return value >= 0 ? fromUnsigned(static_cast<std::uint64_t>(value))
                          : Value(true, Magnitude::fromUnsigned(static_cast<std::uint64_t>(-(value + 1)) + 1));
    }
    [[nodiscard]] static Value fromUnsigned(std::uint64_t value) noexcept { return Value(false, Magnitude::fromUnsigned(value)); }

    [[nodiscard]] bool isZero() const noexcept { return magnitude_.isZero(); }
    [[nodiscard]] bool isInteger() const noexcept { return isZero() || magnitude_.lowestPosition() >= 0; }
    [[nodiscard]] bool isNegative() const noexcept { return negative_; }
    [[nodiscard]] int signum() const noexcept { return isZero() ? 0 : (negative_ ? -1 : 1); }
    [[nodiscard]] const Magnitude& magnitude() const noexcept { return magnitude_; }
    // Precondition: not zero.
    [[nodiscard]] std::int64_t leadingDigitExponent() const noexcept;
    [[nodiscard]] std::uint64_t significantDigitCount() const noexcept;

    [[nodiscard]] Value negated() const noexcept { return Value(!negative_, magnitude_); }
    [[nodiscard]] Value absolute() const noexcept { return Value(false, magnitude_); }
    void negate() noexcept { negative_ = !negative_ && !magnitude_.isZero(); }

    [[nodiscard]] static int compare(const Value& left, const Value& right)
    {
        if (left.magnitude_.isIntegerBelowLimbBase() && right.magnitude_.isIntegerBelowLimbBase()) [[likely]] {
            if (left.negative_ != right.negative_) {
                return left.negative_ ? -1 : 1;
            }
            const Limb leftLimb = left.magnitude_.integerBelowLimbBase();
            const Limb rightLimb = right.magnitude_.integerBelowLimbBase();
            const int ordering = (leftLimb > rightLimb) - (leftLimb < rightLimb);
            return left.negative_ ? -ordering : ordering;
        }
        return compareAnyValues(left, right);
    }
    [[nodiscard]] static bool equal(const Value& left, const Value& right)
    {
        if (left.magnitude_.isIntegerBelowLimbBase() && right.magnitude_.isIntegerBelowLimbBase()) [[likely]] {
            return left.negative_ == right.negative_ && left.magnitude_.integerBelowLimbBase() == right.magnitude_.integerBelowLimbBase();
        }
        return left.negative_ == right.negative_ && equalMagnitudes(left, right);
    }
    [[nodiscard]] static Value add(const Value& left, const Value& right)
    {
        return areIntegersBelowLimbBase(left, right) ? sumOfSmallIntegers(left, right, right.negative_) : sumOfAnyValues(left, right, right.negative_);
    }
    [[nodiscard]] static Value subtract(const Value& left, const Value& right)
    {
        return areIntegersBelowLimbBase(left, right) ? sumOfSmallIntegers(left, right, !right.negative_) : sumOfAnyValues(left, right, !right.negative_);
    }
    [[nodiscard]] static Value multiply(const Value& left, const Value& right)
    {
        return areIntegersBelowLimbBase(left, right) ? productOfSmallIntegers(left, right) : productOfAnyValues(left, right);
    }

    // In place. Two integers below 10^18, the numbers of counting loops, are combined here without a call.
    void addInPlace(const Value& other)
    {
        if (other.magnitude_.isIntegerBelowLimbBase() && addedSmallInteger(other.magnitude_.integerBelowLimbBase(), other.negative_)) [[likely]] {
            return;
        }
        addAnyValue(other, other.negative_);
    }
    void subtractInPlace(const Value& other)
    {
        if (other.magnitude_.isIntegerBelowLimbBase() && addedSmallInteger(other.magnitude_.integerBelowLimbBase(), !other.negative_)) [[likely]] {
            return;
        }
        addAnyValue(other, !other.negative_);
    }
    void multiplyInPlace(const Value& other)
    {
        if (magnitude_.isIntegerBelowLimbBase() && other.magnitude_.isIntegerBelowLimbBase()) [[likely]] {
            multiplyByIntegerBelowLimbBase(other.magnitude_.integerBelowLimbBase(), other.negative_);
        } else {
            multiplyByAnyValue(other);
        }
    }

    // The same with a builtin integer given as a magnitude and a sign, without building a number for it.
    void addBuiltinInteger(std::uint64_t magnitude, bool negative)
    {
        if (magnitude < limbBase && addedSmallInteger(magnitude, negative)) [[likely]] {
            return;
        }
        addAnyValue(Value(false, Magnitude::fromUnsigned(magnitude)), negative);
    }
    void multiplyByBuiltinInteger(std::uint64_t magnitude, bool negative)
    {
        if (magnitude < limbBase && magnitude_.isIntegerBelowLimbBase()) [[likely]] {
            multiplyByIntegerBelowLimbBase(magnitude, negative);
        } else {
            multiplyByAnyValue(Value(negative, Magnitude::fromUnsigned(magnitude)));
        }
    }
    // The quotient, truncated toward zero, and the remainder of an integer.
    void divideByBuiltinInteger(std::uint64_t magnitude, bool negative)
    {
        if (magnitude != 0 && magnitude_.isIntegerBelowLimbBase()) [[likely]] {
            const Limb quotient = magnitude_.integerBelowLimbBase() / magnitude;
            magnitude_.becomeInteger(quotient);
            negative_ = negative_ != negative && quotient != 0;
        } else {
            divideAnyValue(magnitude, negative);
        }
    }
    void takeRemainderByBuiltinInteger(std::uint64_t magnitude)
    {
        if (magnitude != 0 && magnitude_.isIntegerBelowLimbBase()) [[likely]] {
            const Limb remainder = magnitude_.integerBelowLimbBase() % magnitude;
            magnitude_.becomeInteger(remainder);
            negative_ = negative_ && remainder != 0;
        } else {
            takeRemainderOfAnyValue(magnitude);
        }
    }
    [[nodiscard]] int compareWithBuiltinInteger(std::uint64_t magnitude, bool negative) const
    {
        if (magnitude < limbBase && magnitude_.isIntegerBelowLimbBase()) [[likely]] {
            if (negative_ != negative) {
                return negative_ ? -1 : 1;
            }
            const Limb ownMagnitude = magnitude_.integerBelowLimbBase();
            const int ordering = (ownMagnitude > magnitude) - (ownMagnitude < magnitude);
            return negative_ ? -ordering : ordering;
        }
        return compareAnyValues(*this, Value(negative, Magnitude::fromUnsigned(magnitude)));
    }
    // Exact. Throws std::domain_error for zero to a negative power, std::invalid_argument when a negative power
    // is not a finite decimal (3^-1), std::length_error when the result is too long to be stored.
    [[nodiscard]] Value raisedTo(std::int64_t exponent) const;
    // Truncated toward zero to significantDigits digits; throws DivisionByZero for a zero divisor.
    [[nodiscard]] static Value divide(const Value& dividend, const Value& divisor, std::int64_t significantDigits);
    // The exact quotient, rounded once; throws DivisionByZero for a zero divisor.
    [[nodiscard]] static Value divide(const Value& dividend, const Value& divisor, const Precision& precision);
    // Truncated toward zero; the remainder has the sign of the dividend.
    [[nodiscard]] static Value divideInteger(const Value& dividend, const Value& divisor)
    {
        if (areIntegersBelowLimbBase(dividend, divisor) && !divisor.isZero()) [[likely]] {
            return Value(dividend.negative_ != divisor.negative_, Magnitude::fromUnsigned(dividend.magnitude_.integerBelowLimbBase() / divisor.magnitude_.integerBelowLimbBase()));
        }
        return quotientOfLong(dividend, divisor);
    }
    [[nodiscard]] static Value remainder(const Value& dividend, const Value& divisor)
    {
        if (areIntegersBelowLimbBase(dividend, divisor) && !divisor.isZero()) [[likely]] {
            return Value(dividend.negative_, Magnitude::fromUnsigned(dividend.magnitude_.integerBelowLimbBase() % divisor.magnitude_.integerBelowLimbBase()));
        }
        return remainderOfLong(dividend, divisor);
    }

    // Of integers.
    [[nodiscard]] static Value greatestCommonDivisor(const Value& first, const Value& second);

    // `power` is the exponent of a digit's weight; roundedAt rounds half away from zero.
    [[nodiscard]] Value keepDigitsAtOrAbove(std::int64_t power) const;
    [[nodiscard]] Value keepDigitsBelow(std::int64_t power) const;
    [[nodiscard]] Value roundedAt(std::int64_t power) const;
    [[nodiscard]] Value rounded(const Precision& precision) const;
    // The value sign * (magnitude + something below every digit asked for, when hasMoreBelow), rounded.
    [[nodiscard]] static Value roundedFromTruncation(bool negative, const Magnitude& magnitude, bool hasMoreBelow, const Precision& precision);

    [[nodiscard]] bool reciprocalHasFiniteExpansion() const;

    [[nodiscard]] std::string toString(bool scientific = false) const;
    // Stops when the stream fails.
    void write(std::ostream& os, bool scientific = false) const;
    // os << value: the same text, within the width of the stream.
    void insertInto(std::ostream& os) const;
    [[nodiscard]] double toDouble() const;
    // Truncated toward zero; throws std::out_of_range outside the int64_t range.
    [[nodiscard]] std::int64_t toInt64() const;
    // Truncated toward zero; throws std::out_of_range for a negative integer part and from 2^64 on.
    [[nodiscard]] std::uint64_t toUint64() const;

private:
    bool negative_ = false;
    Magnitude magnitude_;

    [[nodiscard]] static Value read(std::string_view text);
    // this += (otherNegative ? -otherMagnitude : otherMagnitude) for otherMagnitude < 10^18, when this is an
    // integer below 10^18 or a longer integer whose lowest limb alone changes; false otherwise.
    [[nodiscard]] bool addedSmallInteger(Limb otherMagnitude, bool otherNegative) noexcept
    {
        if (magnitude_.isIntegerBelowLimbBase()) [[likely]] {
            addIntegerBelowLimbBase(otherMagnitude, otherNegative);
            return true;
        }
        return magnitude_.adjustLowestLimbOfInteger(otherMagnitude, negative_ != otherNegative);
    }
    // this += (otherNegative ? -otherMagnitude : otherMagnitude), both below 10^18.
    void addIntegerBelowLimbBase(Limb otherMagnitude, bool otherNegative) noexcept
    {
        const Limb ownMagnitude = magnitude_.integerBelowLimbBase();
        if (negative_ == otherNegative) {
            const Limb sum = ownMagnitude + otherMagnitude;
            if (sum < limbBase) [[likely]] {
                magnitude_.becomeInteger(sum);
            } else {
                magnitude_.becomeInteger(sum - limbBase, 1);
            }
            negative_ = otherNegative && sum != 0;
        } else if (ownMagnitude >= otherMagnitude) {
            magnitude_.becomeInteger(ownMagnitude - otherMagnitude);
            negative_ = negative_ && ownMagnitude != otherMagnitude;
        } else {
            magnitude_.becomeInteger(otherMagnitude - ownMagnitude);
            negative_ = otherNegative;
        }
    }
    void multiplyByIntegerBelowLimbBase(Limb otherMagnitude, bool otherNegative) noexcept
    {
        const Uint128 product = static_cast<Uint128>(magnitude_.integerBelowLimbBase()) * otherMagnitude;
        if (product < limbBase) [[likely]] {
            magnitude_.becomeInteger(static_cast<Limb>(product));
        } else {
            const WordDivision split = divideByLimbBase(product);
            magnitude_.becomeInteger(split.remainder, split.quotient);
        }
        negative_ = negative_ != otherNegative && product != 0;
    }
    [[nodiscard]] static bool areIntegersBelowLimbBase(const Value& left, const Value& right) noexcept
    {
        return left.magnitude_.isIntegerBelowLimbBase() && right.magnitude_.isIntegerBelowLimbBase();
    }
    [[nodiscard]] static Value sumOfSmallIntegers(const Value& left, const Value& right, bool rightNegative) noexcept
    {
        Value sum = left;
        sum.addIntegerBelowLimbBase(right.magnitude_.integerBelowLimbBase(), rightNegative);
        return sum;
    }
    [[nodiscard]] static Value productOfSmallIntegers(const Value& left, const Value& right) noexcept
    {
        Value product = left;
        product.multiplyByIntegerBelowLimbBase(right.magnitude_.integerBelowLimbBase(), right.negative_);
        return product;
    }
    [[nodiscard]] static Value quotientOfLong(const Value& dividend, const Value& divisor);
    [[nodiscard]] static Value remainderOfLong(const Value& dividend, const Value& divisor);
    void divideAnyValue(std::uint64_t divisor, bool divisorNegative);
    void takeRemainderOfAnyValue(std::uint64_t divisor);
    [[nodiscard]] static Value sumOfAnyValues(const Value& left, const Value& right, bool rightNegative);
    [[nodiscard]] static Value productOfAnyValues(const Value& left, const Value& right);
    void addAnyValue(const Value& other, bool otherNegative);
    void multiplyByAnyValue(const Value& other);
    [[nodiscard]] static int compareAnyValues(const Value& left, const Value& right);
    [[nodiscard]] static bool equalMagnitudes(const Value& left, const Value& right);
};

}
