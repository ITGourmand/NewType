#pragma once

#include "NewType/DecimalNumber.hpp"
#include "NewType/Hexadecimal.hpp"
#include "NewType/Immortal.hpp"
#include "NewType/Number.hpp"
#include "NewType/Rational.hpp"

#include <array>
#include <cstddef>
#include <string_view>

namespace NewType::Internal {

// The characters of a literal without its separators: 1'000 is "1000".
template <char... characters>
struct LiteralText {
    static constexpr std::size_t length = (std::size_t{0} + ... + (characters != '\'' ? 1 : 0));
    static constexpr std::array<char, length> kept = [] {
        std::array<char, length> text{};
        std::size_t position = 0;
        ((characters != '\'' ? static_cast<void>(text[position++] = characters) : static_cast<void>(0)), ...);
        return text;
    }();
    static constexpr std::string_view text{kept.data(), length};

    static constexpr bool isHexadecimal = text.starts_with("0x") || text.starts_with("0X");
    static_assert(isHexadecimal || length == 1 || text.front() != '0' || text[1] == '.', "a number is written in base 10, or in base 16 with 0x");
};

// Read once, when the literal is met for the first time.
template <class NumberType, class Literal>
[[nodiscard]] const NumberType& valueOfLiteral()
{
    static const Immortal value([] {
        if constexpr (Literal::isHexadecimal) {
            return NumberType(integerFromHexadecimal(Literal::text));
        } else {
            return NumberType(Literal::text);
        }
    }());
    return *value;
}

}

// Exact constants, whatever their length: 10'000'000'000'000'000'000_integer, 0xFFFF'FFFF'FFFF'FFFF'FFFF_integer,
// 0.1_decimal, 1_rational / 3, 1e999999999999_number. In a loop, a literal costs what a constant costs.
namespace NewType::inline Literals {

template <char... characters>
[[nodiscard]] const Integer& operator""_integer()
{
    using Literal = Internal::LiteralText<characters...>;
    static_assert(Literal::isHexadecimal || Literal::text.find('.') == std::string_view::npos, "an integer has no decimal point");
    return Internal::valueOfLiteral<Integer, Literal>();
}

template <char... characters>
[[nodiscard]] const Decimal& operator""_decimal()
{
    return Internal::valueOfLiteral<Decimal, Internal::LiteralText<characters...>>();
}

template <char... characters>
[[nodiscard]] const Rational& operator""_rational()
{
    return Internal::valueOfLiteral<Rational, Internal::LiteralText<characters...>>();
}

template <char... characters>
[[nodiscard]] const Number& operator""_number()
{
    return Internal::valueOfLiteral<Number, Internal::LiteralText<characters...>>();
}

}
