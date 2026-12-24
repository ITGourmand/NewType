// Numbers in fixed point: the exact result of every operation is within the uncertainty that they announce, and the
// functions give the same numbers at every precision.

#include "NewType/BinarySplitting.hpp"
#include "NewType/Constants.hpp"
#include "NewType/FixedPointFunctions.hpp"
#include "NewType/IntegerRoots.hpp"
#include "NewType/LogarithmByMeans.hpp"
#include "NewType/ValueArithmetic.hpp"

#include "tools/Testing.hpp"

#include <random>
#include <string>

using namespace NewType;
using namespace NewType::Internal;

namespace {

constexpr std::int64_t everyDigit = 1'000'000;

bool encloses(const Ball& ball, const Value& exact) { return (exact - ball.mid()).absolute() <= ball.radius().asValue(); }
bool encloses(const FixedPoint& number, const Value& exact) { return encloses(number.toBall(0, everyDigit, false), exact); }
bool overlap(const Ball& left, const Ball& right) { return left.lowerEnd() <= right.upperEnd() && right.lowerEnd() <= left.upperEnd(); }

std::string randomDigits(std::mt19937_64& random, std::size_t count)
{
    std::string digits(count, '0');
    for (char& digit : digits) {
        digit = static_cast<char>('0' + random() % 10);
    }
    return digits;
}

// Digits where the carries and the borrows run: long runs of nines and zeros among others.
std::string roughDigits(std::mt19937_64& random, std::size_t count)
{
    std::string digits;
    while (digits.size() < count) {
        const std::size_t length = 1 + random() % 40;
        const std::uint64_t kind = random() % 3;
        digits += kind == 0 ? randomDigits(random, length) : std::string(length, kind == 1 ? '9' : '0');
    }
    digits.resize(count);
    return digits;
}

Value randomNumber(std::mt19937_64& random, std::size_t places, std::uint64_t largestWhole)
{
    const std::size_t digits = random() % (places * digitsPerLimb + 40) + 1;
    return Value::parse(std::to_string(random() % (largestWhole + 1)) + "." + roughDigits(random, digits));
}

std::size_t randomPlaces(std::mt19937_64& random)
{
    const std::uint64_t kind = random() % 10;
    return kind < 6 ? 2 + random() % 12 : (kind < 9 ? 2 + random() % 40 : 2 + random() % (FixedPoint::mostPlaces - 1));
}

}

TEST_CASE(fixedPointEnclosesExactResults)
{
    std::mt19937_64 random(2026);
    for (int round = 0; round < 4'000; ++round) {
        const std::size_t places = randomPlaces(random);
        const Value left = randomNumber(random, places, random() % 2 == 0 ? 9 : 999'999'999);
        const Value right = randomNumber(random, places, random() % 2 == 0 ? 0 : 99'999'999);
        const auto fixed = [&](const Value& value) { return FixedPoint::of(value.magnitude(), 0, places); };
        const FixedPoint a = fixed(left);
        const FixedPoint b = fixed(right);
        const std::string what = " of " + left.toString() + " and " + right.toString() + " to " + std::to_string(places) + " places";
        Testing::expectTrue(encloses(a, left) && encloses(b, right), "the digits" + what);
        Testing::expectTrue(encloses(a + b, left + right), "sum" + what);
        Testing::expectTrue(encloses(b < a ? a - b : b - a, (left - right).absolute()), "difference" + what);
        Testing::expectTrue(encloses(a * b, left * right), "product" + what);
        Testing::expectTrue(encloses(a.squared(), left * left), "square" + what);
        const Limb factor = random() % 999'999'999;
        Testing::expectTrue(encloses(a * factor, left * Value::fromUnsigned(factor)), "multiple" + what);
        const int halvings = static_cast<int>(random() % 60);
        Testing::expectTrue(encloses(a.halved(halvings) * (Limb{1} << (halvings % 28)), left * Value::fromUnsigned(Limb{1} << (halvings % 28)) * tenToThe(-halvings) * Value(false, powerOfSmallBase(5, static_cast<std::uint64_t>(halvings)))), "halvings" + what);
        const std::size_t fewerPlaces = 2 + random() % (places - 1);
        Testing::expectTrue(encloses(a.cutTo(fewerPlaces), left), "fewer places" + what);
        // The quotient is checked by its product with the divisor.
        const Limb divisor = 1 + random() % (limbBase - 1);
        const Ball small = (a / divisor).toBall(0, everyDigit, false);
        const Value wideDivisor = Value::fromUnsigned(divisor);
        Testing::expectTrue(small.lowerEnd() * wideDivisor <= left && left <= small.upperEnd() * wideDivisor, "quotient by an integer" + what);
        if (right >= Value::parse("0.1")) {
            const Ball quotient = (a / b).toBall(0, everyDigit, false);
            Testing::expectTrue(quotient.lowerEnd() * right <= left && left <= quotient.upperEnd() * right, "quotient" + what);
        }
        const std::int64_t power = static_cast<std::int64_t>(random() % 80) - 60;
        const Value scaled = shifted(left, power);
        if (scaled < tenToThe(digitsPerLimb)) {
            const Ball ball = FixedPoint::of(left.magnitude(), power, places).toBall(-power, everyDigit, false);
            Testing::expectTrue(encloses(ball, left), "power of ten" + what);
        }
        const std::int64_t digits = 1 + static_cast<std::int64_t>(random() % (places * digitsPerLimb));
        const Ball shortBall = a.toBall(0, digits, true);
        Testing::expectTrue(encloses(shortBall, -left) && (left.isZero() || settledDigits(shortBall) >= std::min(digits, settledDigits(a.toBall(0, everyDigit, false))) - 1), "digits asked" + what);
    }
}

TEST_CASE(sumsInFixedPointHaveBothSigns)
{
    std::mt19937_64 random(11);
    for (int round = 0; round < 2'000; ++round) {
        const std::size_t places = randomPlaces(random);
        // The largest terms come first and are positive: the sum is never negative.
        const Value first = randomNumber(random, places, 0);
        FixedPointSum sum(FixedPoint::of(first.magnitude(), 0, places));
        Value exact = first;
        const std::size_t count = 1 + random() % (FixedPointSum::mostTerms / 2);
        for (std::size_t term = 0; term < count; ++term) {
            const Value number = randomNumber(random, places, 0);
            const Limb factor = FixedPointSum::largestFactor / 2 - random() % 1'000;
            sum.add(FixedPoint::of(number.magnitude(), 0, places), factor);
            exact = exact + number * Value::fromUnsigned(factor);
            const Limb smallerFactor = random() % factor;
            sum.subtract(FixedPoint::of(number.magnitude(), 0, places), smallerFactor);
            exact = exact - number * Value::fromUnsigned(smallerFactor);
        }
        Testing::expectTrue(encloses(sum.value(), exact), "a sum of " + std::to_string(count) + " products to " + std::to_string(places) + " places");
    }
}

// The number of halvings, of terms and of powers of a series depends on the places: every one of them is used here.
TEST_CASE(functionsAreRightAtEveryPrecision)
{
    constexpr std::int64_t reference = mostDigitsInFixedPoint + 100;
    const Value third = Value::divide(integerValue(1), integerValue(3), reference);
    const Value half = Value::parse("0.5");
    const Ball euler = eulerBall(reference);
    const SineAndCosine wave = sineAndCosineBySplitting(half, reference);
    const Ball angle = arctangentBySplitting(third, reference);
    const Ball logarithm = logarithmOfInteger(7, reference);
    const Value root = squareRootTruncated(integerValue(7), reference).root;
    for (std::int64_t digits = 1; digits <= mostDigitsInFixedPoint; digits += digits < 200 ? 1 : 9) {
        const auto check = [&](const Ball& value, const Ball& expected, const char* name) {
            Testing::expectTrue(overlap(value, expected) && settledDigits(value) >= digits - 1, name + (" to " + std::to_string(digits) + " digits"));
        };
        check(exponentialInFixedPoint(integerValue(1), digits), euler, "e");
        const SineAndCosine shorter = sineAndCosineInFixedPoint(half, digits);
        check(shorter.sine, wave.sine, "sin(1/2)");
        check(shorter.cosine, wave.cosine, "cos(1/2)");
        check(arctangentInFixedPoint(third, digits), angle, "atan(1/3)");
        check(logarithmInFixedPoint(integerValue(7), digits), logarithm, "ln(7)");
        check(rootInFixedPoint(integerValue(7), 2, digits), Ball(root, ErrorBound::powerOfTen(-reference + 2)), "sqrt(7)");
    }
}

// Where the logarithm and the exponential by means take over from the series, and at the arguments where they lose digits:
// near one, near zero, large and tiny.
TEST_CASE(meansAgreeWithTheSeries)
{
    std::mt19937_64 random(13);
    for (int round = 0; round < 60; ++round) {
        const std::string noise = randomDigits(random, 1 + random() % 60) + "1";
        const std::string argumentTexts[] = {
            std::to_string(1 + random() % 1'000) + "." + noise,
            "1." + std::string(random() % 400, '0') + noise,
            "0." + std::string(random() % 400, '9') + noise,
            "0." + std::string(random() % 40, '0') + noise,
            std::to_string(1 + random() % 999'999'999'999) + "." + noise,
            "1." + noise + "e" + std::to_string(random() % 1'000'000'000),
            "1." + noise + "e-" + std::to_string(random() % 1'000'000'000),
        };
        const Value argument = Value::parse(argumentTexts[static_cast<std::size_t>(round) % std::size(argumentTexts)]);
        const auto digits = static_cast<std::int64_t>(200 + random() % static_cast<std::uint64_t>(mostDigitsInFixedPoint - 250));
        const std::string what = argument.toString(true) + " to " + std::to_string(digits) + " digits";
        const Ball logarithm = logarithmByMeans(argument, digits);
        Testing::expectTrue(overlap(logarithm, logarithmInFixedPoint(argument, digits)) && settledDigits(logarithm) >= digits - 1, "ln " + what);
        if (argument < integerValue(1'000'000'000'000)) {
            for (const Value& signedArgument : {argument, -argument}) {
                const Ball exponential = exponentialByMeans(signedArgument, digits);
                Testing::expectTrue(overlap(exponential, exponentialInFixedPoint(signedArgument, digits)) && settledDigits(exponential) >= digits - 1, "exp " + what);
            }
        }
    }
}

// Where the arguments are reduced: near a multiple of ln(10) or of a quarter turn, near one, near zero, and far.
TEST_CASE(functionsInFixedPointAgreeAcrossPrecisions)
{
    std::mt19937_64 random(12);
    const Ball unit = logarithmOfInteger(10, 200);
    const Ball turn = Ball::multiply(piBall(200), Ball(Value::parse("0.5")), 200);
    for (int round = 0; round < 3'000; ++round) {
        Value argument;
        const std::string noise = randomDigits(random, 1 + random() % 30) + "1";
        switch (random() % 7) {
        case 0:
            argument = Value::multiply(unit.mid(), integerValue(static_cast<std::int64_t>(random() % 100'000) + 1)).rounded(Precision::significantDigits(1 + static_cast<std::int64_t>(random() % 80)));
            break;
        case 1:
            argument = Value::multiply(turn.mid(), integerValue(static_cast<std::int64_t>(random() % 100'000) + 1)).rounded(Precision::significantDigits(1 + static_cast<std::int64_t>(random() % 80)));
            break;
        case 2:
            argument = Value::parse("1." + std::string(random() % 80, '0') + noise);
            break;
        case 3:
            argument = Value::parse("0." + std::string(random() % 80, '9') + noise);
            break;
        case 4:
            argument = Value::parse("0." + std::string(random() % 80, '0') + noise);
            break;
        case 5:
            argument = Value::parse(std::to_string(random() % 1'000'000'000'000'000'00) + "." + noise);
            break;
        default:
            argument = tenToThe(static_cast<std::int64_t>(random() % 30) - 13);
        }
        const auto digits = static_cast<std::int64_t>(1 + random() % 150);
        const std::int64_t more = digits + 5 + static_cast<std::int64_t>(random() % 150);
        const std::string what = argument.toString(true) + " to " + std::to_string(digits) + " digits";
        for (const Value& signedArgument : {argument, -argument}) {
            Testing::expectTrue(overlap(exponentialInFixedPoint(signedArgument, digits), exponentialInFixedPoint(signedArgument, more)), "exp " + what);
            const SineAndCosine wave = sineAndCosineInFixedPoint(signedArgument, digits);
            const SineAndCosine longerWave = sineAndCosineInFixedPoint(signedArgument, more);
            Testing::expectTrue(overlap(wave.sine, longerWave.sine) && overlap(wave.cosine, longerWave.cosine), "sin and cos " + what);
        }
        // The angle comes back from its tangent, the number from its logarithm.
        const Ball logarithm = logarithmInFixedPoint(argument, digits);
        Testing::expectTrue(overlap(logarithm, logarithmInFixedPoint(argument, more)) && settledDigits(logarithm) >= digits - 1, "ln " + what);
        if (logarithm.radius().exponent() < 0) {
            Testing::expectTrue(overlap(exponentialOf(logarithm, digits + 10), Ball(argument)), "exp(ln) " + what);
        }
        const Ball angle = arctangentInFixedPoint(argument, digits);
        Testing::expectTrue(overlap(angle, arctangentInFixedPoint(argument, more)) && settledDigits(angle) >= digits - 1, "atan " + what);
    }
}

TEST_CASE(rootsInFixedPointAreProvedByTheirPowers)
{
    std::mt19937_64 random(13);
    for (int round = 0; round < 6'000; ++round) {
        const std::uint64_t degree = 2 + random() % (largestDegreeInFixedPoint - 1);
        const auto digits = static_cast<std::int64_t>(1 + random() % (round % 50 == 0 ? mostDigitsInFixedPoint : 130));
        const Value radicand = shifted(Value::parse("0." + roughDigits(random, 1 + random() % 90) + "1"), static_cast<std::int64_t>(random() % 200) - 100);
        const Ball root = rootInFixedPoint(radicand, degree, digits);
        const auto power = static_cast<std::int64_t>(degree);
        Testing::expectTrue(root.lowerEnd().raisedTo(power) <= radicand && radicand <= root.upperEnd().raisedTo(power), "the power of the root of " + radicand.toString(true));
        Testing::expectTrue(settledDigits(root) >= digits - 1, "as many digits as asked, degree " + std::to_string(degree) + ", " + std::to_string(digits) + " digits");
    }
}
