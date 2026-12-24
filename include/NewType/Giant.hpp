#pragma once

#include "NewType/DecimalNumber.hpp"
#include "NewType/Rational.hpp"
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
#include <vector>

namespace NewType {

// A number written as a sum of terms coefficient * 10^exponent, where the coefficients are fractions and the
// exponents integers of any size: 10^(40^40) - 1, (10^(10^100) - 1) / 7, 3 * 10^(10^30) + 5 * 10^(-10^20).
// Such numbers have far more digits than could ever be stored. Sums, differences, products and powers are exact
// on the terms, and any digit is computed where it is asked for: the first ones, the last ones, the digit of a
// given weight, or the whole text through a stream that is read as far as wanted.
class Giant {
public:
    struct Term {
        // Not zero; its numerator is not a multiple of ten and its denominator has no factor 2 or 5.
        Rational coefficient;
        Integer exponent;
    };

    // The most terms that a product or a power may have.
    static constexpr std::size_t maximumTerms = 4096;

    Giant() = default;
    Giant(const Rational& value); // NOLINT: implicit on purpose
    // What turns into a Rational: 2, 0.5, an Integer, a Decimal.
    template <std::convertible_to<Rational> RationalNumber>
    Giant(const RationalNumber& value) // NOLINT: implicit on purpose
        : Giant(Rational(value))
    {
    }
    // coefficient * 10^exponent.
    Giant(const Rational& coefficient, const Integer& exponent);
    [[nodiscard]] static Giant powerOfTen(const Integer& exponent);
    // "-12.5e+999999999999999999999": the exponent may have any number of digits.
    [[nodiscard]] static Giant fromDecimalLiteral(std::string_view text);

    // In decreasing exponents, far enough apart for each term to stand above the sum of those that follow.
    [[nodiscard]] const std::vector<Term>& terms() const noexcept { return terms_; }
    [[nodiscard]] bool isZero() const noexcept { return terms_.empty(); }
    [[nodiscard]] int signum() const noexcept { return terms_.empty() ? 0 : terms_.front().coefficient.signum(); }
    [[nodiscard]] bool isNegative() const noexcept { return signum() < 0; }
    [[nodiscard]] bool isInteger() const;
    // False for a number such as 10^N / 3, whose digits go on forever.
    [[nodiscard]] bool hasFiniteExpansion() const;
    // The exponent e when the number is exactly 10^e.
    [[nodiscard]] std::optional<Integer> exponentIfPowerOfTen() const;
    // The exact value, when no term reaches beyond maximumDigits digits on either side of the point.
    [[nodiscard]] std::optional<Rational> toRationalIfAtMostDigits(std::uint64_t maximumDigits) const;

    // The weight of the first digit: 3 for 1234.5. Precondition: the number is not zero.
    [[nodiscard]] Integer leadingDigitPower() const;
    // The digits before the point: 1 for a number below 1.
    [[nodiscard]] Integer integerDigitCount() const;
    // The weight of the last digit of a finite expansion.
    [[nodiscard]] std::optional<Integer> lowestDigitPower() const;
    // The digit of weight 10^power, 0 outside the number.
    [[nodiscard]] int digitAtPower(const Integer& power) const;
    // The `count` digits from the weight 10^highestPower down.
    [[nodiscard]] std::string digitsFrom(const Integer& highestPower, std::size_t count) const;

    [[nodiscard]] std::unique_ptr<TextStream> openTextStream() const;
    void writeDecimalText(std::ostream& destination) const;
    // Throws std::length_error, saying how many digits the number has, when the text would exceed maximumLength.
    [[nodiscard]] std::string toString(std::size_t maximumLength = defaultMaximumStringLength) const;
    // "99999999999999999999...99999999999999999999 (1208925819614629174706176 digits)".
    [[nodiscard]] std::string preview(std::size_t edgeDigits = 20) const;
    // The terms, which the calculator reads back into the same number: "10^1000000000000 - 1/7".
    [[nodiscard]] std::string toExactString() const;

    [[nodiscard]] Giant operator-() const;
    friend Giant operator+(const Giant& left, const Giant& right);
    friend Giant operator-(const Giant& left, const Giant& right);
    // Throws std::length_error when the product has more than maximumTerms terms.
    friend Giant operator*(const Giant& left, const Giant& right);
    // Exact: by a fraction times a power of ten, or by a sum when the quotient is a sum too, as in
    // (10^(2 n) - 1) / (10^n - 1) = 10^n + 1. Throws std::invalid_argument when it is not, DivisionByZero for zero.
    [[nodiscard]] Giant dividedBy(const Giant& divisor) const;
    // dividend - divisor * trunc(dividend / divisor), with the sign of the dividend. Throws std::length_error when
    // the integer quotient has more than maximumTerms terms.
    [[nodiscard]] Giant remainder(const Giant& divisor) const;

    [[nodiscard]] static int compare(const Giant& left, const Giant& right);
    friend bool operator==(const Giant& left, const Giant& right) { return compare(left, right) == 0; }
    friend std::strong_ordering operator<=>(const Giant& left, const Giant& right) { return compare(left, right) <=> 0; }

    friend std::ostream& operator<<(std::ostream& output, const Giant& value) { return output << value.toExactString(); }

    // To an integer.
    [[nodiscard]] Giant rounded(RoundingMode mode) const;
    // Integer(x), truncated toward zero as Integer(2.5) is. Throws std::length_error for more digits than an Integer has.
    explicit operator Integer() const;
    // To a multiple of 10^power.
    [[nodiscard]] Giant roundedAt(const Integer& power, RoundingMode mode) const;

private:
    std::vector<Term> terms_;

    // Terms closer than `leastSeparation`, or than their coefficients ask for, become one.
    void normalize(const Integer& leastSeparation = Integer());
};

}

template <>
struct std::hash<NewType::Giant> {
    [[nodiscard]] std::size_t operator()(const NewType::Giant& number) const { return NewType::Internal::hashOf(number); }
};
