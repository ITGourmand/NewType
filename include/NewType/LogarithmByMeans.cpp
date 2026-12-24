#include "NewType/LogarithmByMeans.hpp"

#include "NewType/BallFunctions.hpp"
#include "NewType/Constants.hpp"
#include "NewType/Immortal.hpp"
#include "NewType/ValueArithmetic.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace NewType::Internal {

namespace {

const Ball& one()
{
    static const Immortal value{Ball(integerValue(1))};
    return *value;
}

const Ball& half()
{
    static const Immortal value{Ball(Value::parse("0.5"))};
    return *value;
}

// 2 / M for M the arithmetic-geometric mean of two positive numbers: M(a, b) = M((a + b) / 2, sqrt(a b)), and the digits
// that the two numbers share double at each step. With s = a + b and q = ((a - b) / s)^2, which is below 10^-(digits / 3)
// at the end:
//   2 / M(a, b) = 4 / s (1 + q / 4 + 9 q^2 / 64 + ...), what follows being below q^3 / 8.
Ball twiceReciprocalOfMean(Ball larger, Ball smaller, std::int64_t digits)
{
    const std::int64_t digitsAtTheEnd = digits / 6 + 1;
    Ball sum;
    Ball difference;
    for (;;) {
        sum = Ball::add(larger, smaller, digits);
        difference = Ball::subtract(larger, smaller, digits);
        if (difference.mid().isZero() || sum.mid().leadingDigitExponent() - difference.mid().leadingDigitExponent() > digitsAtTheEnd) {
            break;
        }
        smaller = Ball::squareRoot(Ball::multiply(larger, smaller, digits), digits);
        larger = Ball::multiply(sum, half(), digits);
    }
    const Ball ratio = Ball::divide(difference, sum, digits - digitsAtTheEnd);
    const Ball square = Ball::multiply(ratio, ratio, digits - 2 * digitsAtTheEnd);
    const ErrorBound size = square.magnitudeAbove();
    const Ball secondTerm = Ball::multiply(Ball::multiply(square, square, digits - 4 * digitsAtTheEnd), Ball(Value::parse("0.140625")), digits);
    const Ball series = Ball::add(Ball::add(one(), Ball::multiply(square, Ball(Value::parse("0.25")), digits), digits), secondTerm, digits).withLargerRadius(size * size * size);
    return Ball::divide(Ball::multiplyByInteger(series, 4, digits), sum, digits);
}

// ln(1 + excess) = 2 atanh(t) = 2 t (1 + t^2 / 3 + t^4 / 5 + ...) with t = excess / (2 + excess), for an excess below 1/10 that
// leaves few terms.
Ball logarithmNearOne(const Value& excess, std::int64_t digits)
{
    const Ball ratio = Ball::divide(Ball(excess), Ball(excess + integerValue(2)), digits);
    const Ball square = Ball::multiply(ratio, ratio, digits);
    const ErrorBound size = square.magnitudeAbove();
    std::int64_t termCount = 1;
    ErrorBound neglected = size;
    for (; neglected.exponent() >= -digits; ++termCount) {
        neglected = neglected * size;
    }
    Ball sum = Ball(Value());
    for (std::int64_t term = termCount; term-- > 0;) {
        sum = Ball::add(Ball::multiply(sum, square, digits), Ball::divideByInteger(one(), static_cast<std::uint64_t>(2 * term + 1), digits), digits);
    }
    return Ball::multiply(Ball::multiplyByInteger(ratio, 2, digits), sum.withLargerRadius(neglected), digits);
}

}

// ln(s) = pi / (2 M(1, k)) with k = 4 / s, to within 4 k^2 (8 + |ln(k)|) (Borwein and Borwein, "Pi and the AGM", theorem 7.2),
// and ln(x) = ln(x 10^m) - m ln(10).
Ball logarithmByMeans(const Value& argument, std::int64_t digits)
{
    const Value excess = argument - integerValue(1);
    if (excess.isZero()) {
        return {};
    }
    const std::int64_t zeros = std::max<std::int64_t>(0, -excess.leadingDigitExponent());
    if (constexpr std::int64_t mostTerms = 16; zeros > digits / (2 * mostTerms)) {
        return logarithmNearOne(excess, digits + 6);
    }
    const std::int64_t places = digits + zeros + 2;
    const std::int64_t working = places + digitCount(static_cast<std::uint64_t>(places)) + 4;
    const std::int64_t shift = working / 2 + 2 - argument.leadingDigitExponent();
    const Ball modulus = Ball::divide(Ball(integerValue(4)), Ball(shifted(argument, shift)), working);
    const ErrorBound size = modulus.magnitudeAbove();
    const ErrorBound sizeOfLogarithm(8 - 2.31 * static_cast<double>(size.exponent()), 0);
    const Ball large = Ball::multiply(Ball::multiply(piBall(working), Ball(Value::parse("0.25")), working), twiceReciprocalOfMean(one(), modulus, working), working)
                           .withLargerRadius(size * size * sizeOfLogarithm * ErrorBound(4.0, 0));
    const std::int64_t digitsOfShift = digitCount(static_cast<std::uint64_t>(shift < 0 ? -shift : shift));
    const Ball multiple = Ball::multiplyByInteger(logarithmOfInteger(10, places + digitsOfShift + 2), shift, working + digitsOfShift);
    return Ball::subtract(large, multiple, working + digitsOfShift);
}

// With y close to exp(x) and d = x - ln(y): exp(x) = y exp(d) = y (1 + d + d^2 / 2 + ...).
Ball exponentialByMeans(const Value& argument, std::int64_t digits)
{
    const Value estimate = exponentialOf(Ball(argument), digits / 3 + 4).mid();
    const std::int64_t digitsBeforePoint = std::max<std::int64_t>(0, argument.leadingDigitExponent() + 1);
    const std::int64_t working = digits + 4;
    const Ball rest = Ball::subtract(Ball(argument), logarithmByMeans(estimate, working + digitsBeforePoint), working);
    const ErrorBound size = rest.magnitudeAbove();
    const Ball square = Ball::multiply(rest, rest, working);
    const Ball factor = Ball::add(Ball::add(one(), rest, working), Ball::multiply(square, half(), working), working).withLargerRadius(size * size * size);
    return Ball::multiply(Ball(estimate), factor, working);
}

}
