#include "NewType/Real.hpp"

#include "NewType/Immortal.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/RealForm.hpp"
#include "NewType/RealSettings.hpp"

#include <algorithm>
#include <atomic>
#include <stdexcept>

namespace NewType {

namespace Internal {

namespace {
std::atomic<std::int64_t> decisionDigitsSetting{3'000};
}

std::int64_t decisionDigits() noexcept { return decisionDigitsSetting.load(std::memory_order_relaxed); }
void setDecisionDigits(std::int64_t digits) noexcept { decisionDigitsSetting.store(digits, std::memory_order_relaxed); }

}

namespace {

using Internal::RealForm;

// The digits of a real number, a growing run of places at a time.
class RealDigitStream final : public TextStream {
public:
    explicit RealDigitStream(Real value)
        : value_(std::move(value))
    {
    }

    [[nodiscard]] bool readNextCharacters(std::string& destination, std::size_t maxCharacters) override
    {
        if (maxCharacters == 0) {
            return !(finished_ && offset_ == pending_.size());
        }
        while (offset_ == pending_.size()) {
            if (finished_) {
                return false;
            }
            produceMore();
        }
        const std::size_t count = std::min(maxCharacters, pending_.size() - offset_);
        destination.append(pending_, offset_, count);
        offset_ += count;
        return true;
    }

private:
    static constexpr std::uint64_t firstRunOfPlaces = 64;

    Real value_;
    std::string pending_;
    std::size_t offset_ = 0;
    std::uint64_t placesProduced_ = 0;
    // The places of a finite expansion.
    std::optional<std::uint64_t> lastPlace_;
    bool started_ = false;
    bool finished_ = false;

    // The stream only changes once the digits are there: after an error, the next reading asks for the same ones.
    void produceMore()
    {
        if (!started_) {
            start();
            return;
        }
        std::uint64_t target = placesProduced_ + placesProduced_ / 2 + firstRunOfPlaces;
        const bool reachesTheEnd = lastPlace_ && target >= *lastPlace_;
        if (reachesTheEnd) {
            target = *lastPlace_;
        }
        const Decimal truncated = Math::abs(value_.toDecimal(Precision::decimalPlaces(static_cast<std::int64_t>(target), RoundingMode::TowardZero)));
        const std::string text = truncated.toString();
        const std::size_t point = text.find('.');
        std::string places = point == std::string::npos ? std::string() : text.substr(point + 1);
        places.resize(static_cast<std::size_t>(target), '0');
        takeRun(places.substr(static_cast<std::size_t>(placesProduced_)), reachesTheEnd);
        placesProduced_ = target;
    }

    void start()
    {
        const int sign = value_.signum();
        const Integer whole(value_);
        std::string text = (sign < 0 && whole.isZero() ? "-" : "") + whole.toString();
        std::optional<std::uint64_t> lastPlace;
        if (const std::optional<Rational> rational = value_.asRational()) {
            if (const std::optional<Decimal> exact = rational->toExactDecimal()) {
                const std::uint64_t digits = exact->significantDigitCount();
                const std::int64_t lowest = exact->isZero() ? 0 : exact->leadingDigitExponent() - static_cast<std::int64_t>(digits) + 1;
                lastPlace = lowest < 0 ? static_cast<std::uint64_t>(-lowest) : 0;
            }
        }
        const bool isWhole = lastPlace && *lastPlace == 0;
        if (!isWhole) {
            text += '.';
        }
        takeRun(std::move(text), isWhole);
        lastPlace_ = lastPlace;
        started_ = true;
    }

    void takeRun(std::string run, bool isLast) noexcept
    {
        pending_ = std::move(run);
        offset_ = 0;
        finished_ = isLast;
    }
};

}

Real::Real(const Rational& value)
    : form_(value.isZero() ? nullptr : std::make_shared<const RealForm>(value))
{
}

Real::Real(std::string_view text)
    : Real(Rational(text))
{
}

Real Real::fromForm(Internal::RealForm form)
{
    Real result;
    if (!form.isZero()) {
        result.form_ = std::make_shared<const RealForm>(std::move(form));
    }
    return result;
}

const Internal::RealForm& Real::form() const
{
    static const Internal::Immortal zero{RealForm()};
    return form_ ? *form_ : *zero;
}

std::optional<Rational> Real::asRational() const { return Internal::provenRationalOf(form()); }

int Real::signum() const { return Internal::signOf(form(), decisionDigits()); }

bool Real::hasSameFormAs(const Real& other) const { return form_ == other.form_ || Internal::sameForm(form(), other.form()); }

Real Real::operator-() const { return fromForm(Internal::negated(form())); }

Real& Real::operator+=(const Real& other)
{
    *this = fromForm(Internal::add(form(), other.form()));
    return *this;
}

Real& Real::operator-=(const Real& other)
{
    *this = fromForm(Internal::subtract(form(), other.form()));
    return *this;
}

Real& Real::operator*=(const Real& other)
{
    *this = fromForm(Internal::multiply(form(), other.form()));
    return *this;
}

Real& Real::operator/=(const Real& other)
{
    *this = fromForm(Internal::divide(form(), other.form()));
    return *this;
}

int Real::compare(const Real& other) const
{
    if (hasSameFormAs(other)) {
        return 0;
    }
    if (form().isRational() && other.form().isRational()) {
        return form().rational().compare(other.form().rational());
    }
    return Internal::signOf(Internal::subtract(form(), other.form()), decisionDigits());
}

Decimal Real::toDecimal(const Precision& precision) const
{
    return Decimal::fromInternalValue(Internal::roundedValue(form(), precision, decisionDigits()));
}

double Real::toDouble() const
{
    if (const std::optional<Rational> rational = asRational()) {
        if (const std::optional<Decimal> exact = rational->toExactDecimal()) {
            return exact->toDouble();
        }
    }
    // The double nearest to both ends of a ball is the double nearest to the number. A number that is not a finite
    // decimal is not halfway between two doubles: enough digits tell on which side of the middle it is.
    constexpr std::int64_t firstDigits = 24;
    for (std::int64_t digits = firstDigits;; digits *= 2) {
        const Decimal low = toDecimal(Precision::significantDigits(digits, RoundingMode::Floor));
        const Decimal high = toDecimal(Precision::significantDigits(digits, RoundingMode::Ceiling));
        if (const double value = low.toDouble(); value == high.toDouble()) {
            return value;
        }
        if (digits >= decisionDigits()) {
            throw Undecidable("NewType: " + std::to_string(digits) + " digits do not tell which double is the nearest");
        }
    }
}

Integer Real::rounded(RoundingMode mode) const
{
    return Integer::fromInternalValue(Internal::roundedValue(form(), Precision::decimalPlaces(0, mode), decisionDigits()));
}

std::string Real::toExactString(std::size_t maximumLength) const { return Internal::describe(form(), maximumLength); }

std::unique_ptr<TextStream> Real::openDigitStream() const { return std::make_unique<RealDigitStream>(*this); }

std::int64_t Real::decisionDigits() noexcept { return Internal::decisionDigits(); }

void Real::setDecisionDigits(std::int64_t digits)
{
    if (digits < 1) {
        throw std::invalid_argument("NewType: the decision digits must be at least 1");
    }
    // No number has more digits.
    Internal::setDecisionDigits(std::min(digits, Internal::maximumDecimalExponent));
}

std::string Real::toString() const
{
    if (form().isRational() && form().rational().isInteger()) {
        return form().rational().toString();
    }
    constexpr std::int64_t digits = 50;
    const Decimal rounded = toDecimal(Precision::significantDigits(digits));
    const bool endsAboveTheUnits = !rounded.isZero() && rounded.leadingDigitExponent() >= digits;
    return rounded.toString(endsAboveTheUnits);
}

}
