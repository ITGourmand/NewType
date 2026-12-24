#include "NewType/DecimalExpansion.hpp"

#include "NewType/TextStream.hpp"

#include <algorithm>

namespace NewType {

namespace {

bool containsNonZeroDigit(const std::string& text)
{
    return text.find_first_of("123456789") != std::string::npos;
}

}

std::string DecimalExpansion::toRepeatingNotation() const
{
    std::string notation = isNegative ? "-" : "";
    notation += integerDigits;

    if (isInfinite()) {
        notation += "." + nonRepeatingFractionDigits + "(" + repeatingBlock->digits + ")";
        return notation;
    }

    std::string fraction = nonRepeatingFractionDigits;
    if (repeatingBlock) {
        for (std::uint64_t i = 0; i < *repeatingBlock->repetitionCount; ++i) {
            fraction += repeatingBlock->digits;
        }
    }
    if (!fraction.empty()) {
        notation += "." + fraction;
    }
    return notation;
}

std::string DecimalExpansion::toFixedPlaces(std::uint64_t decimalPlaces) const
{
    Internal::requireStringLength(decimalPlaces);
    std::string fraction;
    fraction.reserve(static_cast<std::size_t>(decimalPlaces));

    fraction.append(nonRepeatingFractionDigits, 0, static_cast<std::size_t>(std::min<std::uint64_t>(decimalPlaces, nonRepeatingFractionDigits.size())));

    if (repeatingBlock) {
        const std::string& block = repeatingBlock->digits;
        std::uint64_t repetitionsLeft = repeatingBlock->repetitionCount.value_or(decimalPlaces);
        while (fraction.size() < decimalPlaces && repetitionsLeft > 0) {
            const std::size_t missing = static_cast<std::size_t>(decimalPlaces - fraction.size());
            fraction.append(block, 0, std::min(missing, block.size()));
            --repetitionsLeft;
        }
    }
    fraction.resize(static_cast<std::size_t>(decimalPlaces), '0');

    // No "-0.000": the sign only shows with a nonzero digit.
    const bool showSign = isNegative && (containsNonZeroDigit(integerDigits) || containsNonZeroDigit(fraction));
    std::string text = showSign ? "-" : "";
    text += integerDigits;
    if (decimalPlaces > 0) {
        text += "." + fraction;
    }
    return text;
}

std::optional<std::pair<std::string, std::string>> DecimalExpansion::repeatingBlockOverNines() const
{
    if (!isInfinite()) {
        return std::nullopt;
    }
    return std::make_pair(repeatingBlock->digits, std::string(repeatingBlock->digits.size(), '9'));
}

}
