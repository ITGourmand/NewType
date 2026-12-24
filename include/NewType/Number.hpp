#pragma once

#include "NewType/Giant.hpp"
#include "NewType/Rational.hpp"
#include "NewType/Real.hpp"
#include "NewType/Rounding.hpp"
#include "NewType/TextStream.hpp"

#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <variant>

namespace NewType {

// An exact number that picks its representation: a Rational, which stores its digits; a Giant, a sum of powers of
// ten for a number with too many digits to store, such as 10^(40^40) - 1; or a Real, the exact form of a number
// written with roots, pi, e and functions. A result goes back to the simplest one that holds it: sqrt(2)^2 is the
// rational 2, 10^(40^40) - 10^(40^40) + 7 is the rational 7.
//
// Giants combine with fractions and with each other. A giant and an irrational number can be compared, but not
// combined: std::invalid_argument says so.
class Number {
public:
    // A giant with fewer digits than this on both sides of the point is stored as a fraction.
    static constexpr std::uint64_t maximumRationalDigits = 1'000'000;
    // The most digits that an integer power which is not a power of ten may have.
    static constexpr std::uint64_t maximumStoredPowerDigits = 500'000'000;

    Number() = default;
    Number(const Number&) = default;
    Number& operator=(const Number&) = default;
    // A number moved away is zero.
    Number(Number&& other) noexcept
        : representation_(std::move(other.representation_))
    {
        other.becomeRational();
    }
    Number& operator=(Number&& other) noexcept
    {
        if (this != &other) {
            representation_ = std::move(other.representation_);
            other.becomeRational();
        }
        return *this;
    }
    ~Number() = default;

    Number(Rational rational) // NOLINT: implicit on purpose
        : representation_(std::move(rational))
    {
    }
    // What turns into a Rational: 2, 0.5, an Integer, a Decimal.
    template <std::convertible_to<Rational> RationalNumber>
    Number(const RationalNumber& value) // NOLINT: implicit on purpose
        : representation_(Rational(value))
    {
    }
    Number(Giant giant); // NOLINT: implicit on purpose
    Number(Real real); // NOLINT: implicit on purpose
    // The value of an expression of the calculator: "1/3", "10^19", "sqrt(8) / 2", "10^10^30 - 1". Throws
    // Expressions::ExpressionError for a syntax error.
    explicit Number(std::string_view expression);

    // A decimal literal such as "12.5", "1e-3" or "1e999999999999999999999": exact whatever its exponent.
    [[nodiscard]] static Number fromDecimalLiteral(std::string_view text);

    [[nodiscard]] bool isRational() const noexcept { return std::holds_alternative<Rational>(representation_); }
    [[nodiscard]] bool isGiant() const noexcept { return std::holds_alternative<Giant>(representation_); }
    [[nodiscard]] bool isReal() const noexcept { return std::holds_alternative<Real>(representation_); }
    // Each throws std::logic_error when the number has another representation.
    [[nodiscard]] const Rational& rational() const;
    [[nodiscard]] const Giant& giant() const;
    [[nodiscard]] const Real& real() const;
    // Throw std::invalid_argument for an irrational number and for a giant.
    [[nodiscard]] Giant toGiant() const;
    [[nodiscard]] Real toReal() const;

    [[nodiscard]] bool isZero() const;
    [[nodiscard]] int signum() const;
    [[nodiscard]] bool isNegative() const { return signum() < 0; }
    // The exponent e when the value is exactly 10^e (3 for 1000, -2 for 0.01).
    [[nodiscard]] std::optional<Integer> exponentIfPowerOfTen() const;
    // "numerator/denominator" for a fraction, the decimal text for a giant (std::length_error when it is too
    // long), the exact form for an irrational number: "2*sqrt(2)".
    [[nodiscard]] std::string toString() const;
    // A text that the calculator reads back into the same number: "3/14", "2*sqrt(2)", "10^1000000000000 - 1/7". Throws
    // std::length_error for a text longer than maximumLength.
    [[nodiscard]] std::string toExactString(std::size_t maximumLength = defaultMaximumStringLength) const;
    // The text to show: "0.125" for a finite decimal, "1/3", "2*sqrt(2)" and "10^1000000000000 - 1" for the numbers that
    // need their exact form, or the first digits when that form is too long to be read.
    [[nodiscard]] std::string toReadableString() const;
    // The first and the last digits of a long number: "10715086071862673209...24386837205668069376 (302 digits)".
    [[nodiscard]] std::string preview(std::size_t edgeDigits = 20) const;
    // The decimal text from its first digit on, for as long as it is read.
    [[nodiscard]] std::unique_ptr<TextStream> openDigitStream() const;

    // The exact value rounded once to a finite decimal: a fraction, or a giant with the exponent that it takes.
    [[nodiscard]] Number rounded(const Precision& precision) const;
    // The same as a stored decimal. Throws std::length_error for a giant.
    [[nodiscard]] Decimal toDecimal(const Precision& precision = Precision::significantDigits(50)) const;
    // The nearest double: infinite for a number that is too large, zero for one that is too small.
    [[nodiscard]] double toDouble() const;

    // Throws Undecidable for irrational numbers that agree to Real::decisionDigits() digits.
    [[nodiscard]] static int compare(const Number& left, const Number& right);
    [[nodiscard]] static Number add(const Number& left, const Number& right);
    [[nodiscard]] static Number subtract(const Number& left, const Number& right);
    [[nodiscard]] static Number multiply(const Number& left, const Number& right);
    [[nodiscard]] static Number divide(const Number& dividend, const Number& divisor);
    // trunc(dividend / divisor): known even when the quotient of two giants cannot be written.
    [[nodiscard]] static Number integerQuotient(const Number& dividend, const Number& divisor);
    // dividend - divisor * trunc(dividend / divisor), with the sign of the dividend.
    [[nodiscard]] static Number remainder(const Number& dividend, const Number& divisor);

    // To an integer.
    [[nodiscard]] Number rounded(RoundingMode mode) const;
    // Integer(x), truncated toward zero as Integer(2.5) is. Throws std::length_error for more digits than an Integer has.
    explicit operator Integer() const
    {
        return std::visit([](const auto& value) { return Integer(value); }, representation_);
    }

    [[nodiscard]] Number operator-() const;
    [[nodiscard]] Number operator+() const { return *this; }
    friend Number operator+(const Number& left, const Number& right) { return add(left, right); }
    friend Number operator-(const Number& left, const Number& right) { return subtract(left, right); }
    friend Number operator*(const Number& left, const Number& right) { return multiply(left, right); }
    friend Number operator/(const Number& left, const Number& right) { return divide(left, right); }
    friend Number operator%(const Number& left, const Number& right) { return remainder(left, right); }
    // Two fractions, integers above all, are combined in place: for (Number index = 0; index < limit; ++index).
    Number& operator+=(const Number& other)
    {
        if (isRational() && other.isRational()) {
            storedFraction() += other.storedFraction();
            return *this;
        }
        return addAnyNumber(other);
    }
    Number& operator-=(const Number& other)
    {
        if (isRational() && other.isRational()) {
            storedFraction() -= other.storedFraction();
            return *this;
        }
        return subtractAnyNumber(other);
    }
    Number& operator*=(const Number& other)
    {
        if (isRational() && other.isRational()) {
            storedFraction() *= other.storedFraction();
            return *this;
        }
        return multiplyByAnyNumber(other);
    }
    Number& operator/=(const Number& other) { return *this = divide(*this, other); }
    Number& operator%=(const Number& other) { return *this = remainder(*this, other); }
    // x += 2, x < 10: a builtin integer is combined with a fraction directly, without a number built for it.
    template <MachineInteger BuiltinInteger>
    Number& operator+=(BuiltinInteger value)
    {
        if (isRational()) {
            storedFraction() += value;
            return *this;
        }
        return addAnyNumber(value);
    }
    template <MachineInteger BuiltinInteger>
    Number& operator-=(BuiltinInteger value)
    {
        if (isRational()) {
            storedFraction() -= value;
            return *this;
        }
        return subtractAnyNumber(value);
    }
    template <MachineInteger BuiltinInteger>
    Number& operator*=(BuiltinInteger value)
    {
        if (isRational()) {
            storedFraction() *= value;
            return *this;
        }
        return multiplyByAnyNumber(value);
    }
    template <MachineInteger BuiltinInteger>
    [[nodiscard]] friend bool operator==(const Number& left, BuiltinInteger right)
    {
        return left.isRational() ? left.storedFraction() == right : compare(left, right) == 0;
    }
    template <MachineInteger BuiltinInteger>
    [[nodiscard]] friend std::strong_ordering operator<=>(const Number& left, BuiltinInteger right)
    {
        return left.isRational() ? left.storedFraction() <=> right : compare(left, right) <=> 0;
    }
    Number& operator++() { return *this += 1; }
    Number& operator--() { return *this -= 1; }
    Number operator++(int)
    {
        Number previous = *this;
        ++*this;
        return previous;
    }
    Number operator--(int)
    {
        Number previous = *this;
        --*this;
        return previous;
    }

    friend bool operator==(const Number& left, const Number& right)
    {
        return left.isRational() && right.isRational() ? left.storedFraction() == right.storedFraction() : compare(left, right) == 0;
    }
    friend std::strong_ordering operator<=>(const Number& left, const Number& right) { return compare(left, right) <=> 0; }

    friend std::ostream& operator<<(std::ostream& output, const Number& value) { return output << value.toExactString(); }

private:
    std::variant<Rational, Giant, Real> representation_;

    // In place, whatever the representations.
    Number& addAnyNumber(const Number& other);
    Number& subtractAnyNumber(const Number& other);
    Number& multiplyByAnyNumber(const Number& other);
    // Precondition: isRational().
    [[nodiscard]] Rational& storedFraction() noexcept { return *std::get_if<Rational>(&representation_); }
    [[nodiscard]] const Rational& storedFraction() const noexcept { return *std::get_if<Rational>(&representation_); }
    // The fraction zero in place of a representation whose content has moved away: a fraction is zero already.
    void becomeRational() noexcept
    {
        if (!isRational()) {
            representation_.emplace<Rational>();
        }
    }
};

}

// Throws NewType::Undecidable for an irrational number whose first digits cannot be told.
template <>
struct std::hash<NewType::Number> {
    [[nodiscard]] std::size_t operator()(const NewType::Number& number) const { return NewType::Internal::hashOf(number); }
};
