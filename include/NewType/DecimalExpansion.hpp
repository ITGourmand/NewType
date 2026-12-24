#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace NewType {

// A block of digits repeated `repetitionCount` times, or forever when it is nullopt (any infinite rational
// expansion): "0.333" is "3" three times, 1/3 is "3" forever.
struct RepeatingBlock {
    std::string digits;
    std::optional<std::uint64_t> repetitionCount;

    [[nodiscard]] bool repeatsForever() const noexcept { return !repetitionCount.has_value(); }
};

// The exact expansion of a rational: 1/7 = 0.(142857), 1/6 = 0.1(6) with the prefix "1", 5/4 = 1.25 with no block.
struct DecimalExpansion {
    bool isNegative = false;
    std::string integerDigits = "0";
    std::string nonRepeatingFractionDigits;
    std::optional<RepeatingBlock> repeatingBlock;

    [[nodiscard]] bool isInfinite() const noexcept { return repeatingBlock && repeatingBlock->repeatsForever(); }
    [[nodiscard]] bool isFinite() const noexcept { return !isInfinite(); }
    [[nodiscard]] std::size_t periodLength() const noexcept { return repeatingBlock ? repeatingBlock->digits.size() : 0; }

    // "-0.1(6)", "0.(3)", "1.25"; a block repeated a bounded number of times is written out.
    [[nodiscard]] std::string toRepeatingNotation() const;

    // Exactly decimalPlaces digits after the point, truncated toward zero: always the beginning of the same
    // expansion, so asking for more digits never changes the ones already shown.
    [[nodiscard]] std::string toFixedPlaces(std::uint64_t decimalPlaces) const;

    // The infinite block as the fraction block / 99...9: {"142857", "999999"}.
    [[nodiscard]] std::optional<std::pair<std::string, std::string>> repeatingBlockOverNines() const;
};

}
