#pragma once

#include "NewType/DecimalExpansion.hpp"
#include "NewType/DecimalNumber.hpp"
#include "NewType/ExactFraction.hpp"

#include <compare>
#include <concepts>
#include <cstdint>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>

namespace NewType {

// An exact fraction, always reduced. Nothing is ever rounded: 1/3 stays 1/3, and its decimal expansion
// (finite, or a prefix followed by a block repeated forever) is computed on demand.
//
// Text accepted by the constructor: "3/4" "-7" "1.25" "1e-3" "0.(3)" "1.2(34)" "-0.1(6)" "1.5/3".
class Rational {
public:
    static constexpr std::int64_t defaultSignificantDigits = Decimal::defaultDivisionPrecision;
    static constexpr std::uint64_t defaultMaximumRepeatingDigits = 10'000'000;

    Rational() = default;

    template <MachineInteger BuiltinInteger>
    Rational(BuiltinInteger value) // NOLINT: implicit on purpose
        : Rational(Integer(value))
    {
    }
    // 0.1 is 1/10, as for a Decimal.
    template <std::floating_point BuiltinFloatingPoint>
    Rational(BuiltinFloatingPoint value) // NOLINT: implicit on purpose
        : Rational(Decimal(value))
    {
    }
    Rational(const Integer& integer) // NOLINT: implicit on purpose
        : fraction_(Internal::ExactFraction::fromInteger(integer.value_))
    {
    }
    template <NumberKind Kind>
        requires(Kind != NumberKind::Integer)
    Rational(const DecimalNumber<Kind>& decimal) // NOLINT: implicit on purpose
        : fraction_(Internal::ExactFraction::fromDecimal(decimal.value_))
    {
    }
    // Throws DivisionByZero when the denominator is zero.
    Rational(const Integer& numerator, const Integer& denominator);
    // Throws std::invalid_argument, std::domain_error or std::out_of_range.
    explicit Rational(std::string_view text);

    // The bridge between the number types of the library.
    [[nodiscard]] const Internal::ExactFraction& internalFraction() const noexcept { return fraction_; }
    [[nodiscard]] static Rational fromInternalFraction(Internal::ExactFraction fraction) { return fromFraction(std::move(fraction)); }

    [[nodiscard]] Integer numerator() const;
    [[nodiscard]] Integer denominator() const;
    [[nodiscard]] bool isZero() const noexcept { return fraction_.isZero(); }
    [[nodiscard]] bool isNegative() const noexcept { return fraction_.isNegative(); }
    [[nodiscard]] int signum() const noexcept { return fraction_.numerator().signum(); }
    [[nodiscard]] bool isInteger() const { return fraction_.isInteger(); }

    // True when the denominator only has the prime factors 2 and 5: 1/8 yes, 1/3 and 1/7 no.
    [[nodiscard]] bool hasFiniteDecimalExpansion() const { return fraction_.hasFiniteDecimalExpansion(); }
    // Digits between the point and the repeating block: 0 for 1/3, 1 for 1/6 = 0.1(6).
    [[nodiscard]] std::uint64_t nonRepeatingFractionLength() const { return fraction_.nonRepeatingFractionLength(); }
    // 0 for a finite expansion, otherwise the length of the repeating block (6 for 1/7); nullopt when
    // the length exceeds maximumRepeatingDigits and could not be found.
    [[nodiscard]] std::optional<std::uint64_t> repeatingBlockLength(std::uint64_t maximumRepeatingDigits = defaultMaximumRepeatingDigits) const;
    // Throws std::length_error when the repeating block is longer than maximumRepeatingDigits.
    [[nodiscard]] DecimalExpansion decimalExpansion(std::uint64_t maximumRepeatingDigits = defaultMaximumRepeatingDigits) const;

    // "1/3", "-5", "7/4".
    [[nodiscard]] std::string toString() const { return fraction_.toString(); }
    // Exactly decimalPlaces digits after the point, truncated toward zero. A larger decimalPlaces only
    // adds digits: the beginning never changes.
    [[nodiscard]] std::string toFixedPlaces(std::uint64_t decimalPlaces) const { return toFixedPlaces(decimalPlaces, RoundingMode::TowardZero); }
    // "0.(3)", "-0.1(6)", "1.25". Throws std::length_error when the repeating block is too long.
    [[nodiscard]] std::string toRepeatingNotation(std::uint64_t maximumRepeatingDigits = defaultMaximumRepeatingDigits) const;
    // The first and the last digits of a long number: "1234...7890.3333... (25 digits before the point)".
    [[nodiscard]] std::string preview(std::size_t edgeDigits = 20) const;
    // Truncated toward zero.
    [[nodiscard]] Decimal toDecimal(std::int64_t significantDigits = defaultSignificantDigits) const;
    // The exact value rounded once: Rational("2/3").toDecimal(Precision::decimalPlaces(3)) is 0.667.
    [[nodiscard]] Decimal toDecimal(const Precision& precision) const;
    // "0.667", "2.50": exactly decimalPlaces digits after the point, rounded.
    [[nodiscard]] std::string toFixedPlaces(std::uint64_t decimalPlaces, RoundingMode mode) const { return fraction_.toFixedPlacesString(decimalPlaces, mode); }
    // To an integer.
    [[nodiscard]] Integer rounded(RoundingMode mode) const;
    [[nodiscard]] Decimal toDecimalTruncatedToPlaces(std::uint64_t decimalPlaces) const;
    // The exact value when the expansion is finite.
    [[nodiscard]] std::optional<Decimal> toExactDecimal() const;

    // Integer(x), truncated toward zero as Integer(2.5) is.
    explicit operator Integer() const;
    // x - Integer(x), with the sign of x.
    [[nodiscard]] Rational fractionalPart() const;
    // Integer(dividend / divisor), faster.
    [[nodiscard]] static Integer integerQuotient(const Rational& dividend, const Rational& divisor);

    [[nodiscard]] Rational operator-() const { return fromFraction(fraction_.negated()); }
    [[nodiscard]] Rational operator+() const { return *this; }
    // Throws DivisionByZero for zero.
    [[nodiscard]] Rational reciprocal() const { return fromFraction(fraction_.reciprocal()); }

    Rational& operator+=(const Rational& other)
    {
        fraction_.addInPlace(other.fraction_);
        return *this;
    }
    Rational& operator-=(const Rational& other)
    {
        fraction_.subtractInPlace(other.fraction_);
        return *this;
    }
    Rational& operator*=(const Rational& other)
    {
        fraction_.multiplyInPlace(other.fraction_);
        return *this;
    }
    Rational& operator/=(const Rational& other)
    {
        fraction_ = Internal::ExactFraction::divide(fraction_, other.fraction_);
        return *this;
    }
    // Remainder with the sign of the dividend: a - b * trunc(a / b).
    Rational& operator%=(const Rational& other)
    {
        fraction_ = Internal::ExactFraction::remainder(fraction_, other.fraction_);
        return *this;
    }
    // r += 2, r < 10: a builtin integer is combined directly, without a fraction built for it.
    template <MachineInteger BuiltinInteger>
    Rational& operator+=(BuiltinInteger value)
    {
        fraction_.addBuiltinInteger(Internal::magnitudeOfBuiltin(value), Internal::isNegativeBuiltin(value));
        return *this;
    }
    template <MachineInteger BuiltinInteger>
    Rational& operator-=(BuiltinInteger value)
    {
        fraction_.addBuiltinInteger(Internal::magnitudeOfBuiltin(value), !Internal::isNegativeBuiltin(value));
        return *this;
    }
    template <MachineInteger BuiltinInteger>
    Rational& operator*=(BuiltinInteger value)
    {
        fraction_.multiplyByBuiltinInteger(Internal::magnitudeOfBuiltin(value), Internal::isNegativeBuiltin(value));
        return *this;
    }
    template <MachineInteger BuiltinInteger>
    [[nodiscard]] friend bool operator==(const Rational& left, BuiltinInteger right)
    {
        return left.fraction_.compareWithBuiltinInteger(Internal::magnitudeOfBuiltin(right), Internal::isNegativeBuiltin(right)) == 0;
    }
    template <MachineInteger BuiltinInteger>
    [[nodiscard]] friend std::strong_ordering operator<=>(const Rational& left, BuiltinInteger right)
    {
        return left.fraction_.compareWithBuiltinInteger(Internal::magnitudeOfBuiltin(right), Internal::isNegativeBuiltin(right)) <=> 0;
    }
    Rational& operator++() { return *this += 1; }
    Rational& operator--() { return *this -= 1; }
    Rational operator++(int)
    {
        Rational previous = *this;
        ++*this;
        return previous;
    }
    Rational operator--(int)
    {
        Rational previous = *this;
        --*this;
        return previous;
    }

    friend Rational operator+(Rational left, const Rational& right)
    {
        left += right;
        return left;
    }
    friend Rational operator-(Rational left, const Rational& right)
    {
        left -= right;
        return left;
    }
    friend Rational operator*(Rational left, const Rational& right)
    {
        left *= right;
        return left;
    }
    friend Rational operator/(Rational left, const Rational& right)
    {
        left /= right;
        return left;
    }
    friend Rational operator%(Rational left, const Rational& right)
    {
        left %= right;
        return left;
    }

    [[nodiscard]] int compare(const Rational& other) const { return Internal::ExactFraction::compare(fraction_, other.fraction_); }
    friend bool operator==(const Rational& left, const Rational& right) { return Internal::ExactFraction::equal(left.fraction_, right.fraction_); }
    friend std::strong_ordering operator<=>(const Rational& left, const Rational& right) { return left.compare(right) <=> 0; }

    friend std::ostream& operator<<(std::ostream& output, const Rational& value) { return output << value.toString(); }

private:
    Internal::ExactFraction fraction_;

    [[nodiscard]] static Rational fromFraction(Internal::ExactFraction fraction)
    {
        Rational result;
        result.fraction_ = std::move(fraction);
        return result;
    }
};

}

template <>
struct std::hash<NewType::Rational> {
    [[nodiscard]] std::size_t operator()(const NewType::Rational& number) const { return NewType::Internal::hashOf(number); }
};
