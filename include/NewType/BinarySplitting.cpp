#include "NewType/BinarySplitting.hpp"

#include "NewType/Immortal.hpp"
#include "NewType/ValueArithmetic.hpp"

#include <algorithm>
#include <cmath>

namespace NewType::Internal {

namespace {

// The halves of a series with fewer terms than this are summed one after the other.
constexpr std::int64_t termsWorthATask = 2000;

const Value& one()
{
    static const Immortal value{integerValue(1)};
    return *value;
}

bool isOne(const Value& value) { return value.magnitude().isIntegerBelowLimbBase() && value.magnitude().integerBelowLimbBase() == 1 && !value.isNegative(); }

Value product(const Value& left, const Value& right)
{
    if (isOne(left)) {
        return right;
    }
    return isOne(right) ? left : left * right;
}

// Without its p when nothing follows these terms.
SeriesSum partOfSeries(std::int64_t first, std::int64_t last, bool isFollowed, const FunctionReference<SeriesFactors(std::int64_t)>& factorsOf)
{
    if (last - first == 1) {
        SeriesFactors factors = factorsOf(first);
        Value term = product(factors.a, factors.p);
        return {std::move(factors.p), std::move(factors.q), std::move(factors.b), std::move(term)};
    }
    const std::int64_t middle = first + (last - first) / 2;
    SeriesSum low;
    SeriesSum high;
    const auto sumHalf = [&](std::size_t half) {
        if (half == 0) {
            low = partOfSeries(first, middle, true, factorsOf);
        } else {
            high = partOfSeries(middle, last, isFollowed, factorsOf);
        }
    };
    if (last - first >= termsWorthATask) {
        runInParallel(2, sumHalf);
    } else {
        sumHalf(0);
        sumHalf(1);
    }
    SeriesSum sum;
    sum.t = product(product(high.b, high.q), low.t) + product(low.b, product(low.p, high.t));
    sum.q = product(low.q, high.q);
    sum.b = product(low.b, high.b);
    if (isFollowed) {
        sum.p = product(low.p, high.p);
    }
    return sum;
}

// The number of terms to sum when the term n is below 10^-(digitsPerTerm n + extraDigits(n)): the next one is below
// 10^-digits.
template <class ExtraDigits>
std::int64_t termCountFor(double digits, double digitsPerTerm, ExtraDigits&& extraDigits)
{
    // Bisection: digitsPerTerm n + extraDigits(n) grows with n.
    std::int64_t enough = 2;
    while (digitsPerTerm * static_cast<double>(enough) + extraDigits(static_cast<double>(enough)) < digits) {
        enough *= 2;
    }
    std::int64_t tooFew = enough / 2;
    while (enough - tooFew > 1) {
        const std::int64_t middle = tooFew + (enough - tooFew) / 2;
        (digitsPerTerm * static_cast<double>(middle) + extraDigits(static_cast<double>(middle)) < digits ? tooFew : enough) = middle;
    }
    return enough + 1;
}

// log10(n!).
double digitsOfFactorial(double n) { return std::lgamma(n + 1) / 2.302585092994046; }

// The digits of a number below 10^-firstPlaces, by slices that double: from firstPlaces places to twice as many, then
// to four times as many. The slice of an index is below 10^-places and has about `places` digits.
class DigitSlices {
public:
    DigitSlices(Value number, std::int64_t firstPlaces, std::int64_t lastPlace)
        : rest_(std::move(number))
        , places_(firstPlaces)
        , lastPlace_(lastPlace)
    {
    }
    [[nodiscard]] bool isDone() const { return rest_.isZero() || places_ > lastPlace_; }
    [[nodiscard]] std::int64_t places() const { return places_; }
    [[nodiscard]] Value next()
    {
        places_ *= 2;
        Value slice = rest_.keepDigitsAtOrAbove(-places_);
        rest_ = rest_ - slice;
        return slice;
    }
    // At least what the slices left out.
    [[nodiscard]] ErrorBound rest() const { return ErrorBound::above(rest_); }

private:
    Value rest_;
    std::int64_t places_;
    std::int64_t lastPlace_;
};

// The argument is halved this many times before its slices are read, to have none with a single digit.
constexpr std::int64_t halvings = 10;
constexpr std::int64_t placesOfAHalvedArgument = 3; // 2^-10 < 10^-3
constexpr std::int64_t digitsLostByHalvings = 6;

Value halved(const Value& value, std::int64_t places)
{
    static const Immortal fraction{Value::parse("0.0009765625")}; // 2^-10
    return (value * *fraction).keepDigitsAtOrAbove(-places);
}

}

Ball SeriesSum::quotient(std::int64_t digits) const { return quotientBall(t, product(b, q), digits); }

SeriesSum sumOfSeries(std::int64_t first, std::int64_t last, FunctionReference<SeriesFactors(std::int64_t)> factorsOf) { return partOfSeries(first, last, false, factorsOf); }

Ball exponentialBySplitting(const Value& argument, std::int64_t digits)
{
    const std::int64_t working = digits + digitsLostByHalvings + 12;
    DigitSlices slices(halved(argument, working + 4), placesOfAHalvedArgument, working + 2);
    // What the halving cut.
    ErrorBound relativeError = ErrorBound::powerOfTen(-(working + 3));
    Ball result(one());
    while (!slices.isDone()) {
        const std::int64_t places = slices.places();
        const Value slice = slices.next();
        if (slice.isZero()) {
            continue;
        }
        // exp(x) = 1 + x + x^2/2! + ..., what is left out being below twice its first term.
        const std::int64_t count = termCountFor(static_cast<double>(working + 3), static_cast<double>(places), digitsOfFactorial);
        const SeriesSum series = sumOfSeries(1, count, [&](std::int64_t index) { return SeriesFactors{slice, integerValue(index), one(), one()}; });
        const Ball factor = Ball::add(Ball(one()), series.quotient(working), working).withLargerRadius(ErrorBound(2.0, -(working + 3)));
        result = Ball::multiply(result, factor, working);
    }
    // exp(x + r) is exp(x) within 2 r exp(x).
    relativeError = relativeError + slices.rest();
    result = result.withLargerRadius(relativeError * ErrorBound(2.0, 0) * result.magnitudeAbove());
    for (std::int64_t squaring = 0; squaring < halvings; ++squaring) {
        result = Ball::multiply(result, result, working);
    }
    return result;
}

SineAndCosine sineAndCosineBySplitting(const Value& angle, std::int64_t digits)
{
    // A doubling loses up to two bits of the cosine.
    const std::int64_t working = digits + 2 * digitsLostByHalvings + 12;
    const Ball unit(one());
    DigitSlices slices(halved(angle, working + 4), placesOfAHalvedArgument, working + 2);
    SineAndCosine result{Ball(), unit};
    while (!slices.isDone()) {
        const std::int64_t places = slices.places();
        const Value slice = slices.next();
        if (slice.isZero()) {
            continue;
        }
        // sin(x) = x (1 - x^2/(2 3) + x^4/(2 3 4 5) - ...), alternating: what is left out is below its first term.
        const Value square = -(slice * slice);
        const std::int64_t count = termCountFor(static_cast<double>(working + 3), 2 * static_cast<double>(places), [](double n) { return digitsOfFactorial(2 * n + 1); });
        const SeriesSum series = sumOfSeries(1, count, [&](std::int64_t index) { return SeriesFactors{square, integerValue(2 * index * (2 * index + 1)), one(), one()}; });
        const Ball factor = Ball::add(unit, series.quotient(working), working).withLargerRadius(ErrorBound::powerOfTen(-(working + 3)));
        const Ball sine = Ball::multiply(Ball(slice), factor, working);
        const Ball cosine = Ball::squareRoot(Ball::subtract(unit, Ball::multiply(sine, sine, working), working), working);
        result = {
            Ball::add(Ball::multiply(result.sine, cosine, working), Ball::multiply(result.cosine, sine, working), working),
            Ball::subtract(Ball::multiply(result.cosine, cosine, working), Ball::multiply(result.sine, sine, working), working),
        };
    }
    const ErrorBound angleError = slices.rest() + ErrorBound::powerOfTen(-(working + 3));
    result = {result.sine.withLargerRadius(angleError), result.cosine.withLargerRadius(angleError)};
    // sin(2a) = 2 sin(a) cos(a), cos(2a) = 1 - 2 sin(a)^2.
    for (std::int64_t doubling = 0; doubling < halvings; ++doubling) {
        const Ball sine = Ball::multiplyByInteger(Ball::multiply(result.sine, result.cosine, working), 2, working);
        result.cosine = Ball::subtract(unit, Ball::multiplyByInteger(Ball::multiply(result.sine, result.sine, working), 2, working), working);
        result.sine = sine;
    }
    return result;
}

Ball arctangentBySplitting(const Value& argument, std::int64_t digits)
{
    const std::int64_t working = digits + digitsLostByHalvings + 14;
    const Ball unit(one());
    // atan(x) = 2 atan(x / (1 + sqrt(1 + x^2))).
    Ball rest = Ball(argument).rounded(working);
    for (std::int64_t halving = 0; halving < halvings; ++halving) {
        const Ball root = Ball::squareRoot(Ball::add(unit, Ball::multiply(rest, rest, working), working), working);
        rest = Ball::divide(rest, Ball::add(unit, root, working), working);
    }
    // atan(x) = atan(s) + atan((x - s) / (1 + s x)), s being the first digits of x: the rest has twice as many zeros.
    Ball result;
    const std::int64_t leading = argument.isZero() ? 0 : argument.leadingDigitExponent();
    const std::int64_t lastPlace = working + 3 - leading;
    for (std::int64_t places = placesOfAHalvedArgument - std::min<std::int64_t>(leading + 1, 0); !rest.mid().isZero(); places *= 2) {
        if (3 * places >= lastPlace) {
            // atan(x) is x within |x|^3.
            const ErrorBound size = rest.magnitudeAbove();
            result = Ball::add(result, rest, working).withLargerRadius(size * size * size);
            break;
        }
        const Value slice = rest.mid().keepDigitsAtOrAbove(-2 * places);
        if (slice.isZero()) {
            continue;
        }
        // atan(s) = s (1 - s^2/3 + s^4/5 - ...), alternating.
        const Value square = -(slice * slice);
        const std::int64_t count = termCountFor(static_cast<double>(working + 3), 2 * static_cast<double>(places), [](double) { return 0.0; });
        const SeriesSum series = sumOfSeries(1, count, [&](std::int64_t index) { return SeriesFactors{square, one(), integerValue(2 * index + 1), one()}; });
        const Ball factor = Ball::add(unit, series.quotient(working), working).withLargerRadius(ErrorBound::powerOfTen(-(working + 3)));
        result = Ball::add(result, Ball::multiply(Ball(slice), factor, working), working);
        const Ball exactSlice(slice);
        rest = Ball::divide(Ball::subtract(rest, exactSlice, working), Ball::add(unit, Ball::multiply(rest, exactSlice, working), working), working);
    }
    if (rest.mid().isZero()) {
        result = result.withLargerRadius(rest.radius());
    }
    return Ball::multiplyByInteger(result, std::int64_t{1} << halvings, working);
}

}
