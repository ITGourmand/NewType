#include "NewType/Constants.hpp"

#include "NewType/BallFunctions.hpp"
#include "NewType/BinarySplitting.hpp"
#include "NewType/Immortal.hpp"
#include "NewType/NumberTheory.hpp"
#include "NewType/Rational.hpp"
#include "NewType/ValueArithmetic.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <mutex>

namespace NewType::Internal {

namespace {

class KnownNumber {
public:
    template <class Compute>
    [[nodiscard]] Ball value(std::int64_t digits, Compute&& compute)
    {
        {
            const std::lock_guard lock(mutex_);
            if (knownDigits_ >= digits) {
                return known_.rounded(digits + 2);
            }
        }
        // More than asked, for the calls that follow with a few more digits.
        const std::int64_t computedDigits = std::max<std::int64_t>(64, digits + std::min<std::int64_t>(digits / 4, 500));
        Ball computed = compute(computedDigits);
        const std::lock_guard lock(mutex_);
        if (computedDigits > knownDigits_) {
            known_ = computed;
            knownDigits_ = computedDigits;
        }
        return computed.rounded(digits + 2);
    }

private:
    std::mutex mutex_;
    Ball known_;
    std::int64_t knownDigits_ = 0;
};

const Value& one()
{
    static const Immortal value{integerValue(1)};
    return *value;
}

Ball computePi(std::int64_t digits)
{
    // Chudnovsky: 426880 sqrt(10005) / pi is the sum for k >= 0 of (A + B k) times the product, for i from 1 to k, of
    // -(6i - 5) (2i - 1) (6i - 1) / (10939058860032000 i^3). After n terms the relative error is below 10^(3 - 14 n).
    constexpr std::int64_t A = 13591409;
    constexpr std::int64_t B = 545140134;
    const std::int64_t termCount = (digits + 3) / 14 + 3;
    const SeriesSum series = sumOfSeries(1, termCount, [](std::int64_t index) {
        const Value wide = integerValue(index);
        return SeriesFactors{
            -(integerValue(6 * index - 5) * integerValue(2 * index - 1) * integerValue(6 * index - 1)),
            wide * wide * wide * integerValue(10939058860032000),
            one(),
            integerValue(A) + integerValue(B) * wide,
        };
    });
    const std::int64_t working = digits + 6;
    const Ball root = Ball::squareRoot(Ball(integerValue(10005)), working);
    const Ball numerator = Ball::multiply(Ball(series.q * integerValue(426880)), root, working);
    return Ball::divide(numerator, Ball(integerValue(A) * series.q + series.t), working).withLargerRadius(ErrorBound::powerOfTen(4 - 14 * termCount));
}

Ball computeEuler(std::int64_t digits)
{
    // e = 1 + 1/1! + 1/2! + ..., what follows a term being below twice the next one.
    std::int64_t count = 2;
    for (double digitsOfFactorial = 0; digitsOfFactorial < static_cast<double>(digits) + 3; ++count) {
        digitsOfFactorial += std::log10(static_cast<double>(count));
    }
    const SeriesSum series = sumOfSeries(1, count, [](std::int64_t index) { return SeriesFactors{one(), integerValue(index), one(), one()}; });
    return Ball::add(Ball(one()), series.quotient(digits + 4), digits + 4).withLargerRadius(ErrorBound(2.0, -(digits + 3)));
}

// atanh(1 / n) = 1/n + 1/(3 n^3) + 1/(5 n^5) + ... for n >= 2.
Ball inverseHyperbolicTangentOfInverse(std::uint64_t n, std::int64_t digits)
{
    const Value wide = Value::fromUnsigned(n);
    const Value square = wide * wide;
    const std::int64_t working = digits + 6;
    const auto count = static_cast<std::int64_t>(static_cast<double>(working) / (2 * std::log10(static_cast<double>(n)))) + 3;
    const SeriesSum series = sumOfSeries(1, count, [&](std::int64_t index) { return SeriesFactors{one(), square, integerValue(2 * index + 1), one()}; });
    const Ball sum = Ball::add(Ball(one()), series.quotient(working), working).withLargerRadius(ErrorBound(2.0, -working));
    return Ball::divide(sum, Ball(wide), working);
}

// The logarithms of 2, 3, 5 and 7 are sums of the numbers atanh(1 / n) for these n.
constexpr std::array<std::uint64_t, 4> inversesOfTheSmallPrimes{251, 449, 4801, 8749};

std::array<int, 4> coefficientsOfASmallPrime(std::uint64_t prime)
{
    switch (prime) {
    case 2:
        return {144, 54, -38, 62};
    case 3:
        return {228, 86, -60, 98};
    case 5:
        return {334, 126, -88, 144};
    default:
        return {404, 152, -106, 174};
    }
}

}

Ball computePiForBenchmark(std::int64_t digits) { return computePi(digits); }

Ball piBall(std::int64_t digits)
{
    static KnownNumber& pi = *new KnownNumber;
    return pi.value(digits, computePi);
}

Ball eulerBall(std::int64_t digits)
{
    static KnownNumber& euler = *new KnownNumber;
    return euler.value(digits, computeEuler);
}

Ball logarithmOfInteger(std::uint64_t integer, std::int64_t digits)
{
    // ln(p) = (ln(p - 1) + ln(p + 1)) / 2 + atanh(1 / (2 p^2 - 1)) for a prime above 7, whose neighbours only have
    // smaller factors. From the largest prime down, each one is met once.
    constexpr std::uint64_t largestSmallPrime = 7;
    std::map<std::uint64_t, Rational, std::greater<>> logarithms;
    const auto addFactorsOf = [&](std::uint64_t number, const Rational& scale) {
        for (const PrimePower& factor : primeFactorization(number)) {
            logarithms[factor.prime] += scale * Rational(factor.exponent);
        }
    };
    addFactorsOf(integer, Rational(1));
    std::array<Rational, inversesOfTheSmallPrimes.size()> coefficients;
    const std::int64_t working = digits + 16;
    Ball sum;
    const auto add = [&](const Ball& value, const Rational& coefficient) {
        if (!coefficient.isZero()) {
            const Ball scaled = Ball::multiply(value, quotientBall(coefficient.numerator().internalValue(), coefficient.denominator().internalValue(), working), working);
            sum = Ball::add(sum, scaled, working);
        }
    };
    while (!logarithms.empty()) {
        const auto [prime, coefficient] = *logarithms.begin();
        logarithms.erase(logarithms.begin());
        if (prime > largestSmallPrime) {
            add(inverseHyperbolicTangentOfInverse(2 * prime * prime - 1, working), coefficient);
            addFactorsOf(prime - 1, coefficient / Rational(2));
            addFactorsOf(prime + 1, coefficient / Rational(2));
            continue;
        }
        const std::array<int, inversesOfTheSmallPrimes.size()> own = coefficientsOfASmallPrime(prime);
        for (std::size_t index = 0; index < own.size(); ++index) {
            coefficients[index] += coefficient * Rational(own[index]);
        }
    }
    static std::array<KnownNumber, inversesOfTheSmallPrimes.size()>& known = *new std::array<KnownNumber, inversesOfTheSmallPrimes.size()>;
    for (std::size_t index = 0; index < coefficients.size(); ++index) {
        add(known[index].value(working, [&](std::int64_t wanted) { return inverseHyperbolicTangentOfInverse(inversesOfTheSmallPrimes[index], wanted); }), coefficients[index]);
    }
    return sum;
}

}
