#include "NewType/Value.hpp"

#include "NewType/Codec.hpp"
#include "NewType/Errors.hpp"
#include "NewType/Magnitude.hpp"
#include "NewType/RecentTexts.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <ostream>
#include <stdexcept>

namespace NewType::Internal {

namespace {

[[noreturn]] void divisionByZero()
{
    throw DivisionByZero("NewType: division by zero");
}

// About two billion digits.
constexpr Uint128 longestStoredPowerDigits = Uint128{1} << 31;

}

Value Value::parse(std::string_view text)
{
    using RecentValues = RecentTexts<Value>;
    if (std::optional<Value> known = RecentValues::valueOf(text)) {
        return std::move(*known);
    }
    Value value = read(text);
    RecentValues::keep(text, value);
    return value;
}

Value Value::read(std::string_view text)
{
    if (const std::optional<ShortDecimal> decimal = shortDecimalOf(text)) {
        const std::uint64_t unit = powerOfTenAsUint64(decimal->fractionDigits);
        const Limb limbs[2] = {decimal->digits % unit * powerOfTenAsUint64(digitsPerLimb - decimal->fractionDigits), decimal->digits / unit};
        return Value(decimal->negative, Magnitude::fromFewLimbs(-1, limbs));
    }
    if (const std::optional<PowerNotation> power = splitPowerNotation(text)) [[unlikely]] {
        const Value base = parse(power->base);
        // An exponent too large to be read: only 0 and 1 have such a power.
        if (power->exponentIsClamped && !(base.isZero() && power->exponent > 0) && !(base.magnitude_ == Magnitude::fromUnsigned(1))) {
            throw std::out_of_range("NewType: exponent out of range");
        }
        try {
            return Value(power->negative, base.raisedTo(power->exponent).magnitude_);
        } catch (const std::overflow_error&) {
            throw std::out_of_range("NewType: exponent out of range");
        }
    }
    ParsedNumber parsed = parseDecimal(text);
    return Value(parsed.negative, std::move(parsed.magnitude));
}

Value Value::raisedTo(std::int64_t exponent) const
{
    if (exponent == 0) {
        return fromUnsigned(1);
    }
    if (isZero()) {
        if (exponent < 0) {
            throw DivisionByZero("NewType: zero raised to a negative power");
        }
        return Value();
    }
    const bool resultIsNegative = negative_ && exponent % 2 != 0;
    const std::uint64_t count = exponent < 0 ? static_cast<std::uint64_t>(-(exponent + 1)) + 1 : static_cast<std::uint64_t>(exponent);

    // |value| = mantissa * 10^shift, the mantissa an integer that does not end with a zero.
    const std::int64_t shift = lowestDigitPower(magnitude_);
    Magnitude mantissa = shift == 0 ? magnitude_ : mulMagnitude(magnitude_, powerOfTen(-shift));
    Int128 resultShift = static_cast<Int128>(shift) * exponent;
    const bool isPowerOfTen = mantissa == Magnitude::fromUnsigned(1);
    if (exponent < 0 && !isPowerOfTen) {
        // 1 / mantissa is a finite decimal when the mantissa is a power of 2 or of 5: 1 / 2^a = 5^a / 10^a.
        const FactorsOfTwoAndFive factors = splitOffFactorsOfTwoAndFive(mantissa);
        if (!(factors.remainingFactor == Magnitude::fromUnsigned(1))) {
            throw std::invalid_argument("NewType: a negative power of this number is not a finite decimal");
        }
        mantissa = factors.twoCount != 0 ? powerOfSmallBase(5, factors.twoCount) : powerOfSmallBase(2, factors.fiveCount);
        resultShift -= static_cast<Int128>(factors.twoCount + factors.fiveCount) * count;
    }
    // A few products are refused on their own when they are too long: that of numbers mostly made of zeros is not.
    constexpr std::uint64_t mostCountOfAnyLength = 4;
    const Uint128 resultDigits = static_cast<Uint128>(highestDigitPower(mantissa) + 1) * count;
    if (!isPowerOfTen && resultDigits > longestStoredPowerDigits && count > mostCountOfAnyLength) {
        throw std::length_error("NewType: the power is too long to be stored");
    }
    if (resultShift > maximumDecimalExponent || resultShift < -maximumDecimalExponent) {
        throw std::overflow_error("NewType: exponent out of range");
    }
    if (isPowerOfTen) {
        return Value(resultIsNegative, powerOfTen(static_cast<std::int64_t>(resultShift)));
    }
    return Value(resultIsNegative, mulMagnitude(raiseMagnitude(mantissa, count), powerOfTen(static_cast<std::int64_t>(resultShift))));
}

std::int64_t Value::leadingDigitExponent() const noexcept
{
    return highestDigitPower(magnitude_);
}

std::uint64_t Value::significantDigitCount() const noexcept
{
    if (isZero()) {
        return 0;
    }
    return static_cast<std::uint64_t>(highestDigitPower(magnitude_) - lowestDigitPower(magnitude_)) + 1;
}

int Value::compareAnyValues(const Value& left, const Value& right)
{
    if (left.negative_ != right.negative_) {
        return left.negative_ ? -1 : 1;
    }
    const int magnitudeOrdering = compareMagnitude(left.magnitude_, right.magnitude_);
    return left.negative_ ? -magnitudeOrdering : magnitudeOrdering;
}

bool Value::equalMagnitudes(const Value& left, const Value& right) { return left.magnitude_ == right.magnitude_; }

void Value::addAnyValue(const Value& other, bool otherNegative)
{
    if (other.isZero()) {
        return;
    }
    if (isZero()) {
        magnitude_ = other.magnitude_;
        negative_ = otherNegative;
        return;
    }
    if (negative_ == otherNegative) {
        addToMagnitude(magnitude_, other.magnitude_);
        return;
    }
    if (subtractFromMagnitude(magnitude_, other.magnitude_)) {
        negative_ = otherNegative;
    }
    if (magnitude_.isZero()) {
        negative_ = false;
    }
}

void Value::multiplyByAnyValue(const Value& other)
{
    if (isZero() || other.isZero()) {
        *this = Value();
        return;
    }
    // A product that throws leaves the sign as it was.
    magnitude_ = mulMagnitude(magnitude_, other.magnitude_);
    negative_ = negative_ != other.negative_;
}

// left + right, or left - right when the sign given for the right one is not its own.
Value Value::sumOfAnyValues(const Value& left, const Value& right, bool rightNegative)
{
    if (left.negative_ == rightNegative || right.isZero()) {
        return Value(left.negative_, addMagnitude(left.magnitude_, right.magnitude_));
    }
    const int ordering = compareMagnitude(left.magnitude_, right.magnitude_);
    if (ordering == 0) {
        return {};
    }
    return ordering > 0 ? Value(left.negative_, subtractSmaller(left.magnitude_, right.magnitude_)) : Value(rightNegative, subtractSmaller(right.magnitude_, left.magnitude_));
}

Value Value::productOfAnyValues(const Value& left, const Value& right)
{
    return left.isZero() || right.isZero() ? Value() : Value(left.negative_ != right.negative_, mulMagnitude(left.magnitude_, right.magnitude_));
}

Value Value::divide(const Value& dividend, const Value& divisor, std::int64_t significantDigits)
{
    if (divisor.isZero()) {
        divisionByZero();
    }
    if (significantDigits < 1) {
        throw std::invalid_argument("NewType: the precision must be at least 1 digit");
    }
    if (dividend.isZero()) {
        return Value();
    }
    return Value(dividend.negative_ != divisor.negative_, divideMagnitude(dividend.magnitude_, divisor.magnitude_, significantDigits));
}

namespace {

// Whether a value cut between two representable numbers goes to the one farther from zero. guardDigit is the first
// digit cut off, hasMoreBelow says that nonzero digits follow it.
bool roundsAwayFromZero(RoundingMode mode, bool negative, int guardDigit, bool hasMoreBelow, bool lastKeptDigitIsOdd)
{
    switch (mode) {
    case RoundingMode::TowardZero:
        return false;
    case RoundingMode::AwayFromZero:
        return true;
    case RoundingMode::Floor:
        return negative;
    case RoundingMode::Ceiling:
        return !negative;
    case RoundingMode::HalfAwayFromZero:
        return guardDigit >= 5;
    case RoundingMode::HalfTowardZero:
        return guardDigit > 5 || (guardDigit == 5 && hasMoreBelow);
    case RoundingMode::HalfEven:
        return guardDigit > 5 || (guardDigit == 5 && (hasMoreBelow || lastKeptDigitIsOdd));
    }
    return false;
}

// Keeps the digits at or above 10^cut.
Value roundedAtCut(bool negative, const Magnitude& magnitude, bool hasMoreBelow, std::int64_t cut, RoundingMode mode)
{
    const bool isZero = magnitude.isZero();
    const std::int64_t lowest = isZero ? cut : lowestDigitPower(magnitude);
    if (lowest >= cut && !hasMoreBelow) {
        return Value(negative, magnitude);
    }
    const int guardDigit = isZero ? 0 : digitAt(magnitude, cut - 1);
    const bool moreBelowGuard = hasMoreBelow || lowest < cut - 1;
    Magnitude kept = isZero ? Magnitude() : keepAtOrAbove(magnitude, cut);
    const bool lastKeptDigitIsOdd = !kept.isZero() && digitAt(kept, cut) % 2 != 0;
    if ((guardDigit != 0 || moreBelowGuard) && roundsAwayFromZero(mode, negative, guardDigit, moreBelowGuard, lastKeptDigitIsOdd)) {
        addToMagnitude(kept, powerOfTen(cut));
    }
    return Value(negative, std::move(kept));
}

}

Value Value::roundedFromTruncation(bool negative, const Magnitude& magnitude, bool hasMoreBelow, const Precision& precision)
{
    if (precision.kind() == Precision::Kind::DecimalPlaces) {
        if (!hasMoreBelow && (magnitude.isZero() || precision.count() >= -lowestDigitPower(magnitude))) {
            return Value(negative, magnitude);
        }
        if (precision.count() > maximumDecimalExponent) {
            throw std::overflow_error("NewType: exponent out of range");
        }
        // Above every number: zero, or a power of ten that is refused.
        constexpr std::int64_t highestCut = maximumDecimalExponent + 2 * digitsPerLimb;
        return roundedAtCut(negative, magnitude, hasMoreBelow, precision.count() < -highestCut ? highestCut : -precision.count(), precision.mode());
    }
    if (magnitude.isZero()) {
        // Nothing but what lies below: there is no digit to place the significant digits from.
        if (hasMoreBelow) {
            throw std::logic_error("NewType: significant digits of a number without digits");
        }
        return Value();
    }
    const std::int64_t highest = highestDigitPower(magnitude);
    const std::int64_t lowest = lowestDigitPower(magnitude);
    if (!hasMoreBelow && precision.count() > highest - lowest) {
        return Value(negative, magnitude);
    }
    if (precision.count() > highest + maximumDecimalExponent) {
        throw std::overflow_error("NewType: exponent out of range");
    }
    return roundedAtCut(negative, magnitude, hasMoreBelow, highest - precision.count() + 1, precision.mode());
}

Value Value::rounded(const Precision& precision) const
{
    return roundedFromTruncation(negative_, magnitude_, false, precision);
}

Value Value::divide(const Value& dividend, const Value& divisor, const Precision& precision)
{
    if (divisor.isZero()) {
        divisionByZero();
    }
    if (dividend.isZero()) {
        return Value();
    }
    const bool negative = dividend.negative_ != divisor.negative_;
    // The digits of the quotient down to one below the rounding position, then one rounding. More digits than any number
    // can have are as good as this many.
    constexpr std::int64_t mostDigits = 4 * maximumDecimalExponent;
    std::int64_t neededDigits = std::clamp(precision.count(), -mostDigits, mostDigits);
    if (precision.kind() == Precision::Kind::DecimalPlaces) {
        // The leading digit of the quotient has this weight or the one below.
        const std::int64_t leadingPower = highestDigitPower(dividend.magnitude_) - highestDigitPower(divisor.magnitude_);
        neededDigits += leadingPower + 1;
        if (neededDigits < 0) {
            // The quotient is below a tenth of the last place.
            return roundedFromTruncation(negative, Magnitude(), true, precision);
        }
    }
    // A quotient that ends does so within the digits of the dividend and those of 1 / 2^n, however many are asked for.
    const auto longestThatEnds = static_cast<std::int64_t>(dividend.significantDigitCount() + 3 * divisor.significantDigitCount() + 2);
    if (constexpr std::int64_t costOfTrying = 8; neededDigits / costOfTrying > longestThatEnds) {
        if (const TruncatedQuotient whole = divideMagnitudeTruncated(dividend.magnitude_, divisor.magnitude_, longestThatEnds); whole.isExact) {
            return roundedFromTruncation(negative, whole.quotient, false, precision);
        }
    }
    const TruncatedQuotient truncated = divideMagnitudeTruncated(dividend.magnitude_, divisor.magnitude_, neededDigits + 1);
    return roundedFromTruncation(negative, truncated.quotient, !truncated.isExact, precision);
}

Value Value::quotientOfLong(const Value& dividend, const Value& divisor)
{
    if (divisor.isZero()) {
        divisionByZero();
    }
    if (dividend.isZero()) {
        return Value();
    }
    return Value(dividend.negative_ != divisor.negative_, quotientMagnitude(dividend.magnitude_, divisor.magnitude_));
}

Value Value::remainderOfLong(const Value& dividend, const Value& divisor)
{
    if (divisor.isZero()) {
        divisionByZero();
    }
    if (dividend.isZero()) {
        return Value();
    }
    return Value(dividend.negative_, remainderMagnitude(dividend.magnitude_, divisor.magnitude_));
}

void Value::divideAnyValue(std::uint64_t divisor, bool divisorNegative)
{
    if (const std::span<const Limb> limbs = magnitude_.limbsOfFewLimbInteger(); !limbs.empty() && divisor != 0) {
        Limb quotient[Magnitude::inlineCapacity];
        (void)divideByWord({quotient, limbs.size()}, limbs, divisor);
        magnitude_.becomeFewLimbs(0, {quotient, limbs.size()});
        negative_ = negative_ != divisorNegative && !isZero();
    } else {
        *this = quotientOfLong(*this, Value(divisorNegative, Magnitude::fromUnsigned(divisor)));
    }
}

void Value::takeRemainderOfAnyValue(std::uint64_t divisor)
{
    if (const std::span<const Limb> limbs = magnitude_.limbsOfFewLimbInteger(); !limbs.empty() && divisor != 0) {
        magnitude_.becomeUnsigned(remainderByWord(limbs, divisor));
        negative_ = negative_ && !isZero();
    } else {
        *this = remainderOfLong(*this, Value(false, Magnitude::fromUnsigned(divisor)));
    }
}

Value Value::greatestCommonDivisor(const Value& first, const Value& second)
{
    return Value(false, Internal::greatestCommonDivisor(first.magnitude_, second.magnitude_));
}

Value Value::keepDigitsAtOrAbove(std::int64_t power) const
{
    if (isZero()) {
        return *this;
    }
    return Value(negative_, keepAtOrAbove(magnitude_, power));
}

Value Value::keepDigitsBelow(std::int64_t power) const
{
    if (isZero()) {
        return *this;
    }
    return Value(negative_, keepBelow(magnitude_, power));
}

Value Value::roundedAt(std::int64_t power) const
{
    if (isZero() || power <= lowestDigitPower(magnitude_)) {
        return *this;
    }
    Magnitude result = keepAtOrAbove(magnitude_, power);
    if (digitAt(magnitude_, power - 1) >= 5) {
        result = addMagnitude(result, powerOfTen(power));
    }
    return Value(negative_, std::move(result));
}

bool Value::reciprocalHasFiniteExpansion() const
{
    if (isZero()) {
        return true;
    }
    // The digits read as an integer, without their trailing zeros.
    const Magnitude mantissa = mulMagnitude(magnitude_, powerOfTen(-lowestDigitPower(magnitude_)));
    return splitOffFactorsOfTwoAndFive(mantissa).remainingFactor == Magnitude::fromUnsigned(1);
}

std::string Value::toString(bool scientific) const
{
    return formatDecimalString(magnitude_, negative_, scientific);
}

void Value::write(std::ostream& os, bool scientific) const
{
    struct DestinationFailed { };
    try {
        formatDecimal(magnitude_, negative_, scientific, [&os](std::string_view piece) {
            if (!os.write(piece.data(), static_cast<std::streamsize>(piece.size()))) {
                throw DestinationFailed();
            }
        });
    } catch (const DestinationFailed&) {
        // The stream tells its caller; the digits left, perhaps billions of them, have no place to go.
    }
}

void Value::insertInto(std::ostream& os) const
{
    // std::setw asks for blanks around a text that is shorter. The others are written without being held in memory.
    if (os.width() > 0 && textLengthOf(magnitude_, false) <= static_cast<std::uint64_t>(os.width()) + 2) {
        os << toString();
        return;
    }
    os.width(0);
    write(os);
}

double Value::toDouble() const
{
    if (isZero()) {
        return 0.0;
    }
    if (magnitude_.isInline() && magnitude_.highestPosition() <= 0 && magnitude_.lowestPosition() >= -1) {
        // m / 10^k where both are doubles: the quotient is rounded once.
        constexpr std::int64_t mostDigits = 15;
        const std::int64_t places = std::max<std::int64_t>(0, -lowestDigitPower(magnitude_));
        if (highestDigitPower(magnitude_) + places < mostDigits) {
            const std::uint64_t scale = powerOfTenAsUint64(static_cast<unsigned>(places));
            const std::uint64_t digits = magnitude_.limbAt(0) * scale + magnitude_.limbAt(-1) / (limbBase / scale);
            const double size = static_cast<double>(digits) / static_cast<double>(scale);
            return negative_ ? -size : size;
        }
    }
    // No double and no middle of two doubles has more than 768 digits: beyond that, one more digit is enough to say
    // that the value is above its first digits.
    constexpr std::uint64_t digitsRead = 800;
    std::string text;
    if (significantDigitCount() > digitsRead) {
        text = keepDigitsAtOrAbove(leadingDigitExponent() - static_cast<std::int64_t>(digitsRead) + 1).toString(true);
        const std::size_t marker = text.find('e');
        const std::size_t mantissaLength = digitsRead + (negative_ ? 2 : 1);
        std::string mantissa = text.substr(0, marker);
        if (mantissa.find('.') == std::string::npos) {
            mantissa += '.';
        }
        mantissa.resize(std::max(mantissa.size(), mantissaLength), '0');
        text = mantissa + "1" + text.substr(marker);
    } else {
        text = toString(true);
    }
    if (const std::optional<double> value = parseDouble(text)) {
        return *value;
    }
    return leadingDigitExponent() > 0 ? (negative_ ? -HUGE_VAL : HUGE_VAL) : (negative_ ? -0.0 : 0.0);
}

std::uint64_t Value::toUint64() const
{
    if (isZero() || leadingDigitExponent() < 0) {
        return 0;
    }
    if (negative_ || magnitude_.highestPosition() > 1) {
        throw std::out_of_range("NewType: the value does not fit in a uint64_t");
    }
    const Uint128 integerPart = static_cast<Uint128>(magnitude_.limbAt(1)) * limbBase + magnitude_.limbAt(0);
    if (integerPart > std::numeric_limits<std::uint64_t>::max()) {
        throw std::out_of_range("NewType: the value does not fit in a uint64_t");
    }
    return static_cast<std::uint64_t>(integerPart);
}

std::int64_t Value::toInt64() const
{
    if (isZero()) {
        return 0;
    }
    if (leadingDigitExponent() < 0) {
        return 0;
    }
    if (magnitude_.highestPosition() > 1) {
        throw std::out_of_range("NewType: the value does not fit in an int64_t");
    }
    const Uint128 integerPart = static_cast<Uint128>(magnitude_.limbAt(1)) * limbBase + magnitude_.limbAt(0);
    const Uint128 limit = negative_ ? (Uint128{1} << 63) : (Uint128{1} << 63) - 1;
    if (integerPart > limit) {
        throw std::out_of_range("NewType: the value does not fit in an int64_t");
    }
    return negative_ ? static_cast<std::int64_t>(-static_cast<std::int64_t>(integerPart - 1) - 1)
                     : static_cast<std::int64_t>(integerPart);
}

}
