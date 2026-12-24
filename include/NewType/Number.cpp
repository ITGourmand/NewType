#include "NewType/Number.hpp"

#include "NewType/Errors.hpp"
#include "NewType/MemoryBudget.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/Preview.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace NewType {

namespace {

[[noreturn]] void refuseMixedOperation(const char* operation)
{
    throw std::invalid_argument(std::string("Number: ") + operation + " of a number too long to be stored with an irrational number is not supported");
}

bool exponentOfLiteralIsTooLargeForRationals(std::string_view text)
{
    const std::size_t markerPosition = text.find_first_of("eE");
    if (markerPosition == std::string_view::npos) {
        return false;
    }
    std::string_view exponentText = text.substr(markerPosition + 1);
    if (!exponentText.empty() && (exponentText.front() == '+' || exponentText.front() == '-')) {
        exponentText.remove_prefix(1);
    }
    // Another text than a number has its error told by the parser.
    constexpr std::size_t maximumSafeExponentCharacters = 7;
    const bool isNumber = !exponentText.empty() && std::all_of(exponentText.begin(), exponentText.end(), [](char character) { return character >= '0' && character <= '9'; });
    return isNumber && (exponentText.size() > maximumSafeExponentCharacters || std::stoull(std::string(exponentText)) > Number::maximumRationalDigits);
}

// A giant is a fraction: its digits and those of an irrational number part somewhere.
int compareWithIrrational(const Giant& giant, const Real& real)
{
    constexpr std::int64_t firstDigits = 30;
    const std::int64_t limit = Real::decisionDigits();
    for (std::int64_t digits = firstDigits;; digits = std::min(2 * digits, limit)) {
        if (Giant::compare(giant, Rational(real.toDecimal(Precision::significantDigits(digits, RoundingMode::Ceiling)))) >= 0) {
            return 1;
        }
        if (Giant::compare(giant, Rational(real.toDecimal(Precision::significantDigits(digits, RoundingMode::Floor)))) <= 0) {
            return -1;
        }
        if (digits >= limit) {
            throw Undecidable("Number: " + std::to_string(digits) + " digits do not tell which number is the larger");
        }
    }
}

// The operation on the representation that holds both numbers.
template <class OnRationals, class OnGiants, class OnReals>
Number combined(const Number& left, const Number& right, const char* operation, OnRationals&& onRationals, OnGiants&& onGiants, OnReals&& onReals)
{
    if (left.isRational() && right.isRational()) {
        return onRationals(left.rational(), right.rational());
    }
    if (left.isReal() || right.isReal()) {
        if (left.isGiant() || right.isGiant()) {
            refuseMixedOperation(operation);
        }
        return onReals(left.toReal(), right.toReal());
    }
    return onGiants(left.toGiant(), right.toGiant());
}

}

Number::Number(Giant giant)
{
    if (std::optional<Rational> rational = giant.toRationalIfAtMostDigits(maximumRationalDigits)) {
        representation_ = std::move(*rational);
    } else {
        representation_ = std::move(giant);
    }
}

Number::Number(Real real)
{
    if (std::optional<Rational> rational = real.asRational()) {
        representation_ = std::move(*rational);
    } else {
        representation_ = std::move(real);
    }
}

Number Number::fromDecimalLiteral(std::string_view text)
{
    if (exponentOfLiteralIsTooLargeForRationals(text)) {
        return Giant::fromDecimalLiteral(text);
    }
    return Rational(text);
}

const Rational& Number::rational() const
{
    if (const auto* value = std::get_if<Rational>(&representation_)) {
        return *value;
    }
    throw std::logic_error("Number: the value is not a fraction");
}

const Giant& Number::giant() const
{
    if (const auto* value = std::get_if<Giant>(&representation_)) {
        return *value;
    }
    throw std::logic_error("Number: the value is not a giant");
}

const Real& Number::real() const
{
    if (const auto* value = std::get_if<Real>(&representation_)) {
        return *value;
    }
    throw std::logic_error("Number: the value is not an irrational number");
}

Giant Number::toGiant() const
{
    if (isReal()) {
        throw std::invalid_argument("Number: an irrational number is not a sum of powers of ten");
    }
    return isGiant() ? giant() : Giant(rational());
}

Real Number::toReal() const
{
    if (isGiant()) {
        throw std::invalid_argument("Number: this operation is not supported for numbers with more than " + std::to_string(maximumRationalDigits) + " digits");
    }
    return isReal() ? real() : Real(rational());
}

bool Number::isZero() const { return isRational() && rational().isZero(); }

int Number::signum() const
{
    if (isRational()) {
        return rational().signum();
    }
    return isGiant() ? giant().signum() : real().signum();
}

std::optional<Integer> Number::exponentIfPowerOfTen() const
{
    if (isGiant()) {
        return giant().exponentIfPowerOfTen();
    }
    if (isReal() || rational().signum() <= 0) {
        return std::nullopt;
    }
    return Giant(rational()).exponentIfPowerOfTen();
}

std::string Number::toExactString(std::size_t maximumLength) const
{
    if (isReal()) {
        return real().toExactString(maximumLength);
    }
    std::string text = isGiant() ? giant().toExactString() : rational().toString();
    if (text.size() > maximumLength) {
        throw std::length_error("Number: the exact text of this number has more than " + std::to_string(maximumLength) + " characters");
    }
    return text;
}

std::string Number::toReadableString() const
{
    if (isReal()) {
        constexpr std::size_t longestExactForm = 10'000;
        constexpr std::size_t digitsOtherwise = 50;
        try {
            return toExactString(longestExactForm);
        } catch (const MemoryBudgetExceeded&) {
            throw;
        } catch (const std::length_error&) {
            return preview(digitsOtherwise);
        }
    }
    constexpr std::size_t longestDecimalAlwaysShown = 60;
    std::string exactText = toExactString();
    if (isRational() && !rational().isInteger()) {
        if (const std::optional<Decimal> decimal = rational().toExactDecimal()) {
            std::string decimalText = decimal->toString();
            if (decimalText.size() <= std::max(longestDecimalAlwaysShown, exactText.size())) {
                return decimalText;
            }
        }
    }
    return exactText;
}

std::string Number::preview(std::size_t edgeDigits) const
{
    if (isRational()) {
        return rational().preview(edgeDigits);
    }
    if (isGiant()) {
        return giant().preview(edgeDigits);
    }
    // More digits than the ones shown, and then those before the point.
    const std::int64_t edge = Internal::shownEdgeDigits(edgeDigits);
    const Decimal firstDigits = real().toDecimal(Precision::significantDigits(edge, RoundingMode::TowardZero));
    const std::int64_t leading = firstDigits.leadingDigitExponent();
    const Decimal shown = leading < -edge ? firstDigits : real().toDecimal(Precision::decimalPlaces(edge, RoundingMode::TowardZero));
    const auto digitsFrom = [&](const Integer& highestPower, std::size_t count) { return Internal::digitsOf(shown.internalValue(), highestPower.toInt64(), count); };
    return Internal::previewText({firstDigits.isNegative(), Integer(leading), std::nullopt, digitsFrom}, edgeDigits);
}

std::unique_ptr<TextStream> Number::openDigitStream() const { return isGiant() ? giant().openTextStream() : toReal().openDigitStream(); }

Number Number::rounded(const Precision& precision) const
{
    if (!isGiant()) {
        return Rational(toDecimal(precision));
    }
    if (precision.kind() == Precision::Kind::DecimalPlaces) {
        return giant().roundedAt(-Integer(precision.count()), precision.mode());
    }
    return giant().roundedAt(giant().leadingDigitPower() - Integer(precision.count() - 1), precision.mode());
}

Decimal Number::toDecimal(const Precision& precision) const
{
    if (isRational()) {
        return rational().toDecimal(precision);
    }
    if (isReal()) {
        return real().toDecimal(precision);
    }
    const Number result = rounded(precision);
    if (!result.isRational()) {
        throw std::length_error("Number: the decimal has more than " + std::to_string(maximumRationalDigits) + " digits");
    }
    return *result.rational().toExactDecimal();
}

double Number::toDouble() const
{
    if (!isGiant()) {
        return toReal().toDouble();
    }
    // The digits that tell a double from its neighbours, then a last one for what follows them.
    constexpr std::int64_t digitsRead = 800;
    constexpr int largestPower = 400;
    const Integer leading = giant().leadingDigitPower();
    const double sign = giant().isNegative() ? -1.0 : 1.0;
    if (Math::abs(leading) > Integer(largestPower)) {
        return leading.isNegative() ? sign * 0.0 : sign * std::numeric_limits<double>::infinity();
    }
    const std::int64_t lowest = leading.toInt64() - digitsRead;
    const Decimal digits(giant().digitsFrom(leading, static_cast<std::size_t>(digitsRead)) + "1e" + std::to_string(lowest));
    return sign * digits.toDouble();
}

std::string Number::toString() const
{
    if (isRational()) {
        return rational().toString();
    }
    return isGiant() ? giant().toString() : real().toExactString();
}

Number Number::operator-() const
{
    if (isRational()) {
        return -rational();
    }
    return isGiant() ? Number(-giant()) : Number(-real());
}

int Number::compare(const Number& left, const Number& right)
{
    if (left.isRational() && right.isRational()) {
        return left.rational().compare(right.rational());
    }
    if (left.isGiant() && right.isReal()) {
        return compareWithIrrational(left.giant(), right.real());
    }
    if (left.isReal() && right.isGiant()) {
        return -compareWithIrrational(right.giant(), left.real());
    }
    if (left.isReal() || right.isReal()) {
        return left.toReal().compare(right.toReal());
    }
    return Giant::compare(left.toGiant(), right.toGiant());
}

Number Number::add(const Number& left, const Number& right)
{
    return combined(
        left, right, "the sum", [](const Rational& a, const Rational& b) { return Number(a + b); }, [](const Giant& a, const Giant& b) { return Number(a + b); },
        [](const Real& a, const Real& b) { return Number(a + b); });
}

Number Number::subtract(const Number& left, const Number& right)
{
    return combined(
        left, right, "the difference", [](const Rational& a, const Rational& b) { return Number(a - b); }, [](const Giant& a, const Giant& b) { return Number(a - b); },
        [](const Real& a, const Real& b) { return Number(a - b); });
}

Number Number::multiply(const Number& left, const Number& right)
{
    if (left.isZero() || right.isZero()) {
        return {};
    }
    return combined(
        left, right, "the product", [](const Rational& a, const Rational& b) { return Number(a * b); }, [](const Giant& a, const Giant& b) { return Number(a * b); },
        [](const Real& a, const Real& b) { return Number(a * b); });
}

Number& Number::addAnyNumber(const Number& other) { return *this = add(*this, other); }
Number& Number::subtractAnyNumber(const Number& other) { return *this = subtract(*this, other); }
Number& Number::multiplyByAnyNumber(const Number& other) { return *this = multiply(*this, other); }

Number Number::divide(const Number& dividend, const Number& divisor)
{
    if (divisor.isZero()) {
        throw DivisionByZero("Number: division by zero");
    }
    if (dividend.isZero()) {
        return {};
    }
    return combined(
        dividend, divisor, "the quotient", [](const Rational& a, const Rational& b) { return Number(a / b); }, [](const Giant& a, const Giant& b) { return Number(a.dividedBy(b)); },
        [](const Real& a, const Real& b) { return Number(a / b); });
}

Number Number::integerQuotient(const Number& dividend, const Number& divisor)
{
    if (divisor.isZero()) {
        throw DivisionByZero("Number: division by zero");
    }
    return combined(
        dividend, divisor, "the quotient", [](const Rational& a, const Rational& b) { return Number(Rational::integerQuotient(a, b)); },
        [](const Giant& a, const Giant& b) { return Number((a - a.remainder(b)).dividedBy(b)); }, [](const Real& a, const Real& b) { return Number(Math::trunc(a / b)); });
}

Number Number::remainder(const Number& dividend, const Number& divisor)
{
    if (divisor.isZero()) {
        throw DivisionByZero("Number: division by zero");
    }
    return combined(
        dividend, divisor, "the remainder", [](const Rational& a, const Rational& b) { return Number(a % b); }, [](const Giant& a, const Giant& b) { return Number(a.remainder(b)); },
        [](const Real& a, const Real& b) { return Number(a - b * Math::trunc(a / b)); });
}

Number Number::rounded(RoundingMode mode) const
{
    if (isRational()) {
        return Rational(rational().rounded(mode));
    }
    return isGiant() ? Number(giant().rounded(mode)) : Number(Rational(real().rounded(mode)));
}

}
