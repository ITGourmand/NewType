#pragma once

#include "NewType/Number.hpp"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <version>

// libc++ has the whole of std::format since its version 17, without announcing it until its version 19.
#if defined(__cpp_lib_format) || (defined(_LIBCPP_VERSION) && _LIBCPP_VERSION >= 170000)
#define NEWTYPE_HAS_STD_FORMAT
#include <algorithm>
#include <format>
#include <utility>
#endif

namespace NewType::Internal {

enum class Notation {
    Plain,
    Fixed,
    Scientific,
};

// The value rounded once, half to even: to `count` significant digits (Plain), with exactly `count` digits after the
// point (Fixed), or as d.ddde5 with `count` digits after the point (Scientific).
[[nodiscard]] std::string roundedText(const Decimal& value, Notation notation, std::int64_t count);
[[nodiscard]] std::string roundedText(const Rational& value, Notation notation, std::int64_t count);
[[nodiscard]] std::string roundedText(const Real& value, Notation notation, std::int64_t count);
[[nodiscard]] std::string roundedText(const Number& value, Notation notation, std::int64_t count);

struct TextLayout {
    std::string_view fill = " ";
    char alignment = '\0'; // '<', '^', '>', or none: to the right
    char sign = '-'; // '+' and ' ' also mark the numbers that are not negative
    bool padsWithZeros = false;
    std::size_t width = 0;
};

[[nodiscard]] std::string laidOut(std::string text, const TextLayout& layout);

}

namespace NewType {

// The types that are built from the text of a number.
template <class Type>
concept ReadableNumber = std::same_as<Type, Integer> || std::same_as<Type, Decimal> || std::same_as<Type, Fractional> || std::same_as<Type, Rational> || std::same_as<Type, Number>;

// std::cin >> number reads a word: "-12.5", "1/3", "sqrt(8)" for a Number. A word that is no number sets failbit and
// leaves the number as it was.
template <ReadableNumber NumberType>
std::istream& operator>>(std::istream& input, NumberType& number)
{
    std::string word;
    if (input >> word) {
        try {
            number = NumberType(std::string_view(word));
        } catch (const std::logic_error&) {
            input.setstate(std::ios::failbit);
        } catch (const std::overflow_error&) {
            input.setstate(std::ios::failbit);
        } catch (const Undecidable&) {
            input.setstate(std::ios::failbit);
        }
    }
    return input;
}

}

#if defined(NEWTYPE_HAS_STD_FORMAT)

namespace NewType::Internal {

// std::format("{:>12.3f}", number), std::println("{}", number): the specifications of the floating-point numbers,
// [[fill]align][sign][0][width][.precision][type]. Without a precision and a type, the text that << writes; with a
// precision alone, as many significant digits; f gives digits after the point, e the scientific notation, 6 digits
// when their number is not given.
template <class NumberType>
class NumberFormatter {
public:
    constexpr std::format_parse_context::iterator parse(std::format_parse_context& context)
    {
        auto cursor = context.begin();
        const auto end = context.end();
        const auto isAt = [&](std::string_view characters) { return cursor != end && characters.contains(*cursor); };

        if (cursor != end && *cursor != '}') {
            const std::size_t length = std::min(lengthOfCharacter(*cursor), static_cast<std::size_t>(end - cursor));
            const auto next = cursor + static_cast<std::ptrdiff_t>(length);
            if (next != end && std::string_view("<^>").contains(*next)) {
                std::copy(cursor, next, fill_);
                fillLength_ = length;
                cursor = next;
            }
        }
        if (isAt("<^>")) {
            alignment_ = *cursor++;
        }
        if (isAt("+- ")) {
            sign_ = *cursor++;
        }
        if (isAt("0")) {
            padsWithZeros_ = true;
            ++cursor;
        }
        width_ = parseCount(cursor, context);
        if (isAt(".")) {
            ++cursor;
            precision_ = parseCount(cursor, context);
            if (!precision_.isGiven) {
                throw std::format_error("NewType: a number of digits is expected after '.'");
            }
        }
        if (isAt("fFeEgG") || (kindIsInteger && isAt("d"))) {
            type_ = *cursor++;
        }
        if (cursor != end && *cursor != '}') {
            throw std::format_error("NewType: a number is formatted by [[fill]align][sign][0][width][.precision][type], the type being f, e or g");
        }
        return cursor;
    }

    template <class FormatContext>
    typename FormatContext::iterator format(const NumberType& number, FormatContext& context) const
    {
        const TextLayout layout{std::string_view(fill_, fillLength_), alignment_, sign_, padsWithZeros_, static_cast<std::size_t>(valueOf(width_, context, 0))};
        const std::string text = laidOut(textOf(number, context), layout);
        return std::copy(text.begin(), text.end(), context.out());
    }

private:
    // A number of characters or digits: written in the specification, or an argument, "{:{}}".
    struct Count {
        bool isGiven = false;
        bool isArgument = false;
        std::size_t value = 0;
    };

    static constexpr bool kindIsInteger = std::is_same_v<NumberType, Integer>;

    char fill_[4] = {' '};
    std::size_t fillLength_ = 1;
    char alignment_ = '\0';
    char sign_ = '-';
    char type_ = '\0';
    bool padsWithZeros_ = false;
    Count width_;
    Count precision_;

    // The bytes of the UTF-8 character that starts with `first`.
    static constexpr std::size_t lengthOfCharacter(char first) noexcept
    {
        const auto byte = static_cast<unsigned char>(first);
        return byte < 0x80 ? 1 : byte < 0xE0 ? 2
            : byte < 0xF0                    ? 3
                                             : 4;
    }

    static constexpr bool isDigit(char character) noexcept { return character >= '0' && character <= '9'; }

    static constexpr std::size_t parseInteger(std::format_parse_context::iterator& cursor, std::format_parse_context::iterator end)
    {
        constexpr std::size_t largest = 1'000'000'000;
        std::size_t value = 0;
        for (; cursor != end && isDigit(*cursor); ++cursor) {
            value = value * 10 + static_cast<std::size_t>(*cursor - '0');
            if (value > largest) {
                throw std::format_error("NewType: the width or the precision is too large");
            }
        }
        return value;
    }

    static constexpr Count parseCount(std::format_parse_context::iterator& cursor, std::format_parse_context& context)
    {
        const auto end = context.end();
        if (cursor == end) {
            return {};
        }
        if (isDigit(*cursor)) {
            return {true, false, parseInteger(cursor, end)};
        }
        if (*cursor != '{') {
            return {};
        }
        ++cursor;
        Count count{true, true, 0};
        if (cursor != end && isDigit(*cursor)) {
            count.value = parseInteger(cursor, end);
            context.check_arg_id(count.value);
        } else {
            count.value = context.next_arg_id();
        }
        if (cursor == end || *cursor != '}') {
            throw std::format_error("NewType: '}' is expected after the index of an argument");
        }
        ++cursor;
        return count;
    }

    template <class FormatContext>
    static std::int64_t valueOf(const Count& count, FormatContext& context, std::int64_t otherwise)
    {
        if (!count.isGiven) {
            return otherwise;
        }
        if (!count.isArgument) {
            return static_cast<std::int64_t>(count.value);
        }
        const auto read = [](const auto& argument) -> std::int64_t {
            using Argument = std::remove_cvref_t<decltype(argument)>;
            if constexpr (std::integral<Argument> && !std::same_as<Argument, bool> && !std::same_as<Argument, char>) {
                if (std::in_range<int>(argument) && argument >= 0) {
                    return static_cast<std::int64_t>(argument);
                }
            }
            throw std::format_error("NewType: the width and the precision are positive integers");
        };
        const auto argument = context.arg(count.value);
        // C++26 replaces the function by a member.
        if constexpr (requires { argument.visit(read); }) {
            return argument.visit(read);
        } else {
            return std::visit_format_arg(read, argument);
        }
    }

    template <class FormatContext>
    std::string textOf(const NumberType& number, FormatContext& context) const
    {
        const bool isGeneral = type_ == '\0' || type_ == 'g' || type_ == 'G';
        if (type_ == 'd' || (isGeneral && !precision_.isGiven)) {
            if constexpr (requires { number.toExactString(); } && !std::is_same_v<NumberType, Real>) {
                return number.toExactString();
            } else {
                return number.toString();
            }
        }
        constexpr std::int64_t defaultCount = 6;
        const std::int64_t count = valueOf(precision_, context, defaultCount);
        const Notation notation = isGeneral ? Notation::Plain : type_ == 'f' || type_ == 'F' ? Notation::Fixed
                                                                                             : Notation::Scientific;
        std::string text;
        if constexpr (std::is_same_v<NumberType, Giant>) {
            text = roundedText(Number(number), notation, count);
        } else if constexpr (std::is_same_v<NumberType, Integer> || std::is_same_v<NumberType, Fractional>) {
            text = roundedText(Decimal(number), notation, count);
        } else {
            text = roundedText(number, notation, count);
        }
        if (type_ == 'E' || type_ == 'G') {
            std::replace(text.begin(), text.end(), 'e', 'E');
        }
        return text;
    }
};

}

template <NewType::NumberKind Kind>
struct std::formatter<NewType::DecimalNumber<Kind>, char> : NewType::Internal::NumberFormatter<NewType::DecimalNumber<Kind>> { };
template <>
struct std::formatter<NewType::Rational, char> : NewType::Internal::NumberFormatter<NewType::Rational> { };
template <>
struct std::formatter<NewType::Real, char> : NewType::Internal::NumberFormatter<NewType::Real> { };
template <>
struct std::formatter<NewType::Giant, char> : NewType::Internal::NumberFormatter<NewType::Giant> { };
template <>
struct std::formatter<NewType::Number, char> : NewType::Internal::NumberFormatter<NewType::Number> { };

#endif
