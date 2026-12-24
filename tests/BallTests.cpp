// The balls and the functions on balls: every result must hold the reference value, and be about as narrow as the
// working digits allow.

#include "NewType/BallFunctions.hpp"
#include "NewType/BinarySplitting.hpp"
#include "NewType/Constants.hpp"
#include "NewType/FixedPointFunctions.hpp"
#include "NewType/IntegerRoots.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/Real.hpp"
#include "NewType/ValueArithmetic.hpp"

#include "tools/TestData.hpp"
#include "tools/Testing.hpp"

#include <algorithm>
#include <format>
#include <random>
#include <string>
#include <vector>

using namespace NewType;
using namespace NewType::Internal;

namespace {

constexpr std::int64_t referenceDigits = 130;

Ball ballOf(const std::string& function, const Value& argument, std::int64_t digits)
{
    const Ball exact(argument);
    if (function == "exp") {
        return exponentialOf(exact, digits);
    }
    if (function == "ln") {
        return naturalLogarithmOf(exact, digits);
    }
    if (function == "sin") {
        return sineAndCosineOf(exact, digits).sine;
    }
    if (function == "cos") {
        return sineAndCosineOf(exact, digits).cosine;
    }
    if (function == "atan") {
        return arctangentOf(exact, digits);
    }
    if (function == "sqrt") {
        return Ball::squareRoot(exact, digits);
    }
    if (function == "root3") {
        return rootOf(exact, 3, digits);
    }
    if (function == "root7") {
        return rootOf(exact, 7, digits);
    }
    if (function == "pi") {
        return piBall(digits);
    }
    Testing::fail("unknown function " + function);
}

// The reference is right to its last digit but one.
bool holds(const Ball& ball, const Value& reference)
{
    const Value distance = (reference - ball.mid()).absolute();
    const Value referenceError = reference.isZero() ? Value() : tenToThe(reference.leadingDigitExponent() - referenceDigits + 2);
    return distance <= ball.radius().asValue() + referenceError;
}

std::string randomDigits(std::mt19937_64& random, std::size_t count)
{
    std::string digits(count, '0');
    for (char& digit : digits) {
        digit = static_cast<char>('0' + random() % 10);
    }
    if (digits.front() == '0') {
        digits.front() = '7';
    }
    return digits;
}

}

// tests/data/BallFunctions.txt comes from mpmath (tests/tools/GenerateBallFunctions.py).
TEST_CASE(ballFunctionsHoldTheReferenceValues)
{
    const std::vector<Testing::DataLine> lines = Testing::readTestData("BallFunctions.txt");
    Testing::MismatchReport mismatches;
    for (const Testing::DataLine& line : lines) {
        const std::string& function = line.fields[0];
        const Value argument = function == "pi" ? Value() : Value::parse(line.fields[1]);
        const Value reference = Value::parse(line.fields[2]);
        for (const std::int64_t digits : {6, 19, 50, 115}) {
            try {
                const Ball ball = ballOf(function, argument, digits);
                if (!holds(ball, reference)) {
                    mismatches.record(line, std::to_string(digits) + " digits: " + ball.mid().toString(true) + " +- " + ball.radius().asValue().toString(true), reference.toString(true));
                    continue;
                }
                // Angles near a multiple of a quarter turn lose the digits of their reduction, and nothing else.
                const std::int64_t allowedLoss = (function == "sin" || function == "cos") ? 2 + std::max<std::int64_t>(0, argument.leadingDigitExponent() - reference.leadingDigitExponent()) : 2;
                if (digits > allowedLoss && settledDigits(ball) < digits - allowedLoss) {
                    mismatches.record(line, std::to_string(digits) + " digits asked, " + std::to_string(settledDigits(ball)) + " settled", "about " + std::to_string(digits));
                }
            } catch (const std::exception& error) {
                mismatches.record(line, std::string("exception: ") + error.what(), reference.toString(true));
            }
        }
    }
    Testing::expectTrue(lines.size() > 400, "the whole reference file was read");
    mismatches.expectNone();
}

// The two ways to compute a function: what they enclose is the same number.
TEST_CASE(binarySplittingAgreesWithFixedPoint)
{
    const auto overlap = [](const Ball& left, const Ball& right) { return left.lowerEnd() <= right.upperEnd() && right.lowerEnd() <= left.upperEnd(); };
    std::mt19937_64 random(7);
    for (int round = 0; round < 400; ++round) {
        const auto digits = static_cast<std::int64_t>(20 + random() % (round % 20 == 0 ? mostDigitsInFixedPoint - 20 : 350));
        const std::string zeros(random() % 5 == 0 ? random() % 60 : 0, '0');
        Value argument = round == 0 ? integerValue(1) : Value::parse("0." + zeros + randomDigits(random, 1 + random() % (random() % 3 == 0 ? 500 : 12)));
        if (random() % 2 == 0) {
            argument = argument.negated();
        }
        const Ball exact(argument);
        const Ball exponential = exponentialBySplitting(argument, digits);
        const Ball arctangent = arctangentBySplitting(argument, digits);
        const std::int64_t leadingZeros = std::max<std::int64_t>(0, -argument.leadingDigitExponent());
        const SineAndCosine wave = sineAndCosineBySplitting(argument, digits + leadingZeros);
        const SineAndCosine shortWave = sineAndCosineInFixedPoint(argument, digits);
        Testing::expectTrue(overlap(exponential, exponentialInFixedPoint(argument, digits)), "exp " + argument.toString());
        Testing::expectTrue(overlap(arctangent, arctangentOf(exact, digits)), "atan " + argument.toString());
        Testing::expectTrue(overlap(wave.sine, shortWave.sine) && overlap(wave.cosine, shortWave.cosine), "sin and cos " + argument.toString());
        Testing::expectTrue(std::min({settledDigits(exponential), settledDigits(arctangent), settledDigits(wave.sine), settledDigits(wave.cosine)}) >= digits, "as many digits as asked");
    }
    for (const std::uint64_t integer : {2ull, 3ull, 5ull, 7ull, 10ull, 11ull, 97ull, 1024ull, 9973ull, 1234567891ull, 2147483647ull}) {
        const Ball logarithm = logarithmOfInteger(integer, 300);
        Testing::expectTrue(overlap(exponentialOf(logarithm, 300), Ball(Value::fromUnsigned(integer))) && settledDigits(logarithm) >= 300, "ln(" + std::to_string(integer) + ")");
    }
    Testing::expectTrue(logarithmOfInteger(1, 50).mid().isZero(), "ln(1)");
}

// The places 49 981 to 50 000 of these numbers in mpmath.
TEST_CASE(functionsHaveTheirDigitsFarFromThePoint)
{
    struct Case {
        const char* name;
        Real value;
        const char* lastPlaces;
    };
    const Case cases[] = {
        {"pi", Math::pi(), "10522900246574236041"},
        {"e", Math::e(), "75730314665624858096"},
        {"ln(2)", Math::ln(Real(2)), "11662336142139883594"},
        {"ln(1234567891)", Math::ln(Real(1234567891)), "40740471301000335386"},
        {"exp(sqrt(2))", Math::exp(Math::sqrt(Real(2))), "06690551440122916162"},
        {"ln(pi)", Math::ln(Math::pi()), "74972744309817103544"},
        {"sin(1)", Math::sin(Real(1)), "20729958070724007571"},
        {"cos(sqrt(3))", Math::cos(Math::sqrt(Real(3))), "05266178044745976602"},
        {"atan(1/3)", Math::atan(Real(Rational("1/3"))), "63356366438995802544"},
        {"tanh(1/7)", Math::tanh(Real(Rational("1/7"))), "77213806885017298052"},
        {"asin(2/3)", Math::asin(Real(Rational("2/3"))), "52714464323205332192"},
    };
    for (const Case& expected : cases) {
        const std::string text = expected.value.toDecimal(Precision::decimalPlaces(50'000, RoundingMode::TowardZero)).toString();
        Testing::expectEqual(std::string(expected.name) + " ..." + text.substr(text.size() - 20), std::string(expected.name) + " ..." + expected.lastPlaces);
    }
}

// Exact arguments of any size, and arguments that are only known within a wide interval.
TEST_CASE(ballFunctionsOfUnknownArgumentsEnd)
{
    const Ball wide(Value(), ErrorBound::powerOfTen(26));
    const SineAndCosine wave = sineAndCosineOf(wide, 30);
    Testing::expectTrue(wave.sine.magnitudeAbove().exponent() <= 0 && wave.cosine.magnitudeAbove().exponent() <= 0, "a sine is at most 1");
    Testing::expectThrows<InsufficientPrecision>([&] { (void)exponentialOf(wide, 30); }, "exp of an unknown number");
    Testing::expectThrows<InsufficientPrecision>([&] { (void)naturalLogarithmOf(wide, 30); }, "ln of an unknown number");
    Testing::expectThrows<InsufficientPrecision>([&] { (void)arctangentOf(wide, 30); }, "atan of an unknown number");
    Testing::expectThrows<std::overflow_error>([&] { (void)exponentialOf(Ball(tenToThe(30), ErrorBound::powerOfTen(26)), 30); }, "exp of a number that is certainly too large");
    Testing::expectTrue(holds(arctangentOf(Ball(tenToThe(60), ErrorBound::powerOfTen(26)), 30), Value::parse("1.5707963267948966192313216916397514420985846996875529104874722961539082031431044993140174126710585")), "atan of a large number");
}

TEST_CASE(ballArithmeticEnclosesExactResults)
{
    std::mt19937_64 random(99);
    for (int round = 0; round < 400; ++round) {
        // Two exact decimals and their exact combinations, against the balls of their rounded forms.
        const Value left = Value::parse((random() % 2 != 0 ? "-" : "") + randomDigits(random, 40) + "e" + std::to_string(static_cast<int>(random() % 40) - 20));
        const Value right = Value::parse((random() % 2 != 0 ? "-" : "") + randomDigits(random, 40) + "e" + std::to_string(static_cast<int>(random() % 40) - 20));
        const std::int64_t digits = 5 + static_cast<std::int64_t>(random() % 30);
        const Ball leftBall = Ball(left).rounded(digits);
        const Ball rightBall = Ball(right).rounded(digits);
        const auto encloses = [](const Ball& ball, const Value& exact) { return (exact - ball.mid()).absolute() <= ball.radius().asValue(); };
        Testing::expectTrue(encloses(leftBall, left) && encloses(rightBall, right), "rounding keeps the number in the ball");
        Testing::expectTrue(encloses(Ball::add(leftBall, rightBall, digits), left + right), "sum");
        Testing::expectTrue(encloses(Ball::subtract(leftBall, rightBall, digits), left - right), "difference");
        Testing::expectTrue(encloses(Ball::multiply(leftBall, rightBall, digits), left * right), "product");
        // The quotient to 80 digits is within 10^-79 of the exact one, far below the radius.
        const Ball quotient = Ball::divide(leftBall, rightBall, digits);
        const Value exactQuotient = Value::divide(left, right, 80);
        Testing::expectTrue((exactQuotient - quotient.mid()).absolute() <= quotient.radius().asValue() + tenToThe(exactQuotient.leadingDigitExponent() - 78), "quotient");
        Testing::expectTrue(settledDigits(quotient) >= digits - 3, "the quotient keeps its digits");
        if (!left.isNegative()) {
            const Ball root = Ball::squareRoot(leftBall, digits);
            const Value exactRoot = squareRootTruncated(left, 80).root;
            Testing::expectTrue((exactRoot - root.mid()).absolute() <= root.radius().asValue() + tenToThe(exactRoot.leadingDigitExponent() - 78), "root");
            Testing::expectTrue(settledDigits(root) >= digits - 3, "the root keeps its digits");
        }
    }
}

TEST_CASE(ballSignsAndDivisorsThatMayBeZero)
{
    const Ball aroundZero(Value::parse("1e-10"), ErrorBound(1.0, -9));
    Testing::expectTrue(!aroundZero.sign().has_value(), "a ball around zero has no sign");
    Testing::expectTrue(Ball(Value::parse("-3")).sign() == -1 && Ball(Value()).sign() == 0, "exact signs");
    Testing::expectTrue(Ball(Value::parse("1e-10"), ErrorBound(9.0, -12)).sign() == 1, "a ball above zero");
    Testing::expectThrows<InsufficientPrecision>([&] { (void)Ball::divide(Ball(integerValue(1)), aroundZero, 20); }, "a divisor that may be zero");
    Testing::expectThrows<std::domain_error>([] { (void)Ball::divide(Ball(integerValue(1)), Ball(), 20); }, "the exact zero divisor");
    Testing::expectThrows<InsufficientPrecision>([&] { (void)naturalLogarithmOf(aroundZero, 20); }, "the logarithm of a ball around zero");
    Testing::expectThrows<std::domain_error>([] { (void)naturalLogarithmOf(Ball(integerValue(-2)), 20); }, "the logarithm of a negative number");
    Testing::expectThrows<std::domain_error>([] { (void)naturalLogarithmOf(Ball(), 20); }, "the logarithm of zero");
    Testing::expectThrows<std::domain_error>([] { (void)Ball::squareRoot(Ball(integerValue(-2)), 20); }, "the root of a negative number");
    Testing::expectThrows<std::overflow_error>([] { (void)exponentialOf(Ball(Value::parse("1e18")), 20); }, "an exponential out of range");
    Testing::expectTrue(naturalLogarithmOf(Ball(integerValue(1)), 30).isExact(), "ln(1) is exactly zero");
    Testing::expectTrue(exponentialOf(Ball(), 30).isExact(), "exp(0) is exactly one");
    // The root of a ball around zero stays around zero.
    const Ball root = Ball::squareRoot(aroundZero, 20);
    Testing::expectTrue(root.lowerEnd() <= Value() && root.upperEnd() >= Value::parse("3.3e-5"), "the root of a ball around zero");
}

TEST_CASE(numbersBesideABoundaryAreRoundedAsTheyAre)
{
    // As a number that is really there, at 10^-40 of the boundary.
    const Value distance = Value::parse("1e-40");
    for (const char* text : {"0", "1", "-1", "0.5", "-0.5", "2.5", "9.995", "-99.95", "100", "-1000", "0.001", "-0.0095", "12345.675"}) {
        const Value boundary = Value::parse(text);
        for (std::int64_t count = -4; count <= 12; ++count) {
            for (int mode = 0; mode < 7; ++mode) {
                std::vector<Precision> precisions{Precision::decimalPlaces(count, static_cast<RoundingMode>(mode))};
                if (count > 0 && !boundary.isZero()) {
                    precisions.push_back(Precision::significantDigits(count, static_cast<RoundingMode>(mode)));
                }
                for (const Precision& precision : precisions) {
                    const std::string context = std::string(text) + ", " + std::to_string(count) + ", mode " + std::to_string(mode);
                    Testing::expectTrue(roundedBeside(boundary, 1, precision) == Value::add(boundary, distance).rounded(precision), "above " + context);
                    Testing::expectTrue(roundedBeside(boundary, -1, precision) == Value::subtract(boundary, distance).rounded(precision), "below " + context);
                    Testing::expectTrue(roundedBeside(boundary, 0, precision) == boundary.rounded(precision), "on " + context);
                }
            }
        }
    }
}

TEST_CASE(exactRootsAreFoundAndNothingElse)
{
    std::mt19937_64 random(8);
    for (int round = 0; round < 400; ++round) {
        const std::uint64_t degree = 2 + random() % 9;
        const auto power = static_cast<std::int64_t>(degree);
        const Value root = shifted(Value::parse(randomDigits(random, 1 + random() % 90)), static_cast<std::int64_t>(random() % 41) - 20);
        const Value raised = root.raisedTo(power);
        const std::optional<Value> found = exactRoot(raised, degree);
        Testing::expectTrue(found && *found == root, "the root of a power");
        Testing::expectTrue(!exactRoot(shifted(raised, 1), degree), "ten times a power");
        const Value neighbour = raised + tenToThe(lowestDigitPower(raised.magnitude()) - static_cast<std::int64_t>(random() % 3));
        const std::optional<Value> ofNeighbour = exactRoot(neighbour, degree);
        Testing::expectTrue(!ofNeighbour || ofNeighbour->raisedTo(power) == neighbour, "the neighbour of a power");
    }
}

// The digits asked fit in a limb, or do not, and the number has more or fewer of them.
TEST_CASE(squareRootsAreCutAfterAnyDigit)
{
    std::mt19937_64 random(29);
    for (int round = 0; round < 40'000; ++round) {
        std::string text = std::to_string(1 + random() % 9);
        for (std::uint64_t left = random() % (random() % 3 == 0 ? 60 : 20); left != 0; --left) {
            text += static_cast<char>('0' + (random() % 5 == 0 ? 0 : random() % 10));
        }
        Value number = Value::parse(text + "e" + std::to_string(static_cast<std::int64_t>(random() % 90) - 45));
        if (random() % 4 == 0) {
            number = number * number;
        }
        const auto digits = static_cast<std::int64_t>(1 + random() % 40);
        const TruncatedRoot root = squareRootTruncated(number, digits);
        const std::int64_t lastPower = floorDiv(number.leadingDigitExponent(), 2) - digits + 1;
        const Value next = root.root + tenToThe(lastPower);
        const Value square = root.root * root.root;
        if (square > number || next * next <= number || root.isExact != (square == number) || root.root != root.root.keepDigitsAtOrAbove(lastPower)) {
            Testing::fail(std::format("the square root of {} to {} digits is {}", number.toString(true), digits, root.root.toString(true)));
        }
    }
}

TEST_CASE(integerRootsAreExactFloors)
{
    std::mt19937_64 random(5);
    for (int round = 0; round < 300; ++round) {
        const Value root = Value::parse(randomDigits(random, 1 + random() % 120));
        const Value square = root * root;
        const IntegerRoot ofSquare = integerSquareRoot(square);
        Testing::expectTrue(ofSquare.isExact && ofSquare.root == root, "the root of a square");
        const IntegerRoot below = integerSquareRoot(square - integerValue(1));
        Testing::expectTrue(below.isExact == (root == integerValue(1)) && below.root == root - integerValue(1), "the root below a square");
        const IntegerRoot above = integerSquareRoot(square + integerValue(1));
        Testing::expectTrue(!above.isExact && above.root == root, "the root above a square");

        const std::uint64_t degree = 3 + random() % 9;
        const Value base = Value::parse(randomDigits(random, 1 + random() % 25));
        const Value power = base.raisedTo(static_cast<std::int64_t>(degree));
        const IntegerRoot ofPower = integerRoot(power, degree);
        Testing::expectTrue(ofPower.isExact && ofPower.root == base, "the root of a power");
        const IntegerRoot belowPower = integerRoot(power - integerValue(1), degree);
        Testing::expectTrue(belowPower.isExact == (base == integerValue(1)) && belowPower.root == base - integerValue(1), "the root below a power");
        const IntegerRoot abovePower = integerRoot(power + integerValue(1), degree);
        Testing::expectTrue(!abovePower.isExact && abovePower.root == base, "the root above a power");
    }
    Testing::expectTrue(integerSquareRoot(Value()).isExact && integerSquareRoot(Value()).root.isZero(), "the root of zero");
    Testing::expectTrue(integerRoot(integerValue(1), 1000).root == integerValue(1), "a high root of one");
    Testing::expectTrue(integerRoot(integerValue(1000), 1000).root == integerValue(1), "a root higher than the number is long");
    Testing::expectTrue(integerRoot(Value::parse("1e3000"), 1000).root == integerValue(1000) && integerRoot(Value::parse("1e3000"), 1000).isExact, "the thousandth root of 10^3000");
    Testing::expectTrue(integerSquareRoot(Value::parse("1e2000")).root == Value::parse("1e1000"), "the root of 10^2000");
    Testing::expectTrue(integerSquareRoot(Value::parse("999999999999999999999999999999999999")).root == Value::parse("999999999999999999"), "the largest two limbs");
}

TEST_CASE(piHasItsKnownDigits)
{
    // The digits 991 to 1000 after the point are 2164201989, and the Feynman point (six nines) starts at 762.
    const Ball pi = piBall(1010);
    const std::string text = pi.mid().toString();
    Testing::expectEqual(text.substr(0, 52), std::string("3.14159265358979323846264338327950288419716939937510"));
    Testing::expectEqual(text.substr(2 + 761, 6), std::string("999999"));
    Testing::expectEqual(text.substr(2 + 990, 10), std::string("2164201989"));
    Testing::expectTrue(settledDigits(pi) >= 1008, "pi is settled to the digits asked");
    // Fewer digits come from the same value.
    Testing::expectTrue(holds(piBall(20), Value::parse(text.substr(0, 140))), "a shorter pi holds the longer one");
}
