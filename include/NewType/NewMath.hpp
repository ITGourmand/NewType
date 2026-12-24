#pragma once

#include "NewType/DecimalNumber.hpp"
#include "NewType/Giant.hpp"
#include "NewType/Number.hpp"
#include "NewType/Rational.hpp"
#include "NewType/Real.hpp"
#include "NewType/Rounding.hpp"

#include <concepts>
#include <cstdint>
#include <type_traits>

namespace NewType::Internal {

template <class Type>
concept WholeNumber = MachineInteger<Type> || std::same_as<Type, Integer>;
template <class Type>
concept DecimalFraction = std::floating_point<Type> || std::same_as<Type, Decimal> || std::same_as<Type, Fractional>;
template <class Type>
concept NumberOrGiant = std::same_as<Type, Number> || std::same_as<Type, Giant>;
template <class Type>
concept AnyNumber = WholeNumber<Type> || DecimalFraction<Type> || std::same_as<Type, Rational> || std::same_as<Type, Real> || NumberOrGiant<Type>;

// The type in which a function of these numbers is computed.
template <class... Types>
[[nodiscard]] consteval auto typeOfFunction()
{
    if constexpr ((NumberOrGiant<Types> || ...)) {
        return std::type_identity<Number>();
    } else if constexpr (((std::same_as<Types, Rational> || std::same_as<Types, Real>) || ...)) {
        return std::type_identity<Real>();
    } else if constexpr ((DecimalFraction<Types> || ...)) {
        return std::type_identity<Decimal>();
    } else {
        return std::type_identity<Real>();
    }
}
template <class... Types>
using TypeOfFunction = typename decltype(typeOfFunction<Types...>())::type;

// An int is an Integer, a double is the Decimal that it prints.
template <class Type>
using TypeOfNumber = std::conditional_t<WholeNumber<Type>, Integer, std::conditional_t<DecimalFraction<Type>, Decimal, Type>>;

template <class Base, class Exponent>
using TypeOfPower = std::conditional_t<WholeNumber<Exponent>, TypeOfNumber<Base>, TypeOfFunction<Base, Exponent>>;
template <class Power>
using TypeOfExponent = std::conditional_t<std::same_as<Power, Decimal> || std::same_as<Power, Real> || std::same_as<Power, Number>, Power, Integer>;

}

// The functions on the types that compute them, which NewMath.cpp defines.
namespace NewType::Internal::Functions {

inline constexpr Precision fiftyDigits = Precision::significantDigits(Decimal::defaultDivisionPrecision);

[[nodiscard]] Integer power(const Integer& base, const Integer& exponent);
[[nodiscard]] Decimal power(const Decimal& base, const Decimal& exponent);
[[nodiscard]] Decimal power(const Decimal& base, const Decimal& exponent, const Precision& precision);
[[nodiscard]] Rational power(const Rational& base, const Integer& exponent);
[[nodiscard]] Real power(const Real& base, const Real& exponent);
[[nodiscard]] Giant power(const Giant& base, const Integer& exponent);
[[nodiscard]] Number power(const Number& base, const Number& exponent);

[[nodiscard]] Real root(const Real& value, std::uint64_t degree);
[[nodiscard]] Number root(const Number& value, std::uint64_t degree);
[[nodiscard]] Decimal root(const Decimal& value, std::uint64_t degree, const Precision& precision = fiftyDigits);

[[nodiscard]] Real log(const Real& value, const Real& base);
[[nodiscard]] Number log(const Number& value, const Number& base);
[[nodiscard]] Decimal log(const Decimal& value, const Decimal& base, const Precision& precision = fiftyDigits);

}

// The functions, for a number of any type:
//
//   int, Integer, Rational, Real    Math::sqrt(x) is an exact Real: 2*sqrt(2) for 8
//   Number, Giant                   Math::sqrt(x) is an exact Number
//   double, Decimal, Fractional     Math::sqrt(x) is the nearest Decimal of 50 significant digits
//   all of them                     Math::sqrt(x, 100) is the nearest Decimal of 100 significant digits, and
//                                   Math::sqrt(x, Precision::decimalPlaces(3, RoundingMode::Floor)) the one it describes
//
// They throw std::domain_error outside of their domain, std::invalid_argument for less than one digit, std::overflow_error for
// a result beyond the largest exponent.
namespace NewType::Math {

// ─── Constants ───────────────────────────────────────────────────────────────

#define NEWTYPE_CONSTANT(NAME)                                                                            \
    [[nodiscard]] Real NAME();                                                                            \
    [[nodiscard]] inline Decimal NAME(const Precision& precision) { return NAME().toDecimal(precision); } \
    [[nodiscard]] inline Decimal NAME(std::int64_t digits) { return NAME(Precision::significantDigits(digits)); }

NEWTYPE_CONSTANT(pi)
NEWTYPE_CONSTANT(e)
NEWTYPE_CONSTANT(ln2)
NEWTYPE_CONSTANT(ln10)
#undef NEWTYPE_CONSTANT

// ─── Powers, roots and logarithms ────────────────────────────────────────────

// base^exponent, in the type of its base when the exponent is an int or an Integer: power(2, 200) is an Integer,
// power(Rational(2, 3), -2) is 9/4. A Decimal keeps every digit for the exponents 0, 1, 2..., and 50 for the others.
//
// 0^0 is 1. Throws DivisionByZero for zero to a negative power, std::domain_error for an Integer to a negative power, which is
// not an integer, and for a negative number to a power that is not an integer, std::length_error for a power too long to be
// stored, which power(base, exponent, digits) rounds for a Decimal.
template <Internal::AnyNumber Base, Internal::AnyNumber Exponent>
[[nodiscard]] auto power(const Base& base, Exponent exponent)
{
    using Power = Internal::TypeOfPower<Base, Exponent>;
    return Internal::Functions::power(static_cast<const Power&>(base), static_cast<const Internal::TypeOfExponent<Power>&>(exponent));
}
template <Internal::AnyNumber Base, Internal::AnyNumber Exponent>
[[nodiscard]] Decimal power(const Base& base, Exponent exponent, const Precision& precision)
{
    if constexpr (std::convertible_to<Base, Decimal> && std::convertible_to<Exponent, Decimal>) {
        return Internal::Functions::power(base, exponent, precision);
    } else {
        return power(base, exponent).toDecimal(precision);
    }
}
template <Internal::AnyNumber Base, Internal::AnyNumber Exponent>
[[nodiscard]] Decimal power(const Base& base, Exponent exponent, std::int64_t digits)
{
    return power(base, exponent, Precision::significantDigits(digits));
}

// The real root: of a negative number when the degree is odd.
template <Internal::AnyNumber Type>
[[nodiscard]] auto root(const Type& value, std::uint64_t degree)
{
    return Internal::Functions::root(static_cast<const Internal::TypeOfFunction<Type>&>(value), degree);
}
template <Internal::AnyNumber Type>
[[nodiscard]] Decimal root(const Type& value, std::uint64_t degree, const Precision& precision)
{
    if constexpr (std::convertible_to<Type, Decimal>) {
        return Internal::Functions::root(static_cast<const Decimal&>(value), degree, precision);
    } else {
        return root(value, degree).toDecimal(precision);
    }
}
template <Internal::AnyNumber Type>
[[nodiscard]] Decimal root(const Type& value, std::uint64_t degree, std::int64_t digits)
{
    return root(value, degree, Precision::significantDigits(digits));
}

// In any base; ln(), log2() and log10() are below.
template <Internal::AnyNumber Type, Internal::AnyNumber Base>
[[nodiscard]] auto log(const Type& value, const Base& base)
{
    using Logarithm = Internal::TypeOfFunction<Type, Base>;
    return Internal::Functions::log(static_cast<const Logarithm&>(value), static_cast<const Logarithm&>(base));
}
template <Internal::AnyNumber Type, Internal::AnyNumber Base>
[[nodiscard]] Decimal log(const Type& value, const Base& base, const Precision& precision)
{
    if constexpr (std::convertible_to<Type, Decimal> && std::convertible_to<Base, Decimal>) {
        return Internal::Functions::log(static_cast<const Decimal&>(value), static_cast<const Decimal&>(base), precision);
    } else {
        return log(value, base).toDecimal(precision);
    }
}
template <Internal::AnyNumber Type, Internal::AnyNumber Base>
[[nodiscard]] Decimal log(const Type& value, const Base& base, std::int64_t digits)
{
    return log(value, base, Precision::significantDigits(digits));
}

}

// ─── Functions of one number ─────────────────────────────────────────────────

#define NEWTYPE_FUNCTION(NAME)                                                                       \
    namespace NewType::Internal::Functions {                                                         \
    [[nodiscard]] Real NAME(const Real& value);                                                      \
    [[nodiscard]] Number NAME(const Number& value);                                                  \
    [[nodiscard]] Decimal NAME(const Decimal& value, const Precision& precision = fiftyDigits);      \
    }                                                                                                \
    namespace NewType::Math {                                                                        \
    template <Internal::AnyNumber Type>                                                              \
    [[nodiscard]] auto NAME(const Type& value)                                                       \
    {                                                                                                \
        return Internal::Functions::NAME(static_cast<const Internal::TypeOfFunction<Type>&>(value)); \
    }                                                                                                \
    template <Internal::AnyNumber Type>                                                              \
    [[nodiscard]] Decimal NAME(const Type& value, const Precision& precision)                        \
    {                                                                                                \
        if constexpr (std::convertible_to<Type, Decimal>) {                                          \
            return Internal::Functions::NAME(static_cast<const Decimal&>(value), precision);         \
        } else {                                                                                     \
            return NAME(value).toDecimal(precision);                                                 \
        }                                                                                            \
    }                                                                                                \
    template <Internal::AnyNumber Type>                                                              \
    [[nodiscard]] Decimal NAME(const Type& value, std::int64_t digits)                               \
    {                                                                                                \
        return NAME(value, Precision::significantDigits(digits));                                    \
    }                                                                                                \
    }

NEWTYPE_FUNCTION(sqrt)
NEWTYPE_FUNCTION(cbrt)
NEWTYPE_FUNCTION(exp)
NEWTYPE_FUNCTION(ln)
NEWTYPE_FUNCTION(log2)
NEWTYPE_FUNCTION(log10)
NEWTYPE_FUNCTION(sin)
NEWTYPE_FUNCTION(cos)
NEWTYPE_FUNCTION(tan)
NEWTYPE_FUNCTION(asin)
NEWTYPE_FUNCTION(acos)
NEWTYPE_FUNCTION(atan)
NEWTYPE_FUNCTION(sinh)
NEWTYPE_FUNCTION(cosh)
NEWTYPE_FUNCTION(tanh)
#undef NEWTYPE_FUNCTION

// ─── Absolute value, integers and quotients ──────────────────────────────────

namespace NewType::Internal {

template <AnyNumber Type>
[[nodiscard]] TypeOfNumber<Type> integerNextTo(const Type& value, RoundingMode mode)
{
    if constexpr (WholeNumber<Type>) {
        return value;
    } else if constexpr (DecimalFraction<Type>) {
        return Decimal(value).rounded(Precision::decimalPlaces(0, mode));
    } else {
        return value.rounded(mode);
    }
}

}

namespace NewType::Math {

// abs, floor, ceil, trunc and round keep the type of the number: round(x * 100) / 100 has its cents, and Integer(floor(x)) is
// an Integer.
template <Internal::AnyNumber Type>
[[nodiscard]] Internal::TypeOfNumber<Type> abs(const Type& value)
{
    const Internal::TypeOfNumber<Type>& number = value;
    return number.isNegative() ? -number : number;
}

// The integer below, above, toward zero, and the nearest one, a half going away from zero.
[[nodiscard]] auto floor(const Internal::AnyNumber auto& value) { return Internal::integerNextTo(value, RoundingMode::Floor); }
[[nodiscard]] auto ceil(const Internal::AnyNumber auto& value) { return Internal::integerNextTo(value, RoundingMode::Ceiling); }
[[nodiscard]] auto trunc(const Internal::AnyNumber auto& value) { return Internal::integerNextTo(value, RoundingMode::TowardZero); }
[[nodiscard]] auto round(const Internal::AnyNumber auto& value) { return Internal::integerNextTo(value, RoundingMode::HalfAwayFromZero); }

// Never negative; gcd(0, x) is |x| and lcm(0, x) is 0.
[[nodiscard]] Integer gcd(const Integer& first, const Integer& second);
[[nodiscard]] Integer lcm(const Integer& first, const Integer& second);

// The exact quotient rounded once, where operator/ cuts it to 50 digits: divide(2, 3, 5) is 0.66667.
[[nodiscard]] Decimal divide(const Decimal& dividend, const Decimal& divisor, const Precision& precision);
[[nodiscard]] inline Decimal divide(const Decimal& dividend, const Decimal& divisor, std::int64_t digits)
{
    return divide(dividend, divisor, Precision::significantDigits(digits));
}

}
