#include "NewType/Giant.hpp"

#include "NewType/Codec.hpp"
#include "NewType/Errors.hpp"
#include "NewType/Magnitude.hpp"
#include "NewType/ModularArithmetic.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/Preview.hpp"
#include "NewType/ValueArithmetic.hpp"

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <utility>

namespace NewType {

namespace {

using Internal::floorDivide;
using Internal::FloorDivision;
using Internal::modulo;
using Internal::powerModulo;

// Digits of the text read from a stream in one step.
constexpr std::size_t digitsPerRead = 4096;
// A power of ten modulo a denominator is carried from a position to another one this close, instead of being
// computed again from its exponent.
constexpr std::int64_t longestCarriedDistance = std::int64_t{1} << 40;

std::int64_t digitCountOf(const Integer& value) { return value.isZero() ? 1 : value.leadingDigitExponent() + 1; }

Integer tenToThe(std::int64_t exponent) { return Math::power(10, exponent); }

// value modulo 10^digits, in [0, 10^digits).
Integer lowDigits(const Integer& value, std::int64_t digits)
{
    Integer kept = value;
    kept.keepDigitsBelow(digits);
    if (kept.isNegative()) {
        kept += tenToThe(digits);
    }
    return kept;
}

// The inverse of a digit that is coprime with ten.
int inverseModuloTen(int digit)
{
    static constexpr int inverses[10] = {0, 1, 0, 7, 0, 0, 0, 3, 0, 9};
    return inverses[digit];
}

int lastDigitOf(const Integer& value) { return static_cast<int>(lowDigits(value, 1).toInt64()); }

// 1 / 10 modulo a number coprime with ten: (1 + m t) / 10 for the digit t that makes it an integer.
Integer inverseOfTenModulo(const Integer& modulus)
{
    const int digit = (10 - inverseModuloTen(lastDigitOf(modulus))) % 10;
    return (Integer(1) + modulus * Integer(digit)) / Integer(10);
}

// 1 / value modulo 10^digits for a value coprime with ten: each step doubles the digits that are right.
Integer inverseModuloPowerOfTen(const Integer& value, std::int64_t digits)
{
    Integer inverse(inverseModuloTen(lastDigitOf(value)));
    for (std::int64_t known = 1; known < digits;) {
        known = std::min(digits, 2 * known);
        inverse = lowDigits(inverse * (Integer(2) - lowDigits(value, known) * inverse), known);
    }
    return inverse;
}

// coefficient * 10^exponent with the coefficient in its form: a numerator that is not a multiple of ten over a
// denominator without factors 2 and 5.
Giant::Term canonicalTerm(const Rational& coefficient, Integer exponent)
{
    Integer numerator = coefficient.numerator();
    Integer denominator = coefficient.denominator();
    const Internal::FactorsOfTwoAndFive factors = Internal::splitOffFactorsOfTwoAndFive(denominator.internalValue().magnitude());
    if (factors.twoCount != 0 || factors.fiveCount != 0) {
        // 1 / (2^a 5^b) = 2^(s - a) 5^(s - b) / 10^s with s = max(a, b).
        const std::uint64_t shift = std::max(factors.twoCount, factors.fiveCount);
        numerator = numerator * Math::power(2, shift - factors.twoCount) * Math::power(5, shift - factors.fiveCount);
        denominator = Integer::fromInternalValue(Internal::Value(false, factors.remainingFactor));
        exponent -= Integer(shift);
    }
    const std::int64_t trailingZeros = Internal::lowestDigitPower(numerator.internalValue().magnitude());
    if (trailingZeros > 0) {
        numerator = Integer::fromInternalValue(Internal::shifted(numerator.internalValue(), -trailingZeros));
        exponent += Integer(trailingZeros);
    }
    return {Rational(numerator, denominator), std::move(exponent)};
}

// Terms farther apart than this stand above the sum of the terms that follow them, with room for the digits that
// the computations on windows of digits rely on.
Integer separationOf(const std::vector<Giant::Term>& terms)
{
    std::int64_t digits = 0;
    for (const Giant::Term& term : terms) {
        digits += digitCountOf(term.coefficient.numerator()) + digitCountOf(term.coefficient.denominator());
    }
    return Integer(2 * digits + digitCountOf(Integer(static_cast<std::uint64_t>(terms.size()))) + 8);
}

// The digits of the absolute value of a giant, wherever they are asked for.
class DigitWindow {
public:
    explicit DigitWindow(const Giant& giant)
    {
        const bool negative = giant.isNegative();
        entries_.reserve(giant.terms().size());
        for (const Giant::Term& term : giant.terms()) {
            const Integer numerator = term.coefficient.numerator();
            entries_.push_back(Entry{negative ? -numerator : numerator, term.coefficient.denominator(), term.exponent, {}, {}, false, {}, 0});
            denominatorDigits_ += digitCountOf(entries_.back().denominator);
        }
    }

    // floor(|G| / 10^lowPower) modulo 10^width.
    [[nodiscard]] Integer digits(const Integer& lowPower, std::int64_t width)
    {
        const Cut cut = cutAt(lowPower, width, true);
        // fraction + belowRemainder / belowDenominator, floored without reducing a fraction of long integers.
        const Integer numerator = cut.fraction.numerator() * cut.belowDenominator + cut.belowRemainder * cut.fraction.denominator();
        const FloorDivision whole = floorDivide(numerator, cut.fraction.denominator() * cut.belowDenominator);
        Integer value = cut.low + whole.quotient;
        if (whole.remainder.isZero() && cut.signOfTheRest < 0) {
            value -= 1;
        }
        return lowDigits(value, width);
    }

    struct IntegerPart {
        // |G| = the sum of these terms + the rest, the rest being far below the point.
        std::vector<Giant::Term> terms;
        // What the terms leave after the point, in [0, 1).
        Rational fraction;
        int signOfTheRest = 0;
    };

    [[nodiscard]] IntegerPart integerPart()
    {
        Cut cut = cutAt(Integer(0), 1, false);
        IntegerPart part;
        part.terms = std::move(cut.terms);
        const Rational fraction = cut.fraction + Rational(cut.belowRemainder, cut.belowDenominator);
        part.fraction = fraction - Math::floor(fraction);
        part.signOfTheRest = cut.signOfTheRest;
        return part;
    }

private:
    struct Entry {
        Integer numerator; // with the sign that the term has in |G|
        Integer denominator;
        Integer exponent;
        // 10^powerExponent modulo the denominator, kept from the last window.
        Integer powerExponent;
        Integer power;
        bool hasPower;
        // 1 / denominator modulo 10^inverseDigits.
        Integer inverse;
        std::int64_t inverseDigits;
    };

    struct Cut {
        // The integer parts of the terms at or above the cut, modulo 10^width.
        Integer low;
        // The sum of the fractions that the terms above the cut leave below it.
        Rational fraction;
        // What the term that reaches the cut from below leaves under it: belowRemainder / belowDenominator.
        Integer belowRemainder;
        Integer belowDenominator{1};
        int signOfTheRest = 0;
        std::vector<Giant::Term> terms;
    };

    std::vector<Entry> entries_;
    std::int64_t denominatorDigits_ = 0;

    // 10^exponent modulo the denominator of the entry, for an exponent that is not negative.
    const Integer& powerOfTenModulo(Entry& entry, const Integer& exponent)
    {
        if (entry.hasPower) {
            const Integer distance = exponent - entry.powerExponent;
            if (distance.isZero()) {
                return entry.power;
            }
            if (Math::abs(distance) <= Integer(longestCarriedDistance)) {
                const Integer step = distance.isNegative() ? inverseOfTenModulo(entry.denominator) : Integer(10);
                entry.power = modulo(entry.power * powerModulo(step, Math::abs(distance), entry.denominator), entry.denominator);
                entry.powerExponent = exponent;
                return entry.power;
            }
        }
        entry.power = powerModulo(Integer(10), exponent, entry.denominator);
        entry.powerExponent = exponent;
        entry.hasPower = true;
        return entry.power;
    }

    const Integer& inverseOfDenominator(Entry& entry, std::int64_t digits)
    {
        if (entry.inverseDigits < digits) {
            entry.inverse = inverseModuloPowerOfTen(entry.denominator, digits);
            entry.inverseDigits = digits;
        }
        return entry.inverse;
    }

    // The terms are far apart: at most one of those below the cut reaches up to it, and the others, taken together,
    // are too small to change anything but the side of an exact boundary.
    Cut cutAt(const Integer& lowPower, std::int64_t width, bool wantLow)
    {
        Cut cut;
        bool belowSeen = false;
        for (Entry& entry : entries_) {
            const Integer distance = entry.exponent - lowPower;
            const bool hasDenominator = !(entry.denominator == 1);
            if (!distance.isNegative()) {
                // numerator * 10^distance / denominator = quotient + residue / denominator.
                Integer residue;
                if (hasDenominator) {
                    residue = modulo(entry.numerator * powerOfTenModulo(entry, distance), entry.denominator);
                    cut.fraction += Rational(residue, entry.denominator);
                }
                if (wantLow) {
                    if (distance < Integer(width)) {
                        cut.low += lowDigits(floorDivide(entry.numerator * tenToThe(distance.toInt64()), entry.denominator).quotient, width);
                    } else if (hasDenominator) {
                        // The numerator times 10^distance is zero modulo 10^width: quotient * denominator = -residue.
                        cut.low += lowDigits(-(residue * lowDigits(inverseOfDenominator(entry, width), width)), width);
                    }
                } else {
                    cut.terms.push_back({Rational(entry.numerator, entry.denominator), entry.exponent});
                }
                continue;
            }
            const Integer depth = -distance;
            const bool reachesTheCut = !belowSeen && depth <= Integer(digitCountOf(entry.numerator) + denominatorDigits_ + 2);
            belowSeen = true;
            if (reachesTheCut) {
                cut.belowDenominator = entry.denominator * tenToThe(depth.toInt64());
                FloorDivision division = floorDivide(entry.numerator, cut.belowDenominator);
                cut.low += division.quotient;
                cut.belowRemainder = std::move(division.remainder);
                if (!wantLow) {
                    cut.terms.push_back({Rational(entry.numerator, entry.denominator), entry.exponent});
                }
            } else if (cut.signOfTheRest == 0) {
                cut.signOfTheRest = entry.numerator.signum();
            }
        }
        return cut;
    }
};

std::string paddedDigits(const Integer& value, std::size_t width)
{
    std::string text = value.toString();
    if (text.size() < width) {
        text.insert(0, width - text.size(), '0');
    }
    return text;
}

// The text of a giant from its first digit on.
class GiantTextStream final : public TextStream {
public:
    explicit GiantTextStream(const Giant& giant)
        : window_(giant)
        , negative_(giant.isNegative())
        , isZero_(giant.isZero())
    {
        if (!isZero_) {
            const Integer leading = giant.leadingDigitPower();
            nextPower_ = leading.isNegative() ? Integer(0) : leading;
            lastPower_ = giant.lowestDigitPower();
        }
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
    DigitWindow window_;
    bool negative_;
    bool isZero_;
    bool started_ = false;
    bool finished_ = false;
    // The weight of the next digit, and of the last one when the expansion is finite.
    Integer nextPower_;
    std::optional<Integer> lastPower_;
    std::string pending_;
    std::size_t offset_ = 0;

    // The stream only changes once the digits are there: after an error, the next reading asks for the same ones.
    void produceMore()
    {
        if (isZero_) {
            takeRun("0", true);
            return;
        }
        // Down to the units, then down to the last digit, a run at a time.
        Integer runEnd = nextPower_ - Integer(static_cast<std::uint64_t>(digitsPerRead - 1));
        const bool beforePoint = !nextPower_.isNegative();
        if (beforePoint && runEnd.isNegative()) {
            runEnd = Integer(0);
        }
        if (!beforePoint && lastPower_ && runEnd < *lastPower_) {
            runEnd = *lastPower_;
        }
        const std::int64_t width = (nextPower_ - runEnd).toInt64() + 1;
        std::string run = (negative_ && !started_ ? "-" : "") + paddedDigits(window_.digits(runEnd, width), static_cast<std::size_t>(width));
        Integer powerBelow = runEnd - Integer(1);
        const bool hasFraction = !lastPower_ || lastPower_->isNegative();
        const bool reachesTheUnits = beforePoint && runEnd.isZero();
        if (reachesTheUnits && hasFraction) {
            run += '.';
        }
        const bool reachesTheEnd = reachesTheUnits ? !hasFraction : !beforePoint && lastPower_ && runEnd == *lastPower_;
        takeRun(std::move(run), reachesTheEnd);
        nextPower_ = std::move(powerBelow);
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

Giant::Giant(const Rational& value)
    : Giant(value, Integer(0))
{
}

Giant::Giant(const Rational& coefficient, const Integer& exponent)
{
    if (!coefficient.isZero()) {
        terms_.push_back(canonicalTerm(coefficient, exponent));
    }
}

Giant Giant::powerOfTen(const Integer& exponent) { return Giant(Rational(1), exponent); }

Giant Giant::fromDecimalLiteral(std::string_view text)
{
    const std::size_t marker = text.find_first_of("eE");
    if (marker == std::string_view::npos) {
        return Giant(Rational(text));
    }
    std::string_view exponentText = text.substr(marker + 1);
    std::string_view exponentDigits = exponentText;
    if (!exponentDigits.empty() && (exponentDigits.front() == '+' || exponentDigits.front() == '-')) {
        exponentDigits.remove_prefix(1);
    }
    if (exponentDigits.empty() || !std::all_of(exponentDigits.begin(), exponentDigits.end(), [](char character) { return character >= '0' && character <= '9'; })) {
        throw std::invalid_argument("NewType: invalid number (incomplete exponent): " + Internal::quoted(text));
    }
    return Giant(Rational(text.substr(0, marker)), Integer(exponentText));
}

void Giant::normalize(const Integer& leastSeparation)
{
    std::vector<Term> terms = std::move(terms_);
    for (bool changed = true; changed;) {
        changed = false;
        // Canonical terms, summed on equal exponents: a sum may need its form again.
        std::map<Integer, Rational, std::greater<>> byExponent;
        for (const Term& term : terms) {
            if (term.coefficient.isZero()) {
                continue;
            }
            Term canonical = canonicalTerm(term.coefficient, term.exponent);
            const auto [position, inserted] = byExponent.try_emplace(std::move(canonical.exponent), canonical.coefficient);
            if (!inserted) {
                position->second += canonical.coefficient;
                changed = true;
            }
        }
        terms.clear();
        for (auto& [exponent, coefficient] : byExponent) {
            if (!coefficient.isZero()) {
                terms.push_back({std::move(coefficient), exponent});
            }
        }
        if (changed) {
            continue;
        }
        // Terms that are too close become one.
        const Integer separation = std::max(separationOf(terms), leastSeparation);
        std::vector<Term> separated;
        for (Term& term : terms) {
            if (!separated.empty() && separated.back().exponent - term.exponent <= separation) {
                const std::int64_t gap = (separated.back().exponent - term.exponent).toInt64();
                separated.back() = {separated.back().coefficient * Math::power(Rational(10), gap) + term.coefficient, std::move(term.exponent)};
                changed = true;
            } else {
                separated.push_back(std::move(term));
            }
        }
        terms = std::move(separated);
    }
    terms_ = std::move(terms);
}

bool Giant::hasFiniteExpansion() const
{
    // With L the common multiple of the denominators and E the lowest exponent, the number is S * 10^E / L for the
    // integer S = sum of a (L / m) 10^(e - E): its expansion ends exactly when L divides S.
    Integer commonMultiple(1);
    for (const Term& term : terms_) {
        const Integer denominator = term.coefficient.denominator();
        // The reduced fraction L / d has the denominator d / gcd(L, d).
        commonMultiple = commonMultiple * Rational(commonMultiple, denominator).denominator();
    }
    if (commonMultiple == 1) {
        return true;
    }
    Integer sum;
    const Integer& lowest = terms_.back().exponent;
    for (const Term& term : terms_) {
        const Integer scale = commonMultiple / term.coefficient.denominator();
        sum += term.coefficient.numerator() * scale * powerModulo(Integer(10), term.exponent - lowest, commonMultiple);
    }
    return modulo(sum, commonMultiple).isZero();
}

bool Giant::isInteger() const { return isZero() || (!terms_.back().exponent.isNegative() && hasFiniteExpansion()); }

std::optional<Integer> Giant::exponentIfPowerOfTen() const
{
    if (terms_.size() != 1 || !(terms_.front().coefficient == Rational(1))) {
        return std::nullopt;
    }
    return terms_.front().exponent;
}

std::optional<Rational> Giant::toRationalIfAtMostDigits(std::uint64_t maximumDigits) const
{
    const Integer limit(maximumDigits);
    Rational sum;
    for (const Term& term : terms_) {
        const Integer reach = Math::abs(term.exponent) + Integer(digitCountOf(term.coefficient.numerator()) + digitCountOf(term.coefficient.denominator()));
        if (reach > limit) {
            return std::nullopt;
        }
    }
    for (const Term& term : terms_) {
        sum += term.coefficient * Math::power(Rational(10), term.exponent);
    }
    return sum;
}

Integer Giant::leadingDigitPower() const
{
    if (isZero()) {
        throw std::domain_error("Giant: zero has no first digit");
    }
    // The first digit of the first term has the weight 10^e or 10^(e - 1) below, and a borrow from the terms that
    // follow can only lower it by one.
    const Term& first = terms_.front();
    const std::int64_t digitDifference = digitCountOf(first.coefficient.numerator()) - digitCountOf(first.coefficient.denominator());
    Integer power = first.exponent + Integer(digitDifference);
    DigitWindow window(*this);
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (!window.digits(power, 1).isZero()) {
            return power;
        }
        power -= 1;
    }
    throw std::logic_error("Giant: the first digit was not found");
}

Integer Giant::integerDigitCount() const
{
    if (isZero()) {
        return Integer(1);
    }
    const Integer leading = leadingDigitPower();
    return leading.isNegative() ? Integer(1) : leading + Integer(1);
}

std::optional<Integer> Giant::lowestDigitPower() const
{
    if (isZero() || !hasFiniteExpansion()) {
        return std::nullopt;
    }
    return terms_.back().exponent;
}

int Giant::digitAtPower(const Integer& power) const
{
    if (isZero()) {
        return 0;
    }
    DigitWindow window(*this);
    return static_cast<int>(window.digits(power, 1).toInt64());
}

std::string Giant::digitsFrom(const Integer& highestPower, std::size_t count) const
{
    if (count == 0) {
        return {};
    }
    Internal::requireStringLength(count);
    if (isZero()) {
        return std::string(count, '0');
    }
    DigitWindow window(*this);
    const auto width = static_cast<std::int64_t>(count);
    return paddedDigits(window.digits(highestPower - Integer(width - 1), width), count);
}

std::unique_ptr<TextStream> Giant::openTextStream() const { return std::make_unique<GiantTextStream>(*this); }

void Giant::writeDecimalText(std::ostream& destination) const
{
    const std::unique_ptr<TextStream> stream = openTextStream();
    copyTextStream(*stream, destination);
}

std::string Giant::toString(std::size_t maximumLength) const
{
    if (isZero()) {
        return "0";
    }
    const std::optional<Integer> lowest = lowestDigitPower();
    if (!lowest) {
        throw std::length_error("Giant: the number has infinitely many digits; read it through openTextStream()");
    }
    Integer length = integerDigitCount() + Integer(isNegative() ? 1 : 0);
    if (lowest->isNegative()) {
        length += Integer(1) - *lowest;
    }
    if (length > Integer(static_cast<std::uint64_t>(maximumLength))) {
        throw std::length_error("Giant: the text of this number has " + Internal::countText(length) + " characters; read it through openTextStream()");
    }
    const std::unique_ptr<TextStream> stream = openTextStream();
    return readTextStreamPrefix(*stream, static_cast<std::size_t>(length.toUint64()));
}

std::string Giant::preview(std::size_t edgeDigits) const
{
    if (isZero()) {
        return "0";
    }
    const auto window = std::make_shared<DigitWindow>(*this);
    const auto digitsFromPower = [window](const Integer& highestPower, std::size_t count) {
        const auto width = static_cast<std::int64_t>(count);
        return paddedDigits(window->digits(highestPower - Integer(width - 1), width), count);
    };
    return Internal::previewText({isNegative(), leadingDigitPower(), lowestDigitPower(), digitsFromPower}, edgeDigits);
}

std::string Giant::toExactString() const
{
    if (isZero()) {
        return "0";
    }
    std::string text;
    for (const Term& term : terms_) {
        const Rational size = Math::abs(term.coefficient);
        const bool isNegative = term.coefficient.isNegative();
        text += text.empty() ? (isNegative ? "-" : "") : (isNegative ? " - " : " + ");
        const std::string power = term.exponent.isZero() ? std::string() : "10^" + term.exponent.toString();
        if (power.empty()) {
            text += size.toString();
        } else {
            text += size == Rational(1) ? power : size.toString() + "*" + power;
        }
    }
    return text;
}

Giant Giant::operator-() const
{
    Giant result = *this;
    for (Term& term : result.terms_) {
        term.coefficient = -term.coefficient;
    }
    return result;
}

Giant operator+(const Giant& left, const Giant& right)
{
    if (left.isZero()) {
        return right;
    }
    if (right.isZero()) {
        return left;
    }
    Giant sum;
    sum.terms_.reserve(left.terms_.size() + right.terms_.size());
    sum.terms_ = left.terms_;
    sum.terms_.insert(sum.terms_.end(), right.terms_.begin(), right.terms_.end());
    sum.normalize();
    return sum;
}

Giant operator-(const Giant& left, const Giant& right) { return left + -right; }

Giant operator*(const Giant& left, const Giant& right)
{
    if (left.isZero() || right.isZero()) {
        return {};
    }
    if (left.terms_.size() > Giant::maximumTerms / right.terms_.size()) {
        throw std::length_error("Giant: the product has too many terms");
    }
    Giant product;
    product.terms_.reserve(left.terms_.size() * right.terms_.size());
    for (const Giant::Term& leftTerm : left.terms_) {
        for (const Giant::Term& rightTerm : right.terms_) {
            product.terms_.push_back({leftTerm.coefficient * rightTerm.coefficient, leftTerm.exponent + rightTerm.exponent});
        }
    }
    product.normalize();
    return product;
}

Giant Giant::dividedBy(const Giant& divisor) const
{
    if (divisor.isZero()) {
        throw DivisionByZero("Giant: division by zero");
    }
    // The terms of the divisor that what remains of the dividend may not tell apart count as one.
    const Integer margin = Integer(4) * (separationOf(terms_) + separationOf(divisor.terms_));
    Giant grouped = divisor;
    grouped.normalize(margin);
    const Term& first = grouped.terms_.front();
    if (grouped.terms_.size() == 1) {
        return *this * Giant(first.coefficient.reciprocal(), -first.exponent);
    }
    if (isZero()) {
        return {};
    }
    // The long division ends when the quotient is a sum of powers of ten too, at a term which times the last one of
    // the divisor gives the last one of the dividend.
    const Integer lowestPower = terms_.back().exponent - grouped.terms_.back().exponent - margin;
    Giant quotient;
    Giant rest = *this;
    while (!rest.isZero()) {
        const Term& next = rest.terms_.front();
        const Giant step(next.coefficient / first.coefficient, next.exponent - first.exponent);
        if (step.leadingDigitPower() < lowestPower || quotient.terms_.size() * grouped.terms_.size() >= maximumTerms) {
            throw std::invalid_argument("Giant: the quotient is not a sum of a few powers of ten");
        }
        quotient.terms_.push_back(step.terms_.front());
        rest = rest - grouped * step;
    }
    quotient.normalize();
    return quotient;
}

Giant Giant::remainder(const Giant& divisor) const
{
    if (divisor.terms_.size() <= 1) {
        return *this - divisor * Math::trunc(dividedBy(divisor));
    }
    const Giant size = Math::abs(divisor);
    const Term& first = size.terms_.front();
    Giant rest = Math::abs(*this);
    for (std::size_t steps = 0; compare(Math::abs(rest), size) >= 0; ++steps) {
        if (steps * size.terms_.size() >= maximumTerms) {
            throw std::length_error("Giant: the quotient of this remainder has too many terms");
        }
        const Term& next = rest.terms_.front();
        const Giant quotient = Math::trunc(Giant(next.coefficient / first.coefficient, next.exponent - first.exponent));
        rest = rest - size * (quotient.isZero() ? Giant(Rational(rest.signum())) : quotient);
    }
    if (rest.isNegative()) {
        rest = rest + size;
    }
    return isNegative() ? -rest : rest;
}

int Giant::compare(const Giant& left, const Giant& right) { return (left - right).signum(); }

Giant Giant::roundedAt(const Integer& power, RoundingMode mode) const
{
    return (*this * powerOfTen(-power)).rounded(mode) * powerOfTen(power);
}

Giant Giant::rounded(RoundingMode mode) const
{
    if (isZero()) {
        return *this;
    }
    const bool negative = isNegative();
    const RoundingMode modeOfMagnitude = negative ? Internal::mirrored(mode) : mode;
    DigitWindow window(*this);
    DigitWindow::IntegerPart part = window.integerPart();
    // |G| = base + fraction + rest, with an integer base, 0 <= fraction < 1 and a rest far below the point.
    Giant base;
    base.terms_ = std::move(part.terms);
    base.terms_.push_back({-part.fraction, Integer(0)});
    base.normalize();

    Giant magnitude = base;
    const Giant one(Rational(1));
    if (part.fraction.isZero() && part.signOfTheRest == 0) {
        // Already an integer.
    } else if (part.fraction.isZero() && part.signOfTheRest < 0) {
        // Just below the base: between base - 1 and base, past the middle.
        if (modeOfMagnitude == RoundingMode::TowardZero || modeOfMagnitude == RoundingMode::Floor) {
            magnitude = base - one;
        }
    } else {
        // Between base and base + 1.
        const int againstHalf = part.fraction.compare(Rational(Integer(1), Integer(2)));
        const int side = againstHalf != 0 ? againstHalf : part.signOfTheRest;
        bool up = false;
        switch (modeOfMagnitude) {
        case RoundingMode::TowardZero:
        case RoundingMode::Floor:
            break;
        case RoundingMode::AwayFromZero:
        case RoundingMode::Ceiling:
            up = true;
            break;
        case RoundingMode::HalfAwayFromZero:
            up = side >= 0;
            break;
        case RoundingMode::HalfTowardZero:
            up = side > 0;
            break;
        case RoundingMode::HalfEven:
            up = side > 0 || (side == 0 && base.digitAtPower(Integer(0)) % 2 != 0);
            break;
        }
        if (up) {
            magnitude = base + one;
        }
    }
    return negative ? -magnitude : magnitude;
}

Giant::operator Integer() const
{
    constexpr std::uint64_t mostDigits = Internal::maximumDecimalExponent;
    if (const std::optional<Rational> whole = Math::trunc(*this).toRationalIfAtMostDigits(mostDigits)) {
        return whole->numerator();
    }
    throw std::length_error("Giant: the integer has too many digits to be stored");
}

}
