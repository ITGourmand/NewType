#include "NewType/NewMath.hpp"
#include "NewType/NumberExpression.hpp"

#include "tools/TestData.hpp"
#include "tools/Testing.hpp"

#include <cstdlib>
#include <fstream>
#include <string>

using namespace NewType;
using namespace NewType::Expressions;

namespace {

Number evaluate(std::string_view expression) { return evaluateToNumber(expression); }

std::string exactText(std::string_view expression) { return evaluate(expression).toString(); }

std::string firstCharactersOf(const Number& number, std::size_t count)
{
    const std::unique_ptr<TextStream> stream = number.giant().openTextStream();
    return readTextStreamPrefix(*stream, count);
}

std::string digitsOf(std::string_view expression, std::int64_t count)
{
    return evaluate(expression).toReal().toString(Precision::significantDigits(count));
}

}

TEST_CASE(numberExpressionDivisionStaysExact)
{
    Testing::expectEqual(exactText("1/3*3"), std::string("1")); // never 0.999...
    Testing::expectEqual(exactText("1/3 + 1/6"), std::string("1/2"));
    Testing::expectEqual(exactText("1/7 + 1/14"), std::string("3/14"));
    Testing::expectEqual(exactText("10/3*3"), std::string("10"));
    Testing::expectEqual(exactText("(1/3)^40"), std::string("1/12157665459056928801"));
    Testing::expectEqual(exactText("2^-3"), std::string("1/8"));
    Testing::expectEqual(exactText("(2/3)^-2"), std::string("9/4"));
    Testing::expectEqual(exactText("0.1 + 0.2"), std::string("3/10"));
    Testing::expectEqual(exactText("-7/2 % 1"), std::string("-1/2"));
    Testing::expectEqual(exactText("7 % 3"), std::string("1"));
    Testing::expectEqual(exactText("-2^2"), std::string("-4"));
    Testing::expectEqual(exactText("1/3 - 1/3"), std::string("0"));
    Testing::expectEqual(evaluate("1/7").rational().toRepeatingNotation(), std::string("0.(142857)"));
}

TEST_CASE(numberExpressionExactFunctionsStayExact)
{
    Testing::expectEqual(exactText("abs(-1/3)"), std::string("1/3"));
    Testing::expectEqual(exactText("sign(-5/7)"), std::string("-1"));
    Testing::expectEqual(exactText("floor(-7/2)"), std::string("-4"));
    Testing::expectEqual(exactText("ceil(-7/2)"), std::string("-3"));
    Testing::expectEqual(exactText("trunc(-7/2)"), std::string("-3"));
    Testing::expectEqual(exactText("round(7/2)"), std::string("4"));
    Testing::expectEqual(exactText("round(2.567, 2)"), std::string("257/100"));
    Testing::expectEqual(exactText("round(1/3, 4)"), std::string("3333/10000"));
    Testing::expectEqual(exactText("round(1234.5, -2)"), std::string("1200"));
    Testing::expectEqual(exactText("min(1/3, 1/4, 2/5)"), std::string("1/4"));
    Testing::expectEqual(exactText("max(1/3, 1/4, 2/5)"), std::string("2/5"));
    Testing::expectEqual(exactText("pow(2/3, 3)"), std::string("8/27"));
    Testing::expectEqual(exactText("log10(1000)"), std::string("3"));
    Testing::expectEqual(exactText("log10(0.001)"), std::string("-3"));
}

TEST_CASE(numberExpressionIrrationalResultsKeepTheirExactForm)
{
    Testing::expectEqual(exactText("sqrt(2)^2"), std::string("2"));
    Testing::expectEqual(exactText("sqrt(8)"), std::string("2*sqrt(2)"));
    Testing::expectEqual(exactText("2^0.5"), std::string("sqrt(2)"));
    Testing::expectEqual(exactText("2^(1/3) * 4^(1/3)"), std::string("2"));
    Testing::expectEqual(exactText("sin(pi/6)"), std::string("1/2"));
    Testing::expectEqual(exactText("cos(pi/3) + sin(pi/6)"), std::string("1"));
    Testing::expectEqual(exactText("tan(pi/4)"), std::string("1"));
    Testing::expectEqual(exactText("exp(ln(3))"), std::string("3"));
    Testing::expectEqual(exactText("ln(e^5)"), std::string("5"));
    Testing::expectEqual(exactText("log(8, 2)"), std::string("3"));
    Testing::expectEqual(exactText("log2(1/8)"), std::string("-3"));
    Testing::expectEqual(exactText("4 atan(1)"), std::string("pi"));
    Testing::expectEqual(exactText("asin(1/2) + acos(1/2)"), std::string("pi/2"));
    Testing::expectEqual(exactText("tau - 2pi"), std::string("0"));
    Testing::expectEqual(exactText("1/(1 + sqrt(2)) - (sqrt(2) - 1)"), std::string("0"));
    Testing::expectEqual(exactText("round(sqrt(2), 4)"), std::string("7071/5000"));
    Testing::expectEqual(exactText("floor(10 pi)"), std::string("31"));
    Testing::expectEqual(exactText("sqrt(2) % 1 - (sqrt(2) - 1)"), std::string("0"));
    Testing::expectEqual(exactText("max(sqrt(2), 1.41, 7/5)"), std::string("sqrt(2)"));
    Testing::expectEqual(exactText("root(32, 5) + cbrt(27)"), std::string("5"));
    Testing::expectEqual(exactText("sinh(0) + cosh(0) + tanh(0)"), std::string("1"));
    Testing::expectTrue(evaluate("sqrt(2)").isReal() && evaluate("sqrt(4)").isRational() && evaluate("pi - pi").isRational(), "the simplest representation is kept");
    Testing::expectEqual(digitsOf("sqrt(2)", 30), std::string("1.41421356237309504880168872421"));
    Testing::expectEqual(digitsOf("e^pi - pi", 20), std::string("19.999099979189475767"));
    Testing::expectEqual(digitsOf("sin(1) + cos(1)", 25), std::string("1.381773290676036224053439"));

    // The exact form of a result is an expression that gives the same result back.
    for (const char* expression : {"sqrt(8)", "pi/6 + sqrt(3)/2", "1/(1 + pi)", "sin(1)^2 cos(2) / 3", "exp(sqrt(2)) - e^3", "2^(1/3) + 5^(2/3)", "ln(2) + ln(3)/7",
             "sqrt(1 + sqrt(2))", "atan(2) - asin(1/3)", "(1 + pi + e)^3", "sin(pi/7) cos(pi/9)", "exp(pi ln(2))", "1/sqrt(pi)", "root(2, 10) sqrt(2)", "sin(pi/5)"}) {
        const Number value = evaluate(expression);
        const Number again = evaluate(value.toString());
        Testing::expectTrue(value.isReal() && Number::compare(value, again) == 0, expression);
    }
}

TEST_CASE(numberExpressionErrorsPropagate)
{
    Testing::expectThrows<std::domain_error>([&] { (void)(evaluate("1/0")); }, "evaluate(\"1/0\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(evaluate("5 % 0")); }, "evaluate(\"5 % 0\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(evaluate("0^-1")); }, "evaluate(\"0^-1\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(evaluate("sqrt(-1)")); }, "evaluate(\"sqrt(-1)\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(evaluate("ln(0)")); }, "evaluate(\"ln(0)\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(evaluate("tan(pi/2)")); }, "evaluate(\"tan(pi/2)\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(evaluate("1/(sqrt(2) - sqrt(2))")); }, "evaluate(\"1/(sqrt(2) - sqrt(2))\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(evaluate("(-8)^(1/3)")); }, "evaluate(\"(-8)^(1/3)\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(evaluate("sin(1, 2)")); }, "evaluate(\"sin(1, 2)\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(evaluate("nosuch(1)")); }, "evaluate(\"nosuch(1)\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(evaluate("max()")); }, "evaluate(\"max()\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(evaluate("round(1, 2, 3)")); }, "evaluate(\"round(1, 2, 3)\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(evaluate("round(1, 1/2)")); }, "evaluate(\"round(1, 1/2)\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(evaluate("root(2, 0)")); }, "evaluate(\"root(2, 0)\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(evaluate("root(2, 1.5)")); }, "evaluate(\"root(2, 1.5)\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(evaluate("1 +")); }, "evaluate(\"1 +\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(evaluate("1 < 2")); }, "a condition where a number is asked");
}

TEST_CASE(numberExpressionNumbersAreReadExactly)
{
    Testing::expectEqual(exactText("0.1"), std::string("1/10"));
    Testing::expectEqual(exactText("1e-3"), std::string("1/1000"));
    Testing::expectEqual(exactText("2.5E+2"), std::string("250"));
    Testing::expectEqual(exactText("2(1/3)"), std::string("2/3")); // implicit multiplication
}

TEST_CASE(numberExpressionTenToTheFortyToTheFortiethMinusOne)
{
    const Number result = evaluate("10**40**40-1");
    Testing::expectTrue(result.isGiant(), "result.isGiant()");
    Testing::expectEqual(firstCharactersOf(result, 60), std::string(60, '9'));
    const Integer exponent = Math::power(Integer(40), 40);
    Testing::expectTrue(result.giant().integerDigitCount() == exponent, "result.giant().integerDigitCount() == exponent");
    Testing::expectEqual(result.giant().digitAtPower(Integer(0)), 9);
    Testing::expectEqual(result.giant().digitAtPower(exponent), 0);
    Testing::expectThrows<std::length_error>([&] { (void)(result.toString()); }, "result.toString()"); // too long for a string: use the stream
}

TEST_CASE(numberExpressionHugePowersOfTenCombineWithoutBeingStored)
{
    Testing::expectEqual(firstCharactersOf(evaluate("10**40**40"), 8), std::string("10000000"));
    Testing::expectEqual(firstCharactersOf(evaluate("(10**40**40-1)/9"), 20), std::string(20, '1'));
    Testing::expectEqual(firstCharactersOf(evaluate("(10**40**40-1)/7"), 20), std::string("14285714285714285714"));
    Testing::expectEqual(firstCharactersOf(evaluate("(10**40**40-1)*7"), 8), std::string("69999999"));
    Testing::expectEqual(firstCharactersOf(evaluate("-(10**40**40)+1"), 6), std::string("-99999"));
    Testing::expectEqual(firstCharactersOf(evaluate("1e1000000000000000000000000 + 1"), 5), std::string("10000"));

    // 10^N * 10^N = 10^(2N): both operands are giants, the product is a power of ten.
    const Number square = evaluate("(10**40**40) * (10**40**40)");
    Testing::expectTrue(square.isGiant(), "square.isGiant()");
    Testing::expectTrue(square.exponentIfPowerOfTen().has_value(), "square.exponentIfPowerOfTen().has_value()");
    Testing::expectTrue(*square.exponentIfPowerOfTen() == Math::power(Integer(40), 40) * Integer(2), "the exponent of the square");
    Testing::expectEqual(exactText("(10**40**40) / (10**40**40)"), std::string("1"));
    Testing::expectEqual(exactText("10**40**40 - 10**40**40 + 7"), std::string("7")); // small again: back to a fraction
    Testing::expectEqual(exactText("(10**40**40 + 123) % 1000"), std::string("123"));
    Testing::expectEqual(exactText("(10**40**40 - 1) % 7"), std::string("3"));
    Testing::expectEqual(exactText("log10(10**40**40)"), Math::power(Integer(40), 40).toString());
    // Products and powers of sums, exact roots, quotients of a sum by itself.
    Testing::expectEqual(exactText("(10**40**40 - 1)^2 - (10**(2 * 40**40) - 2 * 10**40**40 + 1)"), std::string("0"));
    Testing::expectEqual(exactText("(10**40**40 - 1) * (10**40**40 + 1) - 10**(2 * 40**40)"), std::string("-1"));
    Testing::expectEqual(exactText("sqrt(4 * 10**40**40) - 2 * 10**(40**40 / 2)"), std::string("0"));
    Testing::expectEqual(exactText("cbrt(10**(3 * 40**40)) / 10**40**40"), std::string("1"));
    Testing::expectEqual(exactText("(10**40**40 - 1) / (10**40**40 - 1)"), std::string("1"));
    Testing::expectEqual(exactText("(3 * 10**40**40 - 3) / (10**40**40 - 1)"), std::string("3"));
    Testing::expectEqual(exactText("10**-40**40 * 10**40**40"), std::string("1"));
    Testing::expectEqual(exactText("2^(10^7) % 1000"), std::string("376"));
    Testing::expectEqual(exactText("(10**40**40 - 1) / (10**40**39 - 1) % 1000"), std::string("1")); // 40 powers of ten
    Testing::expectEqual(exactText("(10**40**40 - 1) / (10**40**39 - 1) * (10**40**39 - 1) - 10**40**40"), std::string("-1"));
    Testing::expectEqual(exactText("(10**40**40 + 5) % (10**40**39 - 1)"), std::string("6"));
}

TEST_CASE(numberExpressionHugeNumbersCompareAndRound)
{
    Testing::expectEqual(exactText("max(10**40**40, 10**40**39) - 10**40**40"), std::string("0"));
    Testing::expectEqual(exactText("min(10**40**40, 10**40**39) - 10**40**39"), std::string("0"));
    Testing::expectEqual(exactText("min(1, 10**40**40)"), std::string("1"));
    Testing::expectEqual(exactText("abs(-(10**40**40)) - 10**40**40"), std::string("0"));
    Testing::expectEqual(exactText("floor(10**40**40) - 10**40**40"), std::string("0"));
    Testing::expectEqual(exactText("sign(-(10**40**40))"), std::string("-1"));
    Testing::expectEqual(exactText("floor(10**40**40 / 3) * 3 - 10**40**40"), std::string("-1"));
    Testing::expectEqual(exactText("ceil(10**40**40 / 3) * 3 - 10**40**40"), std::string("2"));
    Testing::expectEqual(exactText("round(10**40**40 + 1/2) - 10**40**40"), std::string("1"));
    Testing::expectEqual(exactText("trunc(-(10**40**40) - 10**-40**40) + 10**40**40"), std::string("0"));
    Testing::expectEqual(exactText("floor(-(10**40**40) - 10**-40**40) + 10**40**40"), std::string("-1"));
    Testing::expectEqual(exactText("sign(10**-40**40)"), std::string("1"));
}

TEST_CASE(numberExpressionUnsupportedHugeOperationsExplainThemselves)
{
    Testing::expectThrows<std::invalid_argument>([&] { (void)(evaluate("sqrt(10**40**40 - 1)")); }, "a root that is not exact");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(evaluate("sqrt(10**(40**40 + 1))")); }, "the root of an odd power of ten");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(evaluate("sin(10**40**40)")); }, "the sine of a giant");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(evaluate("pi + 10**40**40")); }, "a giant plus an irrational number");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(evaluate("1 / (10**40**40 - 1)")); }, "a quotient that is not a sum of powers of ten");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(evaluate("(10**40**40) ^ 0.5")); }, "a fractional power of a giant");
    Testing::expectThrows<std::length_error>([&] { (void)(evaluate("3**(10**20)")); }, "evaluate(\"3**(10**20)\")"); // not a power of ten
    Testing::expectThrows<std::length_error>([&] { (void)(evaluate("10**10**40**40")); }, "an exponent that is a giant itself");
    // The limit counts the digits themselves: 2^1660964047 would have 500,000,000 of them.
    for (const auto& [text, digits] : {std::pair<const char*, const char*>{"3^(10^20)", "47712125471966243730"}, {"2^1660964048", "500000001"}, {"7^(10^9)", "845098041"}, {"(2/3)^-(10^10)", "7781512505"}, {"1.5^(10^9)", "778151251"}, {"99999^(10^8 + 100)", "500000066"}}) {
        try {
            (void)evaluate(text);
            Testing::fail(std::string(text) + " is not refused");
        } catch (const std::length_error& error) {
            Testing::expectEqual(std::string(error.what()), "Number: the result would have " + std::string(digits) + " digits; only powers of ten can be represented beyond 500000000 digits");
        }
    }
    // Whatever the exponent: powers of one, and of ten times something short.
    Testing::expectEqual(evaluate("(-1)^(10^30 + 1)").toExactString(), std::string("-1"));
    Testing::expectEqual(evaluate("(10^-7)^(10^30)").toExactString(), std::string("10^-7000000000000000000000000000000"));
}

// tests/data/ExactExpressions.txt: the same random expressions evaluated with Python's fractions.Fraction.
TEST_CASE(numberExpressionMatchesPythonFractions)
{
    const std::vector<Testing::DataLine> lines = Testing::readTestData("ExactExpressions.txt");
    Testing::MismatchReport mismatches;
    for (const Testing::DataLine& line : lines) {
        const std::size_t tab = line.text.find('\t');
        const std::string expected = line.text.substr(0, tab);
        const std::string expression = line.text.substr(tab + 1);
        std::string actual;
        try {
            actual = exactText(expression);
        } catch (const std::exception& error) {
            actual = std::string("exception: ") + error.what();
        }
        if (actual != expected) {
            mismatches.record(line, actual, expected);
        }
    }
    Testing::expectTrue(lines.size() >= 3000, "the whole reference file was read");
    mismatches.expectNone();
}

// tests/data/RealExpressions.txt: random expressions with roots, powers, exponentials, logarithms and trigonometry,
// whose value mpmath computed to 60 places (tests/tools/GenerateRealExpressions.py). The exact form of each result
// is also read back, and must be proven to be the same number.
TEST_CASE(numberExpressionMatchesMpmath)
{
    const std::vector<Testing::DataLine> lines = Testing::readTestData("RealExpressions.txt");
    const Decimal tolerance("6e-51");
    Testing::MismatchReport mismatches;
    std::size_t irrationalCount = 0;
    for (const Testing::DataLine& line : lines) {
        const std::size_t tab = line.text.find('\t');
        const std::string expected = line.text.substr(0, tab);
        const std::string expression = line.text.substr(tab + 1);
        std::string actual;
        try {
            const Number value = evaluate(expression);
            const Decimal rounded = value.toReal().toDecimal(Precision::decimalPlaces(50));
            actual = Math::abs(rounded - Decimal(expected)) < tolerance ? expected : rounded.toString();
            if (value.isReal()) {
                ++irrationalCount;
                if (Number::compare(value, evaluate(value.toString())) != 0) {
                    actual = "another number when its exact form is read back: " + value.toString();
                }
            }
        } catch (const std::exception& error) {
            actual = std::string("exception: ") + error.what();
        }
        if (actual != expected) {
            mismatches.record(line, actual, expected);
        }
    }
    Testing::expectTrue(lines.size() >= 2500, "the whole reference file was read");
    Testing::expectTrue(irrationalCount >= 1500, "most of the values are irrational");
    mismatches.expectNone();
}
