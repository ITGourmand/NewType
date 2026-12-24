#include "NewType/Preview.hpp"

#include "NewType/TextStream.hpp"
#include "NewType/ValueArithmetic.hpp"

#include <algorithm>
#include <limits>

namespace NewType::Internal {

namespace {

// At most as many digits as a string agrees to hold.
std::string readDigits(const PreviewedNumber& number, const Integer& highestPower, const Integer& count)
{
    constexpr std::uint64_t mostDigits = std::numeric_limits<std::uint64_t>::max();
    const std::uint64_t length = count < mostDigits ? count.toUint64() : mostDigits;
    requireStringLength(length);
    return number.digitsFrom(highestPower, static_cast<std::size_t>(length));
}

// The first digits as "d.ddd...e-N", all of them when they are few.
std::string scientificPreviewText(const PreviewedNumber& number, const Integer& edge)
{
    const std::optional<Integer> digitCount = number.lowestDigitPower ? std::optional(number.leadingDigitPower - *number.lowestDigitPower + 1) : std::nullopt;
    const bool isWhole = digitCount && *digitCount <= edge;
    std::string digits = readDigits(number, number.leadingDigitPower, isWhole ? *digitCount : edge);
    if (digits.size() > 1) {
        digits.insert(1, ".");
    }
    return digits + (isWhole ? "e" : "...e") + number.leadingDigitPower.toString();
}

}

std::string withPlaces(std::string text, std::int64_t places)
{
    if (places <= 0) {
        return text;
    }
    requireStringLength(static_cast<std::uint64_t>(places));
    const std::size_t point = text.find('.');
    const std::size_t written = point == std::string::npos ? 0 : text.size() - point - 1;
    if (point == std::string::npos) {
        text += '.';
    }
    text.append(static_cast<std::size_t>(places) - written, '0');
    return text;
}

std::int64_t shownEdgeDigits(std::size_t edgeDigits)
{
    requireStringLength(edgeDigits);
    return static_cast<std::int64_t>(std::max<std::size_t>(edgeDigits, 1));
}

std::string countText(const Integer& count)
{
    constexpr std::int64_t mostDigitsShown = 100;
    return count.isZero() || count.leadingDigitExponent() < mostDigitsShown ? count.toString() : "about 10^" + std::to_string(count.leadingDigitExponent());
}

std::string previewText(const PreviewedNumber& number, std::size_t edgeDigits)
{
    const Integer edge(std::max<std::uint64_t>(edgeDigits, 1));
    std::string text = number.isNegative ? "-" : "";
    if (number.leadingDigitPower < -edge) {
        return text + scientificPreviewText(number, edge);
    }
    const Integer highestPower = number.leadingDigitPower.isNegative() ? Integer(0) : number.leadingDigitPower;
    const Integer integerDigitCount = highestPower + 1;
    const bool isShortened = integerDigitCount > 2 * edge + 3;
    if (isShortened) {
        text += readDigits(number, highestPower, edge) + "..." + readDigits(number, edge - 1, edge);
    } else {
        text += readDigits(number, highestPower, integerDigitCount);
    }
    const bool hasFraction = !number.lowestDigitPower || number.lowestDigitPower->isNegative();
    if (hasFraction) {
        const bool isWhole = number.lowestDigitPower && -*number.lowestDigitPower <= edge;
        text += "." + readDigits(number, Integer(-1), isWhole ? -*number.lowestDigitPower : edge) + (isWhole ? "" : "...");
    }
    if (isShortened) {
        text += " (" + countText(integerDigitCount) + (hasFraction ? " digits before the point)" : " digits)");
    }
    return text;
}

std::string digitsOf(const Value& value, std::int64_t highestPower, std::size_t count)
{
    const std::int64_t end = highestPower + 1;
    const std::int64_t lowest = end - static_cast<std::int64_t>(count);
    const std::string digits = shifted(value.absolute().keepDigitsBelow(end).keepDigitsAtOrAbove(lowest), -lowest).toString();
    return std::string(count - digits.size(), '0') + digits;
}

std::string previewOf(const Value& value, std::size_t edgeDigits)
{
    if (value.isZero()) {
        return "0";
    }
    const std::int64_t leading = value.leadingDigitExponent();
    const auto digitsFrom = [&](const Integer& highestPower, std::size_t count) { return digitsOf(value, highestPower.toInt64(), count); };
    return previewText({value.isNegative(), Integer(leading), Integer(leading - static_cast<std::int64_t>(value.significantDigitCount()) + 1), digitsFrom}, edgeDigits);
}

}
