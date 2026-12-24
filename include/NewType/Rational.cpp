#include "NewType/Rational.hpp"

#include "NewType/Codec.hpp"
#include "NewType/Errors.hpp"
#include "NewType/Magnitude.hpp"
#include "NewType/Preview.hpp"
#include "NewType/RecentTexts.hpp"
#include "NewType/TextStream.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace NewType {

namespace {

using Internal::ExactFraction;
using Internal::Value;

constexpr bool isAsciiDigit(char c) noexcept { return c >= '0' && c <= '9'; }

bool consistsOfDigits(std::string_view text)
{
    return !text.empty() && std::all_of(text.begin(), text.end(), isAsciiDigit);
}

[[noreturn]] void invalidFraction(std::string_view text, const char* reason)
{
    throw std::invalid_argument(std::string("NewType: invalid fraction (") + reason + "): " + Internal::quoted(text));
}

std::string_view trimmed(std::string_view text)
{
    const auto isSpace = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; };
    while (!text.empty() && isSpace(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && isSpace(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

// "1.2(34)" -> 1 + 2/10 + 34 / (99 * 10): the block starts after the prefix.
ExactFraction parseRepeatingNotation(std::string_view text)
{
    const std::size_t openParenthesis = text.find('(');
    if (text.back() != ')' || text.find(')') != text.size() - 1 || text.find('(', openParenthesis + 1) != std::string_view::npos) {
        invalidFraction(text, "misplaced parentheses");
    }

    std::string_view beforeBlock = text.substr(0, openParenthesis);
    const std::string_view block = text.substr(openParenthesis + 1, text.size() - openParenthesis - 2);
    if (!consistsOfDigits(block)) {
        invalidFraction(text, "the repeating block between parentheses must hold digits");
    }

    bool isNegative = false;
    if (!beforeBlock.empty() && (beforeBlock.front() == '+' || beforeBlock.front() == '-')) {
        isNegative = beforeBlock.front() == '-';
        beforeBlock.remove_prefix(1);
    }
    const std::size_t dot = beforeBlock.find('.');
    if (dot == std::string_view::npos) {
        invalidFraction(text, "a decimal point must come before the repeating block");
    }
    const std::string_view integerDigits = beforeBlock.substr(0, dot);
    const std::string_view prefixDigits = beforeBlock.substr(dot + 1);
    if ((!integerDigits.empty() && !consistsOfDigits(integerDigits)) || (!prefixDigits.empty() && !consistsOfDigits(prefixDigits))) {
        invalidFraction(text, "digits expected");
    }

    const std::uint64_t prefixLength = prefixDigits.size();
    const std::uint64_t blockLength = block.size();

    const std::string finitePart = std::string(integerDigits.empty() ? "0" : integerDigits) + "." + std::string(prefixDigits.empty() ? "0" : prefixDigits);
    ExactFraction value = ExactFraction::fromDecimal(Value::parse(finitePart));

    // The repeating part: block / ((10^k - 1) * 10^s).
    const Internal::Magnitude allNines = Internal::subMagnitude(Internal::powerOfTen(static_cast<std::int64_t>(blockLength)), Internal::fromUnsigned(1));
    const Internal::Magnitude denominator = Internal::mulMagnitude(allNines, Internal::powerOfTen(static_cast<std::int64_t>(prefixLength)));
    value = ExactFraction::add(value, ExactFraction::fromIntegers(Value::parse(block), denominator));

    return isNegative ? value.negated() : value;
}

ExactFraction parseSingleNumber(std::string_view text)
{
    text = trimmed(text);
    if (text.empty()) {
        invalidFraction(text, "empty value");
    }
    if (const std::optional<Internal::PowerNotation> power = Internal::splitPowerNotation(text)) {
        const ExactFraction base = parseSingleNumber(power->base);
        // An exponent too large to be read: only 0 and 1 have such a power.
        const bool baseIsOne = base.isInteger() && base.numerator().magnitude() == Internal::Magnitude::fromUnsigned(1);
        if (power->exponentIsClamped && !(base.isZero() && power->exponent > 0) && !baseIsOne) {
            throw std::out_of_range("NewType: exponent out of range");
        }
        const ExactFraction raised = base.raisedTo(power->exponent);
        return power->negative ? raised.negated() : raised;
    }
    if (text.find('(') != std::string_view::npos) {
        return parseRepeatingNotation(text);
    }
    return ExactFraction::fromDecimal(Value::parse(text));
}

ExactFraction parseFraction(std::string_view text)
{
    text = trimmed(text);
    const std::size_t slash = text.find('/');
    if (slash == std::string_view::npos) {
        return parseSingleNumber(text);
    }
    return ExactFraction::divide(parseSingleNumber(text.substr(0, slash)), parseSingleNumber(text.substr(slash + 1)));
}

}

Rational::Rational(const Integer& numerator, const Integer& denominator)
{
    if (denominator.isZero()) {
        throw DivisionByZero("NewType: zero denominator");
    }
    const Value signedNumerator = denominator.isNegative() ? numerator.value_.negated() : numerator.value_;
    fraction_ = ExactFraction::fromIntegers(signedNumerator, denominator.value_.magnitude());
}

Rational::Rational(std::string_view text)
{
    using RecentFractions = Internal::RecentTexts<Rational>;
    if (std::optional<ExactFraction> known = RecentFractions::fractionOf(text)) {
        fraction_ = std::move(*known);
        return;
    }
    fraction_ = parseFraction(text);
    RecentFractions::keep(text, fraction_);
}

Integer Rational::numerator() const { return Integer::fromValue(fraction_.numerator()); }

Integer Rational::denominator() const { return Integer::fromValue(Value(false, fraction_.denominator())); }

std::optional<std::uint64_t> Rational::repeatingBlockLength(std::uint64_t maxRepeatingDigits) const
{
    return fraction_.repeatingBlockLength(Internal::ExpansionLimits{maxRepeatingDigits});
}

DecimalExpansion Rational::decimalExpansion(std::uint64_t maxRepeatingDigits) const
{
    return fraction_.decimalExpansion(Internal::ExpansionLimits{maxRepeatingDigits});
}

std::string Rational::toRepeatingNotation(std::uint64_t maxRepeatingDigits) const
{
    return decimalExpansion(maxRepeatingDigits).toRepeatingNotation();
}

std::string Rational::preview(std::size_t edgeDigits) const
{
    if (const std::optional<Decimal> exact = toExactDecimal()) {
        return exact->preview(edgeDigits);
    }
    const std::int64_t edge = Internal::shownEdgeDigits(edgeDigits);
    const Decimal firstDigits = toDecimal(Precision::significantDigits(edge, RoundingMode::TowardZero));
    const std::int64_t leading = firstDigits.leadingDigitExponent();
    // The integer part and the first places are only divided out when the preview shows them.
    const Decimal shown = leading < -edge ? firstDigits : toDecimal(Precision::decimalPlaces(edge, RoundingMode::TowardZero));
    const auto digitsFrom = [&](const Integer& highestPower, std::size_t count) { return Internal::digitsOf(shown.internalValue(), highestPower.toInt64(), count); };
    return Internal::previewText({isNegative(), Integer(leading), std::nullopt, digitsFrom}, edgeDigits);
}

Decimal Rational::toDecimal(std::int64_t significantDigits) const
{
    return toDecimal(Precision::significantDigits(significantDigits, RoundingMode::TowardZero));
}

Decimal Rational::toDecimal(const Precision& precision) const
{
    return Decimal::fromValue(fraction_.toDecimal(precision));
}

Integer Rational::rounded(RoundingMode mode) const
{
    const bool goesToTheNearest = mode == RoundingMode::HalfEven || mode == RoundingMode::HalfAwayFromZero || mode == RoundingMode::HalfTowardZero;
    if (goesToTheNearest && !isInteger()) {
        return Integer::fromValue(Value::divide(fraction_.numerator(), Value(false, fraction_.denominator()), Precision::decimalPlaces(0, mode)));
    }
    Integer result(*this);
    const bool goesAwayFromZero = mode == RoundingMode::AwayFromZero || mode == (isNegative() ? RoundingMode::Floor : RoundingMode::Ceiling);
    if (goesAwayFromZero && !isInteger()) {
        result += isNegative() ? -1 : 1;
    }
    return result;
}

Decimal Rational::toDecimalTruncatedToPlaces(std::uint64_t decimalPlaces) const
{
    const auto places = static_cast<std::int64_t>(std::min<std::uint64_t>(decimalPlaces, std::numeric_limits<std::int64_t>::max()));
    return toDecimal(Precision::decimalPlaces(places, RoundingMode::TowardZero));
}

std::optional<Decimal> Rational::toExactDecimal() const
{
    std::optional<Value> exactDecimal = fraction_.toExactDecimal();
    if (!exactDecimal) {
        return std::nullopt;
    }
    return Decimal::fromValue(std::move(*exactDecimal));
}

Integer Rational::integerQuotient(const Rational& dividend, const Rational& divisor)
{
    return Integer::fromValue(ExactFraction::integerQuotient(dividend.fraction_, divisor.fraction_));
}

Rational::operator Integer() const { return Integer::fromValue(fraction_.integerPartTruncated()); }

Rational Rational::fractionalPart() const { return fromFraction(fraction_.fractionalPart()); }

}
