#pragma once

#include "NewType/DecimalNumber.hpp"
#include "NewType/Giant.hpp"
#include "NewType/Number.hpp"
#include "NewType/Rational.hpp"
#include "NewType/Real.hpp"

#include <limits>

namespace NewType::Internal {

// What generic code asks std::numeric_limits: exact signed numbers without bounds, without infinity and NaN.
struct ExactNumberLimits {
    static constexpr bool is_specialized = true;
    static constexpr bool is_signed = true;
    static constexpr bool is_integer = false;
    static constexpr bool is_exact = true;
    static constexpr bool is_bounded = false;
    static constexpr bool is_modulo = false;
    static constexpr bool is_iec559 = false;
    static constexpr bool has_infinity = false;
    static constexpr bool has_quiet_NaN = false;
    static constexpr bool has_signaling_NaN = false;
    static constexpr bool traps = false;
    static constexpr bool tinyness_before = false;
    static constexpr std::float_round_style round_style = std::round_toward_zero;
    static constexpr int radix = 10;
    static constexpr int digits = 0;
    static constexpr int digits10 = 0;
    static constexpr int max_digits10 = 0;
    static constexpr int min_exponent = 0;
    static constexpr int min_exponent10 = 0;
    static constexpr int max_exponent = 0;
    static constexpr int max_exponent10 = 0;
};

// The functions of the standard mean nothing for numbers without bounds: they return zero.
template <class NumberType>
struct NumericLimits : ExactNumberLimits {
    [[nodiscard]] static NumberType min() noexcept { return {}; }
    [[nodiscard]] static NumberType max() noexcept { return {}; }
    [[nodiscard]] static NumberType lowest() noexcept { return {}; }
    [[nodiscard]] static NumberType epsilon() noexcept { return {}; }
    [[nodiscard]] static NumberType round_error() noexcept { return {}; }
    [[nodiscard]] static NumberType infinity() noexcept { return {}; }
    [[nodiscard]] static NumberType quiet_NaN() noexcept { return {}; }
    [[nodiscard]] static NumberType signaling_NaN() noexcept { return {}; }
    [[nodiscard]] static NumberType denorm_min() noexcept { return {}; }
};

}

template <NewType::NumberKind Kind>
struct std::numeric_limits<NewType::DecimalNumber<Kind>> : NewType::Internal::NumericLimits<NewType::DecimalNumber<Kind>> {
    static constexpr bool is_integer = Kind == NewType::NumberKind::Integer;
};
template <>
struct std::numeric_limits<NewType::Rational> : NewType::Internal::NumericLimits<NewType::Rational> { };
template <>
struct std::numeric_limits<NewType::Real> : NewType::Internal::NumericLimits<NewType::Real> { };
template <>
struct std::numeric_limits<NewType::Giant> : NewType::Internal::NumericLimits<NewType::Giant> { };
template <>
struct std::numeric_limits<NewType::Number> : NewType::Internal::NumericLimits<NewType::Number> { };
