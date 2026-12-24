#include "NewType/Format.hpp"

#include "NewType/Preview.hpp"

#include <algorithm>

namespace NewType::Internal {

namespace {

Precision precisionOf(Notation notation, std::int64_t count)
{
    switch (notation) {
    case Notation::Fixed:
        return Precision::decimalPlaces(count);
    case Notation::Scientific:
        return Precision::significantDigits(count + 1);
    case Notation::Plain:
        break;
    }
    return Precision::significantDigits(std::max<std::int64_t>(count, 1));
}

std::string textOfRounded(const Decimal& rounded, Notation notation, std::int64_t count)
{
    if (notation == Notation::Plain) {
        return rounded.toString();
    }
    if (notation == Notation::Fixed) {
        return withPlaces(rounded.toString(), count);
    }
    if (rounded.isZero()) {
        return withPlaces("0", count) + "e0";
    }
    const std::string text = rounded.toString(true);
    const std::size_t exponent = text.find('e');
    return withPlaces(text.substr(0, exponent), count) + (exponent == std::string::npos ? "e0" : text.substr(exponent));
}

}

std::string roundedText(const Decimal& value, Notation notation, std::int64_t count) { return textOfRounded(value.rounded(precisionOf(notation, count)), notation, count); }

std::string roundedText(const Rational& value, Notation notation, std::int64_t count) { return textOfRounded(value.toDecimal(precisionOf(notation, count)), notation, count); }

std::string roundedText(const Real& value, Notation notation, std::int64_t count) { return textOfRounded(value.toDecimal(precisionOf(notation, count)), notation, count); }

std::string roundedText(const Number& value, Notation notation, std::int64_t count)
{
    const Precision precision = precisionOf(notation, count);
    const Number rounded = value.rounded(precision);
    if (!rounded.isGiant() || notation == Notation::Fixed) {
        return textOfRounded(rounded.toDecimal(precision), notation, count);
    }
    // A giant is always written with its exponent.
    const Giant& giant = rounded.giant();
    const Integer exponent = giant.leadingDigitPower();
    const Integer digitCount = exponent - giant.lowestDigitPower().value_or(exponent) + 1;
    std::string digits = giant.digitsFrom(exponent, static_cast<std::size_t>(digitCount.toUint64()));
    if (digits.size() > 1) {
        digits.insert(1, ".");
    }
    return (giant.isNegative() ? "-" : "") + withPlaces(std::move(digits), notation == Notation::Scientific ? count : 0) + "e" + exponent.toString();
}

std::string laidOut(std::string text, const TextLayout& layout)
{
    const bool isNegative = text.starts_with('-');
    if (!isNegative && layout.sign != '-') {
        text.insert(text.begin(), layout.sign);
    }
    if (text.size() >= layout.width) {
        return text;
    }
    const std::size_t missing = layout.width - text.size();
    const std::size_t signLength = isNegative || layout.sign != '-' ? 1 : 0;
    const bool startsWithDigit = text.size() > signLength && text[signLength] >= '0' && text[signLength] <= '9';
    if (layout.padsWithZeros && layout.alignment == '\0' && startsWithDigit) {
        return text.insert(signLength, missing, '0');
    }
    const std::size_t before = layout.alignment == '<' ? 0 : layout.alignment == '^' ? missing / 2
                                                                                     : missing;
    std::string padded;
    padded.reserve(layout.width + missing * (layout.fill.size() - 1));
    for (std::size_t index = 0; index < before; ++index) {
        padded += layout.fill;
    }
    padded += text;
    for (std::size_t index = before; index < missing; ++index) {
        padded += layout.fill;
    }
    return padded;
}

}
