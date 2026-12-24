#pragma once

#include "NewType/DecimalNumber.hpp"
#include "NewType/Errors.hpp"
#include "NewType/Rational.hpp"
#include "NewType/Rounding.hpp"
#include "NewType/TextStream.hpp"

#include <compare>
#include <concepts>
#include <cstdint>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>

namespace NewType {

namespace Internal {
class RealForm;
}

// An exact real number: a rational, or a number written with roots, pi, e, logarithms and the values of functions.
// Arithmetic keeps the exact form (sqrt(2) * sqrt(2) is 2, sin(pi / 6) is 1/2, exp(ln(3)) is 3), and the digits
// are computed when they are asked for, as many as wanted, each result rounded once from the exact value.
//
// Two numbers with the same form are equal. Otherwise they are compared through their digits, which always ends
// when they differ. When the first digits agree, an exact computation looks for a proof that the numbers are equal:
// it finds one for algebraic numbers (sqrt(3 + 2 sqrt(2)) == 1 + sqrt(2)), for the identities of trigonometry,
// logarithms and exponentials, and for most combinations of them. Without a proof, the comparison of numbers that
// agree to Real::decisionDigits() digits throws Undecidable instead of guessing.
class Real {
public:
    Real() = default;
    Real(const Rational& value); // NOLINT: implicit on purpose
    // What turns into a Rational: 2, 0.5, an Integer, a Decimal.
    template <std::convertible_to<Rational> RationalNumber>
    Real(const RationalNumber& value) // NOLINT: implicit on purpose
        : Real(Rational(value))
    {
    }
    // The texts of Rational: "3/4", "-1.25", "0.(3)", "10^19".
    explicit Real(std::string_view text);

    // -1, 0 or 1; throws Undecidable when neither the digits nor a proof tell.
    [[nodiscard]] int signum() const;
    [[nodiscard]] bool isZero() const { return signum() == 0; }
    [[nodiscard]] bool isNegative() const { return signum() < 0; }
    // The rational that the number is, when its form or a proof tells: cbrt(2 + sqrt(5)) + cbrt(2 - sqrt(5)) is 1.
    [[nodiscard]] std::optional<Rational> asRational() const;
    [[nodiscard]] bool isRational() const { return asRational().has_value(); }
    // True when the two numbers have the same exact form: an equality that needs no digit.
    [[nodiscard]] bool hasSameFormAs(const Real& other) const;

    [[nodiscard]] Real operator-() const;
    [[nodiscard]] Real operator+() const { return *this; }
    Real& operator+=(const Real& other);
    Real& operator-=(const Real& other);
    Real& operator*=(const Real& other);
    // Throws DivisionByZero for a zero divisor.
    Real& operator/=(const Real& other);

    Real& operator++() { return *this += 1; }
    Real& operator--() { return *this -= 1; }
    Real operator++(int) { return std::exchange(*this, *this + 1); }
    Real operator--(int) { return std::exchange(*this, *this - 1); }

    friend Real operator+(Real left, const Real& right) { return std::move(left += right); }
    friend Real operator-(Real left, const Real& right) { return std::move(left -= right); }
    friend Real operator*(Real left, const Real& right) { return std::move(left *= right); }
    friend Real operator/(Real left, const Real& right) { return std::move(left /= right); }

    // Throws Undecidable when the numbers differ in form and agree to decisionDigits() digits.
    [[nodiscard]] int compare(const Real& other) const;
    friend bool operator==(const Real& left, const Real& right) { return left.compare(right) == 0; }
    friend std::strong_ordering operator<=>(const Real& left, const Real& right) { return left.compare(right) <=> 0; }

    // The exact value rounded once.
    [[nodiscard]] Decimal toDecimal(const Precision& precision = Precision::significantDigits(50)) const;
    [[nodiscard]] std::string toString(const Precision& precision) const { return toDecimal(precision).toString(); }
    // An integer in full, any other number to 50 significant digits: "1.4142135623730950488016887242096980785696718753769",
    // and "1.4142135623730950488016887242096980785696718753769e60" where zeros would stand for the digits left out.
    [[nodiscard]] std::string toString() const;
    [[nodiscard]] double toDouble() const;
    // To an integer.
    [[nodiscard]] Integer rounded(RoundingMode mode) const;
    // Integer(x), truncated toward zero as Integer(2.5) is.
    explicit operator Integer() const { return rounded(RoundingMode::TowardZero); }

    // An expression of the exact form, which the calculator reads back: "2*sqrt(2)", "pi/6", "1/2 + sqrt(3)/2". Throws
    // std::length_error for a text longer than maximumLength.
    [[nodiscard]] std::string toExactString(std::size_t maximumLength = defaultMaximumStringLength) const;

    // The decimal text, digit after digit for as long as it is read: "3.14159..." never ends, "0.25" does.
    [[nodiscard]] std::unique_ptr<TextStream> openDigitStream() const;

    // The working digits beyond which comparisons and roundings give up (3 000 at the start).
    [[nodiscard]] static std::int64_t decisionDigits() noexcept;
    static void setDecisionDigits(std::int64_t digits);

    friend std::ostream& operator<<(std::ostream& output, const Real& value) { return output << value.toString(); }

    // For the library itself.
    [[nodiscard]] const Internal::RealForm& form() const;
    [[nodiscard]] static Real fromForm(Internal::RealForm form);

private:
    // Nothing for zero, which is also what a number moved away becomes.
    std::shared_ptr<const Internal::RealForm> form_;
};

}

// Throws NewType::Undecidable for a number whose first digits cannot be told.
template <>
struct std::hash<NewType::Real> {
    [[nodiscard]] std::size_t operator()(const NewType::Real& number) const { return NewType::Internal::hashOf(number); }
};
