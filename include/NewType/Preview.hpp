#pragma once

#include "NewType/DecimalNumber.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace NewType::Internal {

// What the preview of a number says about it, and where it reads its digits.
struct PreviewedNumber {
    bool isNegative;
    Integer leadingDigitPower;
    // The weight of the last digit, nothing for an expansion without end.
    std::optional<Integer> lowestDigitPower;
    // The `count` digits of the absolute value from the weight 10^highestPower down.
    std::function<std::string(const Integer& highestPower, std::size_t count)> digitsFrom;
};

// A decimal text with exactly `places` digits after the point, of which it has fewer: "1.5" and 3 give "1.500".
[[nodiscard]] std::string withPlaces(std::string text, std::int64_t places);

// A count for a message, whole when it is short: "302", "about 10^6400000".
[[nodiscard]] std::string countText(const Integer& count);

// "99999999999999999999...99999999999999999999 (1208925819614629174706176 digits)": the ends of the integer part,
// then the first digits after the point; "1.2345678901234567890...e-5000" for a number whose first digits after the
// point would all be zeros. An end has one digit at least.
[[nodiscard]] std::string previewText(const PreviewedNumber& number, std::size_t edgeDigits);

// The digits to compute at each end of a number whose digits never end: std::length_error when they are too many.
[[nodiscard]] std::int64_t shownEdgeDigits(std::size_t edgeDigits);

// The `count` digits of |value| from the weight 10^highestPower down.
[[nodiscard]] std::string digitsOf(const Value& value, std::int64_t highestPower, std::size_t count);

}
