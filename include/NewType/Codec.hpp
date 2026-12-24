#pragma once

#include "NewType/MagnitudeStorage.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace NewType::Internal {

// A text as the message of an error shows it: its bytes that are not readable characters are written \x00.
[[nodiscard]] std::string readable(std::string_view text);
// The same between quotes, cut when it is long.
[[nodiscard]] std::string quoted(std::string_view text);

struct ParsedNumber {
    bool negative = false; // never true for zero
    Magnitude magnitude;
};

// [+|-] (digits [. [digits]] | . digits) [(e|E) [+|-] digits], with blanks around. Throws std::invalid_argument
// for any other text and std::out_of_range for an exponent out of range. Leading and trailing zeros take no
// memory: "1e1000000000" is instant.
[[nodiscard]] ParsedNumber parseDecimal(std::string_view text);

// "10^19", "2 ** 64", "1.5^-3": a base raised to an integer exponent. As in mathematics the sign is the sign of
// the power: "-3^2" is -9.
struct PowerNotation {
    bool negative = false;
    // Without its sign.
    std::string_view base;
    // Clamped to +-maximumDecimalExponent * 4 when the text holds a larger exponent.
    std::int64_t exponent = 0;
    bool exponentIsClamped = false;
};
// Nothing when the text has no ^ or **; throws std::invalid_argument when the exponent is not an integer.
[[nodiscard]] std::optional<PowerNotation> splitPowerNotation(std::string_view text);

// The texts that most numbers have: up to 18 digits, a sign and a point or none. digits / 10^fractionDigits.
struct ShortDecimal {
    bool negative;
    std::uint64_t digits;
    unsigned fractionDigits;
};
[[nodiscard]] std::optional<ShortDecimal> shortDecimalOf(std::string_view text) noexcept;

using Sink = std::function<void(std::string_view)>;

// Writes the text piece by piece, in bounded memory: -123.456, 0.00042, 100000, or in scientific notation
// -1.23456e2, 4.2e-4, 1e5 and 0e0. Exact and minimal: no trailing zeros after the point, no "+" exponent. A long text
// may be interrupted between two pieces.
void formatDecimal(const Magnitude& magnitude, bool negative, bool scientific, const Sink& sink);

[[nodiscard]] std::string formatDecimalString(const Magnitude& magnitude, bool negative, bool scientific);

// The number of characters of that text, or a few more.
[[nodiscard]] std::uint64_t textLengthOf(const Magnitude& magnitude, bool scientific) noexcept;

// The double nearest to a text such as "-1.25e-3", whatever the locale; nothing for another text or a value out of
// the range of double.
[[nodiscard]] std::optional<double> parseDouble(std::string_view text);

}
