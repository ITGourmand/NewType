#pragma once

#include "NewType/Hash.hpp"
#include "NewType/Value.hpp"

#include <charconv>
#include <cmath>
#include <compare>
#include <concepts>
#include <cstdint>
#include <functional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

namespace NewType {

enum class NumberKind {
    Decimal,
    Integer,
    Fractional,
};

template <NumberKind Kind>
class DecimalNumber;

// The integers of the language, up to 64 bits: a longer one, which some compilers offer, would lose its high bits.
template <class Type>
concept MachineInteger = std::integral<Type> && sizeof(Type) <= sizeof(std::uint64_t);

namespace Internal {

[[nodiscard]] std::string previewOf(const Value& value, std::size_t edgeDigits);

template <MachineInteger BuiltinInteger>
[[nodiscard]] constexpr bool isNegativeBuiltin(BuiltinInteger value) noexcept
{
    if constexpr (std::is_signed_v<BuiltinInteger>) {
        return value < 0;
    } else {
        return false;
    }
}
// |value| without overflow for the lowest signed integer.
template <MachineInteger BuiltinInteger>
[[nodiscard]] constexpr std::uint64_t magnitudeOfBuiltin(BuiltinInteger value) noexcept
{
    const auto bits = static_cast<std::uint64_t>(value);
    return isNegativeBuiltin(value) ? std::uint64_t{0} - bits : bits;
}

}

class Rational;

using Decimal = DecimalNumber<NumberKind::Decimal>;
using Integer = DecimalNumber<NumberKind::Integer>;
using Fractional = DecimalNumber<NumberKind::Fractional>;

// A decimal number whose kind sets the rule applied after every operation:
// Decimal keeps every digit, Integer truncates toward zero, Fractional keeps the digits below the point
// (0.7 + 0.6 = 0.3, -123.45 -> -0.45).
//
// A number of any type turns by itself into every type that holds it exactly: an int and an Integer into a Decimal, a
// double and a Decimal into a Rational, a Real or a Number. The other conversions are written out: Integer(2.5) is 2.
template <NumberKind Kind>
class DecimalNumber {
public:
    static constexpr NumberKind kind = Kind;
    static constexpr std::int64_t defaultDivisionPrecision = 50;

    DecimalNumber() = default;

    template <MachineInteger BuiltinInteger>
    explicit(Kind == NumberKind::Fractional) DecimalNumber(BuiltinInteger value)
        : value_(applyKindRule(std::is_signed_v<BuiltinInteger> ? Internal::Value::fromSigned(static_cast<std::int64_t>(value))
                                                                : Internal::Value::fromUnsigned(static_cast<std::uint64_t>(value))))
    {
    }

    // Takes the shortest decimal text of the binary value: 0.1 becomes 0.1, not 0.1000000000000000055...
    template <std::floating_point BuiltinFloatingPoint>
    explicit(Kind != NumberKind::Decimal) DecimalNumber(BuiltinFloatingPoint value)
        : value_(applyKindRule(fromFloatingPoint(value)))
    {
    }

    // "-12.5", "1e-3", and powers with an integer exponent: "10^19", "2**64".
    explicit DecimalNumber(std::string_view text)
        : value_(applyKindRule(Internal::Value::parse(text)))
    {
    }

    template <NumberKind OtherKind>
        requires(OtherKind != Kind)
    explicit(Kind != NumberKind::Decimal) DecimalNumber(const DecimalNumber<OtherKind>& other) // NOLINT: implicit on purpose
        : value_(applyKindRule(other.value_))
    {
    }

    [[nodiscard]] std::string toString(bool scientific = false) const { return value_.toString(scientific); }
    void writeTo(std::ostream& output, bool scientific = false) const { value_.write(output, scientific); }
    friend std::ostream& operator<<(std::ostream& output, const DecimalNumber& number)
    {
        number.value_.insertInto(output);
        return output;
    }

    // The first and the last digits of a long number: "10715086071862673209...24386837205668069376 (302 digits)".
    [[nodiscard]] std::string preview(std::size_t edgeDigits = 20) const { return Internal::previewOf(value_, edgeDigits); }

    [[nodiscard]] bool isZero() const noexcept { return value_.isZero(); }
    [[nodiscard]] bool isNegative() const noexcept { return value_.isNegative(); }
    [[nodiscard]] int signum() const noexcept { return value_.signum(); }
    explicit operator bool() const noexcept { return !value_.isZero(); }
    // 123.4 -> 2. Precondition: the number is not zero.
    [[nodiscard]] std::int64_t leadingDigitExponent() const noexcept { return value_.leadingDigitExponent(); }
    [[nodiscard]] std::uint64_t significantDigitCount() const noexcept { return value_.significantDigitCount(); }
    [[nodiscard]] double toDouble() const { return value_.toDouble(); }
    // Truncated toward zero; std::out_of_range when the integer part does not fit.
    [[nodiscard]] std::int64_t toInt64() const { return value_.toInt64(); }
    [[nodiscard]] std::uint64_t toUint64() const { return value_.toUint64(); }
    // The bridge between the number types of the library.
    [[nodiscard]] const Internal::Value& internalValue() const noexcept { return value_; }
    [[nodiscard]] static DecimalNumber fromInternalValue(Internal::Value value) { return fromValue(std::move(value)); }

    template <NumberKind TargetKind>
    [[nodiscard]] DecimalNumber<TargetKind> as() const
    {
        if constexpr (TargetKind == Kind) {
            return *this;
        } else {
            return DecimalNumber<TargetKind>(*this);
        }
    }

    // True when 1/|x| has a finite decimal expansion, that is when the digits of x, read as an integer,
    // only have the prime factors 2 and 5. True for zero.
    [[nodiscard]] bool reciprocalHasFiniteExpansion() const { return value_.reciprocalHasFiniteExpansion(); }

    [[nodiscard]] int compare(const DecimalNumber& other) const { return Internal::Value::compare(value_, other.value_); }
    friend bool operator==(const DecimalNumber& left, const DecimalNumber& right) { return Internal::Value::equal(left.value_, right.value_); }
    friend std::strong_ordering operator<=>(const DecimalNumber& left, const DecimalNumber& right) { return left.compare(right) <=> 0; }

    [[nodiscard]] DecimalNumber operator-() const
    {
        DecimalNumber result = *this;
        result.value_.negate();
        return result;
    }
    [[nodiscard]] DecimalNumber operator+() const { return *this; }

    // An operation that throws changes nothing.
    DecimalNumber& operator+=(const DecimalNumber& other)
    {
        if constexpr (Kind == NumberKind::Fractional) {
            return assign(Internal::Value::add(value_, other.value_));
        } else {
            value_.addInPlace(other.value_);
            return *this;
        }
    }
    DecimalNumber& operator-=(const DecimalNumber& other)
    {
        if constexpr (Kind == NumberKind::Fractional) {
            return assign(Internal::Value::subtract(value_, other.value_));
        } else {
            value_.subtractInPlace(other.value_);
            return *this;
        }
    }
    DecimalNumber& operator*=(const DecimalNumber& other)
    {
        value_.multiplyInPlace(other.value_);
        return *this;
    }
    // Integer cuts the quotient to an integer; Decimal and Fractional keep its first defaultDivisionPrecision digits, and
    // Math::divide as many as wanted. Throws DivisionByZero for a zero divisor.
    DecimalNumber& operator/=(const DecimalNumber& other)
    {
        if constexpr (Kind == NumberKind::Integer) {
            return assign(Internal::Value::divideInteger(value_, other.value_));
        } else {
            return assign(Internal::Value::divide(value_, other.value_, defaultDivisionPrecision));
        }
    }
    DecimalNumber& operator%=(const DecimalNumber& other) { return assign(Internal::Value::remainder(value_, other.value_)); }

    // for (Integer index = 0; index < limit; ++index): a step costs a few instructions while the number is below 10^18.
    DecimalNumber& operator++()
    {
        if constexpr (Kind == NumberKind::Fractional) {
            return assign(Internal::Value::add(value_, Internal::Value::fromUnsigned(1)));
        } else {
            value_.addBuiltinInteger(1, false);
            return *this;
        }
    }
    DecimalNumber& operator--()
    {
        if constexpr (Kind == NumberKind::Fractional) {
            return assign(Internal::Value::subtract(value_, Internal::Value::fromUnsigned(1)));
        } else {
            value_.addBuiltinInteger(1, true);
            return *this;
        }
    }
    DecimalNumber operator++(int)
    {
        DecimalNumber previous = *this;
        ++*this;
        return previous;
    }
    DecimalNumber operator--(int)
    {
        DecimalNumber previous = *this;
        --*this;
        return previous;
    }

    // a += 2, a * 3, a < 10: a builtin integer is combined directly, without a number built for it.
    template <MachineInteger BuiltinInteger>
        requires(Kind != NumberKind::Fractional)
    DecimalNumber& operator+=(BuiltinInteger value)
    {
        value_.addBuiltinInteger(Internal::magnitudeOfBuiltin(value), Internal::isNegativeBuiltin(value));
        return *this;
    }
    template <MachineInteger BuiltinInteger>
        requires(Kind != NumberKind::Fractional)
    DecimalNumber& operator-=(BuiltinInteger value)
    {
        value_.addBuiltinInteger(Internal::magnitudeOfBuiltin(value), !Internal::isNegativeBuiltin(value));
        return *this;
    }
    template <MachineInteger BuiltinInteger>
        requires(Kind != NumberKind::Fractional)
    DecimalNumber& operator*=(BuiltinInteger value)
    {
        value_.multiplyByBuiltinInteger(Internal::magnitudeOfBuiltin(value), Internal::isNegativeBuiltin(value));
        return *this;
    }
    template <MachineInteger BuiltinInteger>
        requires(Kind == NumberKind::Integer)
    DecimalNumber& operator/=(BuiltinInteger value)
    {
        value_.divideByBuiltinInteger(Internal::magnitudeOfBuiltin(value), Internal::isNegativeBuiltin(value));
        return *this;
    }
    template <MachineInteger BuiltinInteger>
        requires(Kind == NumberKind::Integer)
    DecimalNumber& operator%=(BuiltinInteger value)
    {
        value_.takeRemainderByBuiltinInteger(Internal::magnitudeOfBuiltin(value));
        return *this;
    }
    template <MachineInteger BuiltinInteger>
        requires(Kind != NumberKind::Fractional)
    [[nodiscard]] friend bool operator==(const DecimalNumber& left, BuiltinInteger right)
    {
        return left.value_.compareWithBuiltinInteger(Internal::magnitudeOfBuiltin(right), Internal::isNegativeBuiltin(right)) == 0;
    }
    template <MachineInteger BuiltinInteger>
        requires(Kind != NumberKind::Fractional)
    [[nodiscard]] friend std::strong_ordering operator<=>(const DecimalNumber& left, BuiltinInteger right)
    {
        return left.value_.compareWithBuiltinInteger(Internal::magnitudeOfBuiltin(right), Internal::isNegativeBuiltin(right)) <=> 0;
    }

    // The sums and the products of integers are integers, and the products of fractions are fractions: only the sums of
    // fractions need their rule.
    [[nodiscard]] friend DecimalNumber operator+(const DecimalNumber& left, const DecimalNumber& right) { return sumBy(Internal::Value::add, left, right); }
    [[nodiscard]] friend DecimalNumber operator-(const DecimalNumber& left, const DecimalNumber& right) { return sumBy(Internal::Value::subtract, left, right); }
    [[nodiscard]] friend DecimalNumber operator*(const DecimalNumber& left, const DecimalNumber& right) { return DecimalNumber(Internal::Value::multiply, left, right); }
    [[nodiscard]] friend DecimalNumber operator/(const DecimalNumber& left, const DecimalNumber& right) { return DecimalNumber(left) /= right; }
    [[nodiscard]] friend DecimalNumber operator%(const DecimalNumber& left, const DecimalNumber& right) { return DecimalNumber(left) %= right; }

    // A temporary on the left is reused for the result: a + b - c builds one number.
#define NEWTYPE_OPERATOR_ON_TEMPORARY(OPERATOR, COMPOUND)                                                  \
    [[nodiscard]] friend DecimalNumber operator OPERATOR(DecimalNumber&& left, const DecimalNumber& right) \
    {                                                                                                      \
        left COMPOUND right;                                                                               \
        return std::move(left);                                                                            \
    }
    NEWTYPE_OPERATOR_ON_TEMPORARY(+, +=)
    NEWTYPE_OPERATOR_ON_TEMPORARY(-, -=)
    NEWTYPE_OPERATOR_ON_TEMPORARY(*, *=)
    NEWTYPE_OPERATOR_ON_TEMPORARY(/, /=)
    NEWTYPE_OPERATOR_ON_TEMPORARY(%, %=)
#undef NEWTYPE_OPERATOR_ON_TEMPORARY

#define NEWTYPE_BUILTIN_OPERATOR(OPERATOR, COMPOUND, KINDS)                                               \
    template <MachineInteger BuiltinInteger>                                                              \
        requires(KINDS)                                                                                   \
    [[nodiscard]] friend DecimalNumber operator OPERATOR(const DecimalNumber& left, BuiltinInteger right) \
    {                                                                                                     \
        DecimalNumber result(left);                                                                       \
        result COMPOUND right;                                                                            \
        return result;                                                                                    \
    }                                                                                                     \
    template <MachineInteger BuiltinInteger>                                                              \
        requires(KINDS)                                                                                   \
    [[nodiscard]] friend DecimalNumber operator OPERATOR(DecimalNumber&& left, BuiltinInteger right)      \
    {                                                                                                     \
        left COMPOUND right;                                                                              \
        return std::move(left);                                                                           \
    }
    NEWTYPE_BUILTIN_OPERATOR(+, +=, Kind != NumberKind::Fractional)
    NEWTYPE_BUILTIN_OPERATOR(-, -=, Kind != NumberKind::Fractional)
    NEWTYPE_BUILTIN_OPERATOR(*, *=, Kind != NumberKind::Fractional)
    NEWTYPE_BUILTIN_OPERATOR(/, /=, Kind == NumberKind::Integer)
    NEWTYPE_BUILTIN_OPERATOR(%, %=, Kind == NumberKind::Integer)
#undef NEWTYPE_BUILTIN_OPERATOR

    template <MachineInteger BuiltinInteger>
        requires(Kind != NumberKind::Fractional)
    [[nodiscard]] friend DecimalNumber operator+(BuiltinInteger left, const DecimalNumber& right)
    {
        DecimalNumber result(right);
        result += left;
        return result;
    }
    template <MachineInteger BuiltinInteger>
        requires(Kind != NumberKind::Fractional)
    [[nodiscard]] friend DecimalNumber operator-(BuiltinInteger left, const DecimalNumber& right)
    {
        DecimalNumber result(right);
        result.value_.negate();
        result += left;
        return result;
    }
    template <MachineInteger BuiltinInteger>
        requires(Kind != NumberKind::Fractional)
    [[nodiscard]] friend DecimalNumber operator*(BuiltinInteger left, const DecimalNumber& right)
    {
        DecimalNumber result(right);
        result *= left;
        return result;
    }

    // The exact value rounded once: Decimal("2.675").rounded(Precision::decimalPlaces(2)) is 2.68, and 2.67 with
    // RoundingMode::TowardZero.
    [[nodiscard]] DecimalNumber rounded(const Precision& precision) const { return fromValue(value_.rounded(precision)); }
    DecimalNumber& roundTo(const Precision& precision) { return assign(value_.rounded(precision)); }

    // `power` is the exponent of the weight of a digit: keepDigitsAtOrAbove(0) keeps the integer part,
    // keepDigitsBelow(0) the fractional part, roundAt(-3) rounds to thousandths, half away from zero.
    DecimalNumber& keepDigitsAtOrAbove(std::int64_t power = 0) { return assign(value_.keepDigitsAtOrAbove(power)); }
    DecimalNumber& keepDigitsBelow(std::int64_t power = 0) { return assign(value_.keepDigitsBelow(power)); }
    DecimalNumber& roundAt(std::int64_t power = 0) { return assign(value_.roundedAt(power)); }

private:
    template <NumberKind>
    friend class DecimalNumber;
    friend class Rational;

    Internal::Value value_;

    static DecimalNumber fromValue(Internal::Value exactValue)
    {
        DecimalNumber result;
        result.value_ = applyKindRule(std::move(exactValue));
        return result;
    }

    using Operation = Internal::Value (*)(const Internal::Value& left, const Internal::Value& right);

    // The result is made in its place: a copy would take longer than the sum of two small numbers.
    DecimalNumber(Operation operation, const DecimalNumber& left, const DecimalNumber& right)
        : value_(operation(left.value_, right.value_))
    {
    }
    static DecimalNumber sumBy(Operation operation, const DecimalNumber& left, const DecimalNumber& right)
    {
        if constexpr (Kind == NumberKind::Fractional) {
            return fromValue(operation(left.value_, right.value_));
        } else {
            return DecimalNumber(operation, left, right);
        }
    }

    DecimalNumber& assign(Internal::Value exactValue)
    {
        value_ = applyKindRule(std::move(exactValue));
        return *this;
    }

    static Internal::Value applyKindRule(Internal::Value exactValue)
    {
        if constexpr (Kind == NumberKind::Integer) {
            if (exactValue.isInteger()) {
                return exactValue;
            }
            return exactValue.keepDigitsAtOrAbove(0);
        } else if constexpr (Kind == NumberKind::Fractional) {
            if (exactValue.isZero() || exactValue.magnitude().highestPosition() < 0) {
                return exactValue;
            }
            return exactValue.keepDigitsBelow(0);
        } else {
            return exactValue;
        }
    }

    template <std::floating_point BuiltinFloatingPoint>
    static Internal::Value fromFloatingPoint(BuiltinFloatingPoint value)
    {
        if (!std::isfinite(value)) {
            throw std::domain_error("NewType: the floating-point value is not finite");
        }
        char buffer[64];
        const auto converted = std::to_chars(buffer, buffer + sizeof buffer, value);
        return Internal::Value::parse(std::string_view(buffer, static_cast<std::size_t>(converted.ptr - buffer)));
    }
};

// Integer(3) + 0.5 is the Decimal 3.5, the type that holds both numbers. An Integer and a Fractional, which has nothing above
// the point, meet in a Decimal too.
namespace Internal {

template <class Left, class Right>
concept MeetInDecimalInThisOrder = (std::same_as<Left, Integer> && (std::same_as<Right, Fractional> || std::floating_point<Right>))
    || (std::same_as<Left, Fractional> && (MachineInteger<Right> || std::floating_point<Right>));

template <class Left, class Right>
concept MeetInDecimal = MeetInDecimalInThisOrder<Left, Right> || MeetInDecimalInThisOrder<Right, Left>;

}

#define NEWTYPE_OPERATOR_IN_DECIMAL(OPERATOR)                                     \
    template <class Left, class Right>                                            \
        requires Internal::MeetInDecimal<Left, Right>                             \
    [[nodiscard]] Decimal operator OPERATOR(const Left& left, const Right& right) \
    {                                                                             \
        return Decimal(left) OPERATOR Decimal(right);                             \
    }

NEWTYPE_OPERATOR_IN_DECIMAL(+)
NEWTYPE_OPERATOR_IN_DECIMAL(-)
NEWTYPE_OPERATOR_IN_DECIMAL(*)
NEWTYPE_OPERATOR_IN_DECIMAL(/)
NEWTYPE_OPERATOR_IN_DECIMAL(%)
#undef NEWTYPE_OPERATOR_IN_DECIMAL

template <class Left, class Right>
    requires Internal::MeetInDecimal<Left, Right>
[[nodiscard]] bool operator==(const Left& left, const Right& right)
{
    return Decimal(left) == Decimal(right);
}

template <class Left, class Right>
    requires Internal::MeetInDecimal<Left, Right>
[[nodiscard]] std::strong_ordering operator<=>(const Left& left, const Right& right)
{
    return Decimal(left) <=> Decimal(right);
}

}

// Equal numbers have the same hash, whatever their types: Integer(2), Decimal("2.0") and Rational("4/2").
template <NewType::NumberKind Kind>
struct std::hash<NewType::DecimalNumber<Kind>> {
    [[nodiscard]] std::size_t operator()(const NewType::DecimalNumber<Kind>& number) const { return NewType::Internal::hashOf(number.internalValue()); }
};
