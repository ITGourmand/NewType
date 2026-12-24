#include "NewType/FixedPointFunctions.hpp"

#include "NewType/Constants.hpp"
#include "NewType/Immortal.hpp"
#include "NewType/ValueArithmetic.hpp"

#include <array>
#include <atomic>
#include <cmath>
#include <limits>

namespace NewType::Internal {

namespace {

// The digits that the places can hold, one at least: with fewer than those asked for, the radius of a result tells it.
constexpr std::int64_t withinReach(std::int64_t digits) noexcept { return std::clamp<std::int64_t>(digits, 1, mostDigitsInFixedPoint); }

const Value& one()
{
    static const Immortal value{integerValue(1)};
    return *value;
}

// A constant to as many places as each thread asked for.
class KnownConstant {
public:
    explicit KnownConstant(Ball (*compute)(std::int64_t digits)) noexcept
        : compute_(compute)
    {
    }
    [[nodiscard]] FixedPoint to(std::size_t places)
    {
        if (known_.places() < places) {
            constexpr std::int64_t moreDigits = 6;
            known_ = FixedPoint::of(compute_(static_cast<std::int64_t>(places) * digitsPerLimb + moreDigits).mid().magnitude(), 0, places);
            known_.addUncertainty(1);
        }
        return known_.cutTo(places);
    }

private:
    Ball (*compute_)(std::int64_t digits);
    FixedPoint known_;
};

FixedPoint logarithmOfTen(std::size_t places)
{
    thread_local KnownConstant known([](std::int64_t digits) { return logarithmOfInteger(10, digits); });
    return known.to(places);
}

FixedPoint quarterTurn(std::size_t places)
{
    thread_local KnownConstant known([](std::int64_t digits) { return Ball::multiply(piBall(digits), Ball(Value::parse("0.5")), digits); });
    return known.to(places);
}

// x, x^2, ..., x^count.
class Powers {
public:
    static constexpr std::size_t mostPowers = 16;

    Powers(const FixedPoint& base, std::size_t count) noexcept
        : count_(count)
    {
        powers_[0] = base;
        for (std::size_t exponent = 2; exponent <= count; ++exponent) {
            powers_[exponent - 1] = exponent % 2 == 0 ? (*this)[exponent / 2].squared() : (*this)[exponent - 1] * base;
        }
    }
    [[nodiscard]] std::size_t count() const noexcept { return count_; }
    [[nodiscard]] std::size_t places() const noexcept { return powers_[0].places(); }
    [[nodiscard]] const FixedPoint& operator[](std::size_t exponent) const noexcept { return powers_[exponent - 1]; }

private:
    std::size_t count_;
    std::array<FixedPoint, mostPowers> powers_;
};

static_assert(Powers::mostPowers <= FixedPointSum::mostTerms);

// The series below are read by rows: the powers x^0 ... x^(n - 1) times integers, then times x^n. Alternating ones have
// an even n and x at most 1/2, so that a sum that starts at an even power is positive.
enum class Signs {
    Positive,
    Alternating,
};

void addTerm(FixedPointSum& sum, const Powers& powers, std::size_t exponent, Limb factor, bool isNegative) noexcept
{
    if (exponent == 0) {
        isNegative ? sum.subtract(factor) : sum.add(factor);
    } else {
        isNegative ? sum.subtract(powers[exponent], factor) : sum.add(powers[exponent], factor);
    }
}

// The sum of the terms k from 0 to termCount - 1 of (+-x)^k / (ratio(1) ratio(2) ... ratio(k)).
template <class RatioOf>
FixedPoint sumOfProducts(const Powers& powers, std::size_t termCount, Signs signs, RatioOf ratioOf) noexcept
{
    const std::size_t rowLength = powers.count();
    const bool isAlternating = signs == Signs::Alternating;
    FixedPoint sum(powers.places(), 0);
    // The sum is that of the terms from k on, times ratio(k + 1) ... ratio(l): the factor of the term k. It is divided by
    // this factor before it outgrows a limb.
    Limb factor = 1;
    for (std::size_t row = (termCount - 1) / rowLength + 1; row-- > 0;) {
        const std::size_t firstTerm = row * rowLength;
        if (firstTerm + rowLength < termCount) {
            sum = sum * powers[rowLength];
        }
        FixedPointSum columns(sum);
        for (std::size_t term = std::min(termCount, firstTerm + rowLength); term-- > firstTerm;) {
            addTerm(columns, powers, term - firstTerm, factor, isAlternating && term % 2 != 0);
            if (term == 0) {
                break;
            }
            const Limb ratio = ratioOf(static_cast<Limb>(term));
            if (isAlternating && term % 2 != 0) {
                factor *= ratio;
                continue;
            }
            const Limb ratios = isAlternating ? ratio * ratioOf(static_cast<Limb>(term - 1)) : ratio;
            if (factor > FixedPointSum::largestFactor / ratios) {
                columns = FixedPointSum(columns.value() / factor);
                factor = 1;
            }
            factor *= ratio;
        }
        sum = columns.value();
    }
    return sum / factor;
}

// The sum of the terms k from 0 to termCount - 1 of (+-x)^k / (step k + 1).
FixedPoint sumOfReciprocals(const Powers& powers, std::size_t termCount, Signs signs, Limb step) noexcept
{
    const std::size_t rowLength = powers.count();
    FixedPoint sum(powers.places(), 0);
    for (std::size_t row = (termCount - 1) / rowLength + 1; row-- > 0;) {
        const std::size_t firstTerm = row * rowLength;
        const std::size_t endOfTerms = std::min(termCount, firstTerm + rowLength);
        Limb denominator = 1;
        for (std::size_t term = firstTerm; term < endOfTerms; ++term) {
            denominator *= step * static_cast<Limb>(term) + 1;
        }
        FixedPointSum columns(FixedPoint(powers.places(), 0));
        for (std::size_t term = firstTerm; term < endOfTerms; ++term) {
            addTerm(columns, powers, term - firstTerm, denominator / (step * static_cast<Limb>(term) + 1), signs == Signs::Alternating && term % 2 != 0);
        }
        const FixedPoint rowSum = columns.value() / denominator;
        sum = endOfTerms == termCount ? rowSum : sum * powers[rowLength] + rowSum;
    }
    return sum;
}

// The same series, as many terms as its places need, for x < 10^-(9 step).
FixedPoint reciprocalSeriesOf(const FixedPoint& argument, Signs signs, Limb step) noexcept
{
    const double digitsPerTerm = -std::log10(argument.above());
    const auto digits = static_cast<double>(argument.places() * digitsPerLimb);
    const std::size_t termCount = static_cast<std::size_t>(digits / digitsPerTerm) + 2;
    // The denominators are below a thousand: the product of six of them, in a row, is below 10^18.
    static_assert(FixedPoint::mostPlaces * digitsPerLimb / mostZerosOfAnArgument + 5 < 1000);
    assert(step * termCount < 1000);
    const std::size_t rowLength = termCount <= 4 ? 2 : (termCount <= 16 ? 4 : 6);
    FixedPoint sum = sumOfReciprocals(Powers(argument, rowLength), termCount, signs, step);
    sum.addUncertainty(1);
    return sum;
}

// How a series is summed: its argument is halved, which takes products to undo but leaves fewer terms, and the powers up
// to rowLength are computed once.
struct SeriesPlan {
    int halvings;
    std::size_t termCount;
    std::size_t rowLength;
};

// The time of a product, of a square, of a term and of a row, in nanoseconds about.
double costOfProduct(double limbs) { return 4 + 3 * limbs + 0.3 * limbs * limbs; }
double costOfSquare(double limbs) { return 4 + 3 * limbs + 0.16 * limbs * limbs; }
double costOfTerm(double limbs) { return 0.7 * limbs; }
double costOfRow(double limbs) { return 4 * limbs; }

constexpr double digitsPerHalving = 0.30102999566398120;

// The cheapest plan for a series in x^step, x being at most largestArgument before it is halved, whose terms are
// x^(step k) / (ratio(1) ... ratio(k)). A square undoes a halving.
template <class RatioOf>
SeriesPlan cheapestPlan(std::size_t places, double largestArgument, int step, int fewestHalvings, RatioOf ratioOf) noexcept
{
    const auto limbs = static_cast<double>(places + 1);
    // The first term left out is below a tenth of the last place.
    const double digits = static_cast<double>(places * digitsPerLimb) + 1;
    const auto digitsOfRatio = [&](std::size_t term) { return std::log10(static_cast<double>(ratioOf(static_cast<Limb>(term)))); };
    SeriesPlan best{};
    double lowestCost = std::numeric_limits<double>::infinity();
    std::size_t termCount = 0;
    double digitsOfDenominator = 0;
    constexpr int mostHalvings = 59;
    for (int halvings = fewestHalvings; halvings <= mostHalvings; ++halvings) {
        const double costToUndo = halvings * costOfSquare(limbs);
        if (costToUndo > lowestCost) {
            break;
        }
        const double digitsPerTerm = step * (halvings * digitsPerHalving - std::log10(largestArgument));
        while (static_cast<double>(termCount) * digitsPerTerm + digitsOfDenominator < digits) {
            digitsOfDenominator += digitsOfRatio(++termCount);
        }
        while (static_cast<double>(termCount - 1) * digitsPerTerm + digitsOfDenominator - digitsOfRatio(termCount) >= digits) {
            digitsOfDenominator -= digitsOfRatio(termCount--);
        }
        for (std::size_t rowLength = 2; rowLength <= Powers::mostPowers; rowLength += 2) {
            const auto rows = static_cast<double>((termCount - 1) / rowLength + 1);
            const auto evenPowers = static_cast<double>(rowLength / 2);
            const double cost = costToUndo + evenPowers * costOfSquare(limbs) + (evenPowers + rows - 2) * costOfProduct(limbs) + static_cast<double>(termCount) * costOfTerm(limbs) + rows * costOfRow(limbs);
            if (cost < lowestCost) {
                lowestCost = cost;
                best = {halvings, termCount, rowLength};
            }
        }
    }
    return best;
}

// The plans already made, for each number of places.
class KnownPlans {
public:
    template <class Make>
    [[nodiscard]] SeriesPlan at(std::size_t places, Make make) noexcept
    {
        std::atomic<std::uint32_t>& known = packed_[places];
        std::uint32_t plan = known.load(std::memory_order_relaxed);
        if (plan == 0) {
            const SeriesPlan made = make();
            plan = static_cast<std::uint32_t>(made.halvings) | static_cast<std::uint32_t>(made.rowLength) << 8 | static_cast<std::uint32_t>(made.termCount) << 16;
            known.store(plan, std::memory_order_relaxed);
        }
        return {static_cast<int>(plan & 0xff), plan >> 16, (plan >> 8) & 0xff};
    }

private:
    std::array<std::atomic<std::uint32_t>, FixedPoint::mostPlaces + 1> packed_{};
};

// The ratios of the terms of exp(x), of sin(x) / x and of (1 - cos(x)) / (x^2 / 2), the last two in x^2.
constexpr auto exponentialRatio = [](Limb term) { return term; };
constexpr auto sineRatio = [](Limb term) { return 2 * term * (2 * term + 1); };
constexpr auto versineRatio = [](Limb term) { return (2 * term + 1) * (2 * term + 2); };

// The reduced arguments are below these numbers.
constexpr double largestExponentialArgument = 2.4;
constexpr double largestReducedAngle = 0.9;

SeriesPlan exponentialPlan(std::size_t places) noexcept
{
    static KnownPlans plans;
    return plans.at(places, [&] { return cheapestPlan(places, largestExponentialArgument, 1, 3, exponentialRatio); });
}

SeriesPlan versinePlan(std::size_t places) noexcept
{
    static KnownPlans plans;
    return plans.at(places, [&] { return cheapestPlan(places, largestReducedAngle, 2, 1, versineRatio); });
}

// The fewest places that leave `digits` digits after the point beside those that the halvings lose.
std::size_t placesFor(std::int64_t digits, SeriesPlan (*planAt)(std::size_t places) noexcept, int bitsLostByHalving) noexcept
{
    constexpr std::int64_t fewestPlaces = 2;
    auto places = static_cast<std::size_t>(std::max(fewestPlaces, (digits + digitsPerLimb - 1) / digitsPerLimb));
    while (static_cast<double>(places * digitsPerLimb) < static_cast<double>(digits) + bitsLostByHalving * planAt(places).halvings * digitsPerHalving + std::log10(static_cast<double>(places)) + 1) {
        ++places;
    }
    // The reductions take one more.
    assert(places < FixedPoint::mostPlaces);
    return places;
}

std::size_t placesForExponential(std::int64_t digits) noexcept { return placesFor(digits, exponentialPlan, 1); }
std::size_t placesForVersine(std::int64_t digits) noexcept { return placesFor(digits, versinePlan, 2); }

FixedPoint exponentialOf(const FixedPoint& argument) noexcept
{
    const SeriesPlan plan = exponentialPlan(argument.places());
    FixedPoint power = sumOfProducts(Powers(argument.halved(plan.halvings), plan.rowLength), plan.termCount, Signs::Positive, exponentialRatio);
    power.addUncertainty(1);
    for (int squaring = 0; squaring < plan.halvings; ++squaring) {
        power = power.squared();
    }
    return power;
}

struct FixedSineAndCosine {
    FixedPoint sine;
    FixedPoint cosine;
};

struct SineSeries {
    FixedPoint sineOverAngle;
    FixedPoint versine; // 1 - cos(a), which keeps its digits when the angle is small
};

// sin(a) / a = 1 - a^2 / (2 3) + ..., (1 - cos(a)) / (a^2 / 2) = 1 - a^2 / (3 4) + ..., and the same with positive signs for
// sinh(a) and cosh(a) - 1.
SineSeries sineSeriesOf(const FixedPoint& angle, std::size_t termCount, std::size_t rowLength, Signs signs) noexcept
{
    const Powers powers(angle.squared(), rowLength);
    SineSeries series{sumOfProducts(powers, termCount, signs, sineRatio), sumOfProducts(powers, termCount, signs, versineRatio)};
    series.sineOverAngle.addUncertainty(1);
    series.versine.addUncertainty(1);
    series.versine = (series.versine * powers[1]).halved(1);
    return series;
}

// An angle with more zeros after the point needs no halving: its series are short.
constexpr int mostZerosOfAHalvedAngle = 7;

int zerosAfterPointOf(const FixedPoint& angle) noexcept { return angle.whole() != 0 ? 0 : digitsPerLimb - (angle.fraction() == 0 ? 0 : digitCount(angle.fraction())); }

// The digits that sineAndCosineOf loses on the sine of an angle.
std::int64_t digitsLostOnSineOf(const FixedPoint& angle) noexcept
{
    const int zeros = zerosAfterPointOf(angle);
    return zeros > mostZerosOfAHalvedAngle ? 0 : zeros;
}

// For an angle from 0 to 0.9.
FixedSineAndCosine sineAndCosineOf(const FixedPoint& angle) noexcept
{
    const FixedPoint unit(angle.places(), 1);
    if (zerosAfterPointOf(angle) > mostZerosOfAHalvedAngle) {
        const SineSeries series = sineSeriesOf(angle, angle.places() + 2, 2, Signs::Alternating);
        return {series.sineOverAngle * angle, unit - series.versine};
    }
    const SeriesPlan plan = versinePlan(angle.places());
    const Powers powers(angle.halved(plan.halvings).squared(), plan.rowLength);
    FixedPoint versine = sumOfProducts(powers, plan.termCount, Signs::Alternating, versineRatio);
    versine.addUncertainty(1);
    versine = (versine * powers[1]).halved(1);
    // With v = 1 - cos(a): sin(a)^2 = v (2 - v) and 1 - cos(2a) = 2 sin(a)^2.
    const auto squaredSine = [&] { return versine + versine - versine.squared(); };
    for (int doubling = 0; doubling < plan.halvings; ++doubling) {
        const FixedPoint half = squaredSine();
        versine = half + half;
    }
    return {squaredSine().squareRoot(), unit - versine};
}

// The multiple of a constant nearest to a number, or the last one below it.
struct Reduction {
    Limb count;
    FixedPoint rest;
    bool isRestNegative;
};

// size = count quarter turns + rest, |rest| < 0.9.
Reduction reducedByQuarterTurns(const Magnitude& angle, std::size_t places)
{
    const FixedPoint size = FixedPoint::of(angle, 0, places + 1);
    // 2 / pi * 2^64.
    constexpr std::uint64_t turnsPerUnit = 11'743'562'013'128'004'905U;
    const Uint128 turns = static_cast<Uint128>(size.whole()) * turnsPerUnit + static_cast<std::uint64_t>(static_cast<double>(size.fraction()) * (0.6366 * 18.446744073709551));
    const auto count = static_cast<Limb>((turns + (Uint128{1} << 63)) >> 64);
    if (count == 0) {
        return {0, size.cutTo(places), false};
    }
    const FixedPoint multiple = quarterTurn(places + 1) * count;
    const bool isRestNegative = size < multiple;
    return {count, (isRestNegative ? multiple - size : size - multiple).cutTo(places), isRestNegative};
}

// size = count ln(10) + rest, 0 <= rest < ln(10), or with a count one higher and a negative rest.
Reduction reducedByPowersOfTen(const Magnitude& exponent, bool wantsNegativeRest, std::size_t places)
{
    const FixedPoint size = FixedPoint::of(exponent, 0, places + 1);
    // 2^64 / ln(10), cut: the count is never too high.
    constexpr std::uint64_t powersPerUnit = 8'011'319'160'293'570'762U;
    auto count = static_cast<Limb>(static_cast<Uint128>(size.whole()) * powersPerUnit >> 64);
    if (count == 0 && size.whole() < 2 && !wantsNegativeRest) {
        return {0, size.cutTo(places), false};
    }
    const FixedPoint unit = logarithmOfTen(places + 1);
    FixedPoint next = unit * (count + 1);
    while (next < size) {
        next = next + unit;
        ++count;
    }
    if (wantsNegativeRest) {
        return {count + 1, (next - size).cutTo(places), true};
    }
    // size - count ln(10) = ln(10) - (next - size).
    return {count, (unit - (next - size)).cutTo(places), false};
}

// ln(1 + excess), a number of size at most 10^-10.
Ball logarithmNearOne(const Value& excess, std::int64_t digits)
{
    const FixedPoint size = FixedPoint::of(excess.magnitude(), 0, static_cast<std::size_t>(digits / digitsPerLimb) + 2);
    const FixedPoint ratio = reciprocalSeriesOf(size, excess.isNegative() ? Signs::Positive : Signs::Alternating, 1);
    return Ball::multiply(Ball(excess), ratio.toBall(0, digits, false), digits + 2);
}

// sin and cos, or sinh and cosh, of a number that starts with more than mostZerosOfAnArgument zeros.
SineAndCosine sineAndCosineOfSmall(const Value& argument, std::int64_t digits, Signs signs)
{
    const FixedPoint size = FixedPoint::of(argument.magnitude(), 0, static_cast<std::size_t>(digits / digitsPerLimb) + 2);
    const SineSeries series = sineSeriesOf(size, size.places() + 1, 2, signs);
    const FixedPoint unit(size.places(), 1);
    return {
        Ball::multiply(Ball(argument), series.sineOverAngle.toBall(0, digits, false), digits + 2),
        (signs == Signs::Alternating ? unit - series.versine : unit + series.versine).toBall(0, digits, false),
    };
}

// base^exponent, exponent >= 1.
FixedPoint powerOf(const FixedPoint& base, std::uint64_t exponent) noexcept
{
    if (exponent == 1) {
        return base;
    }
    const FixedPoint half = powerOf(base, exponent / 2);
    return exponent % 2 == 0 ? half.squared() : half.squared() * base;
}

// The digits that Newton's method doubles to give `digits` digits of a root.
constexpr std::int64_t digitsToDouble(std::int64_t digits, std::uint64_t degree) noexcept { return digits / 2 + (degree <= 3 ? 1 : 2); }

// m^(-1 / degree) to about `digits` digits, by Newton's method from those of a double, 1 / 10^degree <= m < 1.
FixedPoint inverseRootOf(const FixedPoint& radicand, std::uint64_t degree, std::int64_t digits) noexcept
{
    constexpr std::int64_t digitsOfADouble = 15;
    const std::size_t places = std::min(radicand.places(), static_cast<std::size_t>(digits / digitsPerLimb) + 2);
    if (digits <= digitsOfADouble) {
        const double root = degree == 2 ? 1 / std::sqrt(radicand.approximation()) : std::pow(radicand.approximation(), -1 / static_cast<double>(degree));
        const double whole = std::floor(root);
        return {places, static_cast<Limb>(whole), static_cast<Limb>((root - whole) * 1e18)};
    }
    // r (1 + (1 - m r^n) / n)
    const FixedPoint estimate = inverseRootOf(radicand, degree, digitsToDouble(digits, degree)).digitsTo(places);
    const FixedPoint unit(places, 1);
    const FixedPoint product = powerOf(estimate, degree) * radicand.digitsTo(places);
    const bool isTooHigh = unit < product;
    const FixedPoint correction = (isTooHigh ? product - unit : unit - product) * estimate / static_cast<Limb>(degree);
    return isTooHigh ? estimate - correction : estimate + correction;
}

// A number just below the one that a double gives within 10^-14, with seventeen digits after the point.
FixedPoint justBelow(double estimate, std::size_t places) noexcept
{
    constexpr double scale = 1e17;
    constexpr std::int64_t margin = 2'500;
    const auto scaled = static_cast<Limb>(std::max<std::int64_t>(0, std::llround(estimate * scale) - margin));
    constexpr Limb unit = limbBase / 10;
    return {places, scaled / unit, scaled % unit * 10};
}

}

Ball exponentialInFixedPoint(const Value& argument, std::int64_t digits)
{
    digits = withinReach(digits);
    const Reduction reduction = reducedByPowersOfTen(argument.magnitude(), argument.isNegative(), placesForExponential(digits));
    const auto tens = static_cast<std::int64_t>(reduction.count);
    return exponentialOf(reduction.rest).toBall(argument.isNegative() ? -tens : tens, digits, false);
}

Ball logarithmInFixedPoint(const Value& argument, std::int64_t digits)
{
    digits = withinReach(digits);
    const LeadingDigits leading = leadingDigitsOf(argument);
    std::int64_t zeros = 0;
    if ((leading.exponent == 0 && leading.mantissa < 2) || (leading.exponent == -1 && leading.mantissa > 5)) {
        const Value excess = argument - one();
        if (excess.isZero()) {
            return {};
        }
        zeros = std::max<std::int64_t>(0, -excess.leadingDigitExponent());
        if (zeros > mostZerosOfAnArgument) {
            return logarithmNearOne(excess, digits);
        }
    }
    // argument = m 10^tens with m from 1/10 to 1, and e^y m = 1 - d with d below 10^-13: ln(m) = -y - d - d^2/2 - ...
    const std::size_t places = placesForExponential(digits + zeros + 1);
    const std::int64_t tens = leading.exponent + 1;
    const FixedPoint mantissa = FixedPoint::of(argument.magnitude(), -tens, places);
    const FixedPoint exponent = justBelow(2.302585092994046 - std::log(leading.mantissa), places);
    const FixedPoint deficit = FixedPoint(places, 1) - exponentialOf(exponent) * mantissa;
    const FixedPoint rest = exponent + deficit * reciprocalSeriesOf(deficit, Signs::Positive, 1);
    if (tens == 0) {
        return rest.toBall(0, digits, true);
    }
    const FixedPoint multiple = (logarithmOfTen(places + 1) * static_cast<Limb>(tens < 0 ? -tens : tens)).cutTo(places);
    return tens < 0 ? (multiple + rest).toBall(0, digits, true) : (multiple - rest).toBall(0, digits, false);
}

SineAndCosine sineAndCosineInFixedPoint(const Value& angle, std::int64_t digits)
{
    digits = withinReach(digits);
    const std::int64_t zeros = std::max<std::int64_t>(0, -angle.leadingDigitExponent());
    if (zeros > mostZerosOfAnArgument) {
        return sineAndCosineOfSmall(angle, digits, Signs::Alternating);
    }
    Reduction reduction = reducedByQuarterTurns(angle.magnitude(), placesForVersine(digits + 2 * zeros));
    // An angle close to a whole number of quarter turns leaves a rest with more zeros.
    if (const std::size_t places = placesForVersine(digits + 2 * digitsLostOnSineOf(reduction.rest)); places > reduction.rest.places()) {
        reduction = reducedByQuarterTurns(angle.magnitude(), places);
    }
    const FixedSineAndCosine values = sineAndCosineOf(reduction.rest);
    // |angle| is `quadrant` quarter turns and the rest.
    const std::uint64_t quadrant = reduction.count % 4;
    const bool isSineOfRest = quadrant % 2 == 0;
    const bool isSineNegative = ((quadrant >= 2) != (isSineOfRest && reduction.isRestNegative)) != angle.isNegative();
    const bool isCosineNegative = (quadrant == 1 || quadrant == 2) != (!isSineOfRest && reduction.isRestNegative);
    return {
        (isSineOfRest ? values.sine : values.cosine).toBall(0, digits, isSineNegative),
        (isSineOfRest ? values.cosine : values.sine).toBall(0, digits, isCosineNegative),
    };
}

SineAndCosine hyperbolicSineAndCosineOfSmall(const Value& argument, std::int64_t digits) { return sineAndCosineOfSmall(argument, withinReach(digits), Signs::Positive); }

Ball rootInFixedPoint(const Value& radicand, std::uint64_t degree, std::int64_t digits)
{
    digits = withinReach(digits);
    // radicand = m 10^(degree scale) with m from 1 / 10^degree to 1.
    const auto power = static_cast<std::int64_t>(degree);
    const std::int64_t scale = floorDiv(radicand.leadingDigitExponent(), power) + 1;
    const std::size_t places = static_cast<std::size_t>((digits + power) / digitsPerLimb) + 1;
    const FixedPoint reduced = FixedPoint::of(radicand.magnitude(), -power * scale, std::max<std::size_t>(places, 2));
    // With r = m^(-1/n) to half of the digits, y = m r^(n - 1) is corrected once: y + (m - y^n) r^(n - 1) / n.
    const FixedPoint weight = powerOf(inverseRootOf(reduced, degree, digitsToDouble(digits, degree)).digitsTo(reduced.places()), degree - 1);
    const FixedPoint estimate = reduced * weight;
    const FixedPoint product = powerOf(estimate, degree);
    const bool isTooHigh = reduced < product;
    const FixedPoint correction = (isTooHigh ? product - reduced : reduced - product) * weight / static_cast<Limb>(degree);
    FixedPoint root = (isTooHigh ? estimate - correction : estimate + correction).digitsTo(reduced.places());
    // The proof: y is within |m - y^n| / (n z^(n - 1)) of the root, z being the smaller of the two, which share ten digits
    // at least.
    const double distance = powerOf(root, degree).unitsFrom(reduced);
    root.addUncertainty(distance / static_cast<double>(degree) * std::pow(root.above() * 0.999, -static_cast<double>(degree - 1)) + 1);
    return root.toBall(scale, digits, false);
}

Ball arctangentInFixedPoint(const Value& argument, std::int64_t digits)
{
    digits = withinReach(digits);
    const LeadingDigits leading = leadingDigitsOf(argument);
    const std::int64_t zeros = std::max<std::int64_t>(0, -leading.exponent);
    if (zeros > mostZerosOfAnArgument) {
        const FixedPoint size = FixedPoint::of(argument.magnitude(), 0, static_cast<std::size_t>(digits / digitsPerLimb) + 2);
        const FixedPoint ratio = reciprocalSeriesOf(size.squared(), Signs::Alternating, 2);
        return Ball::multiply(Ball(argument), ratio.toBall(0, digits, false), digits + 2);
    }
    // The angle of a right triangle, its sides being divided by 10^scale, or its other angle when the argument is above 1:
    // the smaller one. Turned by an angle y close to it, the triangle has an angle whose tangent is below 10^-13.
    const std::int64_t scale = std::max<std::int64_t>(0, leading.exponent + 1);
    const bool isAboveOne = scale > 0;
    const std::size_t places = placesForVersine(digits + 2 * zeros + std::min<std::int64_t>(scale, mostZerosOfAHalvedAngle + 1) + 2);
    const FixedPoint opposite = FixedPoint::of(argument.magnitude(), -scale, places);
    const FixedPoint adjacent = isAboveOne ? FixedPoint::of(one().magnitude(), -scale, places) : FixedPoint(places, 1);
    const FixedPoint& longer = isAboveOne ? opposite : adjacent;
    const FixedPoint& shorter = isAboveOne ? adjacent : opposite;
    const FixedPoint angle = justBelow(std::atan2(shorter.approximation(), longer.approximation()), places);
    const FixedSineAndCosine turn = sineAndCosineOf(angle);
    const FixedPoint tangent = (shorter * turn.cosine - longer * turn.sine) / (longer * turn.cosine + shorter * turn.sine);
    const FixedPoint whole = angle + tangent * reciprocalSeriesOf(tangent.squared(), Signs::Alternating, 2);
    return (isAboveOne ? quarterTurn(places) - whole : whole).toBall(0, digits, false);
}

}
