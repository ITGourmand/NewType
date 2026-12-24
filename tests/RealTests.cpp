// The exact real numbers: the forms that arithmetic keeps, the digits computed from them, the comparisons, and a
// random comparison of whole expressions against the floating point of the machine.

#include "NewType/Calculator.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/NumberExpression.hpp"
#include "NewType/Real.hpp"

#include "tools/Testing.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>
#include <string>
#include <vector>

using namespace NewType;

namespace {

Real fraction(std::int64_t numerator, std::int64_t denominator) { return Real(Rational(Integer(numerator), Integer(denominator))); }

std::string exactText(const Real& value) { return value.toExactString(); }

std::string digits(const Real& value, std::int64_t count) { return value.toString(Precision::significantDigits(count)); }

struct BothValues {
    Real exact;
    double approximate;
    // The largest number met on the way, which bounds what the machine loses in cancellations.
    double largest;
    std::string text;
};

BothValues combined(Real exact, double approximate, const BothValues& left, const BothValues* right, const std::string& text)
{
    const double largest = std::max({std::fabs(approximate), left.largest, right != nullptr ? right->largest : 0.0});
    return {std::move(exact), approximate, largest, text};
}

// A random expression built at the same time as an exact number and as a double.
BothValues randomExpression(std::mt19937_64& random, int depth)
{
    const auto leaf = [&]() -> BothValues {
        switch (random() % 6) {
        case 0:
            return {Math::pi(), 3.141592653589793, 3.2, "pi"};
        case 1:
            return {Math::e(), 2.718281828459045, 2.8, "e"};
        default: {
            const auto numerator = static_cast<std::int64_t>(random() % 13) - 4;
            const auto denominator = static_cast<std::int64_t>(random() % 4) + 1;
            const double value = static_cast<double>(numerator) / static_cast<double>(denominator);
            return {fraction(numerator, denominator), value, std::fabs(value), "(" + std::to_string(numerator) + "/" + std::to_string(denominator) + ")"};
        }
        }
    };
    if (depth == 0) {
        return leaf();
    }
    const BothValues left = randomExpression(random, depth - 1);
    const BothValues right = random() % 3 == 0 ? leaf() : randomExpression(random, depth - 1);
    switch (random() % 12) {
    case 0:
    case 1:
        return combined(left.exact + right.exact, left.approximate + right.approximate, left, &right, "(" + left.text + " + " + right.text + ")");
    case 2:
        return combined(left.exact - right.exact, left.approximate - right.approximate, left, &right, "(" + left.text + " - " + right.text + ")");
    case 3:
    case 4:
        return combined(left.exact * right.exact, left.approximate * right.approximate, left, &right, left.text + " * " + right.text);
    case 5:
        return combined(left.exact / right.exact, left.approximate / right.approximate, left, &right, left.text + " / " + right.text);
    case 6:
        // Away from zero, where the root of the machine keeps its digits.
        return combined(Math::sqrt(Math::abs(left.exact) + fraction(1, 3)), std::sqrt(std::fabs(left.approximate) + 1.0 / 3), left, nullptr, "sqrt(abs(" + left.text + ") + 1/3)");
    case 7:
        return combined(Math::sin(left.exact), std::sin(left.approximate), left, nullptr, "sin(" + left.text + ")");
    case 8:
        return combined(Math::cos(left.exact), std::cos(left.approximate), left, nullptr, "cos(" + left.text + ")");
    case 9:
        return combined(Math::exp(left.exact / Real(4)), std::exp(left.approximate / 4), left, nullptr, "exp(" + left.text + " / 4)");
    case 10:
        return combined(Math::ln(Math::abs(left.exact) + Real(1)), std::log(std::fabs(left.approximate) + 1), left, nullptr, "ln(abs(" + left.text + ") + 1)");
    default: {
        const auto exponent = static_cast<std::int64_t>(random() % 4);
        return combined(Math::power(left.exact, Real(exponent)), std::pow(left.approximate, static_cast<double>(exponent)), left, nullptr, "(" + left.text + ")^" + std::to_string(exponent));
    }
    }
}

}

TEST_CASE(realRadicalsKeepTheirExactForm)
{
    const Real two(2), three(3), one(1);
    Testing::expectEqual(exactText(Math::sqrt(two) * Math::sqrt(two)), std::string("2"));
    Testing::expectEqual(exactText(Math::sqrt(Real(8))), std::string("2*sqrt(2)"));
    Testing::expectEqual(exactText(Math::sqrt(two) * Math::sqrt(three)), std::string("sqrt(6)"));
    Testing::expectEqual(exactText(Math::sqrt(fraction(1, 2))), std::string("sqrt(2)/2"));
    Testing::expectEqual(exactText(Math::sqrt(fraction(4, 9))), std::string("2/3"));
    Testing::expectEqual(exactText(Math::sqrt(Real("1e40"))), std::string("100000000000000000000"));
    Testing::expectEqual(exactText(Math::power(one + Math::sqrt(two), two)), std::string("3 + 2*sqrt(2)"));
    Testing::expectEqual(exactText(one / (one + Math::sqrt(two))), std::string("sqrt(2) - 1"));
    Testing::expectEqual(exactText(one / (Math::sqrt(two) + Math::sqrt(three) + Math::sqrt(Real(5)))), std::string("sqrt(2)/4 - sqrt(30)/12 + sqrt(3)/6"));
    Testing::expectEqual(exactText(Math::cbrt(two) * Math::power(two, fraction(2, 3))), std::string("2"));
    Testing::expectEqual(exactText(Math::cbrt(Real(16))), std::string("2*cbrt(2)"));
    Testing::expectEqual(exactText(Math::cbrt(Real(-8))), std::string("-2"));
    Testing::expectEqual(exactText(Math::root(Real(32), 5)), std::string("2"));
    Testing::expectEqual(exactText(Math::root(Real(2), 5) * Math::sqrt(two)), std::string("root(128, 10)"));
    Testing::expectEqual(exactText(Math::power(Math::sqrt(one + Math::sqrt(two)), two)), std::string("1 + sqrt(2)"));
    Testing::expectEqual(exactText(Math::sqrt(one + Math::sqrt(two)) / Math::sqrt(one + Math::sqrt(two))), std::string("1"));
    Testing::expectEqual(exactText(Math::power(two, fraction(-1, 2))), std::string("sqrt(2)/2"));
    Testing::expectEqual(exactText(Math::power(Math::sqrt(two), Real(10))), std::string("32"));
    Testing::expectEqual(exactText(Math::sqrt(two) - Math::sqrt(two)), std::string("0"));
    Testing::expectTrue((Math::sqrt(two) - Math::sqrt(two)).isZero() && (Math::sqrt(two) * Math::sqrt(two)).isRational(), "exact zeros and rationals are recognised");
    Testing::expectThrows<std::domain_error>([] { (void)Math::sqrt(Real(-1)); }, "sqrt(-1)");
    Testing::expectThrows<std::domain_error>([] { (void)Math::root(Real(-16), 4); }, "an even root of a negative number");
    Testing::expectThrows<std::domain_error>([] { (void)Math::power(Real(-8), fraction(1, 3)); }, "a fractional power of a negative number");
    Testing::expectThrows<std::domain_error>([] { (void)(Real(1) / (Math::sqrt(Real(2)) - Math::sqrt(Real(2)))); }, "a division by an exact zero");
    Testing::expectThrows<std::domain_error>([] { (void)Math::power(Real(0), Real(-1)); }, "zero to a negative power");
}

TEST_CASE(powersOfSumsRememberTheirSum)
{
    const auto exact = [](const char* expression) { return Number(expression).toExactString(); };
    Testing::expectEqual(exact("sqrt((1 + pi)^2)"), std::string("1 + pi"));
    Testing::expectEqual(exact("sqrt((1 - pi)^2)"), std::string("pi - 1"));
    Testing::expectEqual(exact("cbrt((1 - pi)^3)"), std::string("1 - pi"));
    Testing::expectEqual(exact("((1 + pi)^4)^(1/4)"), std::string("1 + pi"));
    Testing::expectEqual(exact("((1 + pi)^4)^(1/2) - (1 + pi)^2"), std::string("0"));
    Testing::expectEqual(exact("1 / (1 + pi)^3"), std::string("1/(1 + pi)^3"));
    Testing::expectEqual(exact("(1 - pi)^3 / (1 - pi)^5"), std::string("1/(pi - 1)^2"));
    Testing::expectEqual(exact("(1 - pi)^4 / (1 - pi)^5"), std::string("-1/(pi - 1)"));
    Testing::expectEqual(exact("ln((1 - pi)^2)"), std::string("2*ln(pi - 1)"));
    Testing::expectEqual(exact("ln((2 + 2 pi)^3)"), std::string("3*ln(2) + 3*ln(1 + pi)"));
    Testing::expectEqual(exact("1 / ln(10)^2"), std::string("1/ln(10)^2"));
    Testing::expectEqual(exact("(ln(2) + pi) / ln(10)^6"), std::string("pi/ln(10)^6 + ln(2)/ln(10)^6"));
    Testing::expectThrows<std::domain_error>([] { (void)Number("sqrt((1 - pi)^3)"); }, "the root of a negative number");
    // A sum changed after its power was written out is another number.
    Testing::expectEqual(exact("sqrt((1 + pi)^2 + 1) - sqrt(2 + 2 pi + pi^2)"), std::string("0"));
    Testing::expectEqual(exact("sqrt((1 + pi)^2 * 4)"), std::string("2 + 2*pi"));
}

TEST_CASE(quotientsOfSumsLoseTheDivisorTheyHold)
{
    const auto exact = [](const char* expression) { return Number(expression).toExactString(); };
    Testing::expectEqual(exact("log10(1000 pi)"), std::string("3 + ln(pi)/ln(10)"));
    Testing::expectEqual(exact("log10(pi / 100)"), std::string("ln(pi)/ln(10) - 2"));
    Testing::expectEqual(exact("log10(200 pi)"), std::string("ln(200)/ln(10) + ln(pi)/ln(10)"));
    Testing::expectEqual(exact("(3 + 3 pi + sqrt(2)) / (1 + pi)"), std::string("3 + sqrt(2)/(1 + pi)"));
    Testing::expectEqual(exact("(2 + 2 pi + sqrt(2)) / sqrt(1 + pi)"), std::string("sqrt(2)/sqrt(1 + pi) + 2*sqrt(1 + pi)"));
    Testing::expectEqual(exact("exp(log10(1000 pi)) - e^3 exp(log10(pi))"), std::string("0"));
}

TEST_CASE(logarithmsOfIntegersAreWrittenAsOne)
{
    const auto exact = [](const char* expression) { return Number(expression).toExactString(); };
    Testing::expectEqual(exact("ln(2) - ln(3)"), std::string("-ln(3/2)"));
    Testing::expectEqual(exact("ln(2)/3 - ln(3)/2 + 1 - pi"), std::string("1 - pi - ln(27/4)/6"));
    Testing::expectEqual(exact("ln(6)/2 - pi ln(6)"), std::string("ln(6)/2 - pi*ln(6)"));
    Testing::expectEqual(exact("log(5, 1/6)"), std::string("-ln(5)/ln(6)"));
    Testing::expectEqual(exact("sqrt(ln(10))"), std::string("sqrt(ln(10))"));
    // Integers whose product has more than 64 bits stay apart.
    Testing::expectEqual(exact("ln(18446744073709551557) + ln(2)"), std::string("ln(2) + ln(18446744073709551557)"));
    for (const char* expression : {"ln(6)/2 - pi ln(6)", "1/ln(5/2) + sqrt(ln(15))", "ln(2)^2 ln(5) + ln(3)^3", "exp(pi ln(6)) + ln(7) sqrt(2) + ln(12)", "ln(2^70) + ln(3)"}) {
        const Number value(expression);
        Testing::expectTrue(Number(value.toExactString()).real().hasSameFormAs(value.real()), std::string(expression) + " is read back");
    }
}

TEST_CASE(realExponentialsAndLogarithmsUndoEachOther)
{
    const Real two(2), three(3), one(1);
    Testing::expectEqual(exactText(Math::exp(Math::ln(three))), std::string("3"));
    Testing::expectEqual(exactText(Math::ln(Math::exp(fraction(5, 2)))), std::string("5/2"));
    Testing::expectEqual(exactText(Math::exp(one) * Math::exp(two)), std::string("e^3"));
    Testing::expectEqual(exactText(Math::exp(Math::pi()) * Math::exp(-Math::pi())), std::string("1"));
    Testing::expectEqual(exactText(Math::ln(Real(6)) - Math::ln(two) - Math::ln(three)), std::string("0"));
    Testing::expectEqual(exactText(Math::ln(Real(12))), std::string("ln(12)"));
    Testing::expectEqual(exactText(Math::ln(fraction(1, 2))), std::string("-ln(2)"));
    Testing::expectEqual(exactText(Math::ln(Math::sqrt(two))), std::string("ln(2)/2"));
    Testing::expectEqual(exactText(Math::ln(one)), std::string("0"));
    Testing::expectEqual(exactText(Math::ln(Math::e())), std::string("1"));
    Testing::expectEqual(exactText(Math::exp(Real(0))), std::string("1"));
    Testing::expectEqual(exactText(Math::exp(Math::ln(two) * fraction(1, 2))), std::string("sqrt(2)"));
    Testing::expectEqual(exactText(Math::exp(Math::ln(one + Math::pi()))), std::string("1 + pi"));
    Testing::expectEqual(exactText(Math::ln(Math::exp(Math::pi() + one))), std::string("1 + pi"));
    Testing::expectEqual(exactText(Math::log10(Real(1000))), std::string("3"));
    Testing::expectEqual(exactText(Math::log10(fraction(1, 100))), std::string("-2"));
    Testing::expectEqual(exactText(Math::log2(fraction(1, 8))), std::string("-3"));
    Testing::expectEqual(exactText(Math::log(Real(8), Real(4))), std::string("3/2"));
    Testing::expectEqual(exactText(Math::log(Real(27), fraction(1, 3))), std::string("-3"));
    Testing::expectEqual(exactText(Math::power(Math::e(), two)), std::string("e^2"));
    Testing::expectEqual(exactText(Math::power(two, Math::pi())), std::string("exp(pi*ln(2))"));
    Testing::expectEqual(exactText(Math::power(Math::power(two, Math::pi()), one / Math::pi())), std::string("2"));
    Testing::expectEqual(exactText(Math::sinh(Math::ln(two))), std::string("3/4"));
    Testing::expectEqual(exactText(Math::cosh(Math::ln(two))), std::string("5/4"));
    Testing::expectEqual(exactText(Math::tanh(Math::ln(two))), std::string("3/5"));
    Testing::expectEqual(exactText(Math::sinh(Real(0))), std::string("0"));
    Testing::expectThrows<std::domain_error>([] { (void)Math::ln(Real(0)); }, "ln(0)");
    Testing::expectThrows<std::domain_error>([] { (void)Math::ln(Real(-2)); }, "ln(-2)");
    Testing::expectThrows<std::domain_error>([] { (void)Math::ln(Math::sqrt(Real(2)) - Real(2)); }, "the logarithm of a negative sum");
    Testing::expectThrows<std::domain_error>([] { (void)Math::log(Real(8), Real(1)); }, "a logarithm in base 1");
}

TEST_CASE(realTrigonometryAtTheKnownAngles)
{
    const Real pi = Math::pi();
    Testing::expectEqual(exactText(Math::sin(pi)), std::string("0"));
    Testing::expectEqual(exactText(Math::cos(pi)), std::string("-1"));
    Testing::expectEqual(exactText(Math::sin(pi / Real(6))), std::string("1/2"));
    Testing::expectEqual(exactText(Math::cos(pi / Real(6))), std::string("sqrt(3)/2"));
    Testing::expectEqual(exactText(Math::sin(pi / Real(4))), std::string("sqrt(2)/2"));
    Testing::expectEqual(exactText(Math::tan(pi / Real(4))), std::string("1"));
    Testing::expectEqual(exactText(Math::tan(pi / Real(3))), std::string("sqrt(3)"));
    Testing::expectEqual(exactText(Math::tan(pi / Real(6))), std::string("sqrt(3)/3"));
    Testing::expectEqual(exactText(Math::sin(pi / Real(12))), std::string("sqrt(6)/4 - sqrt(2)/4"));
    Testing::expectEqual(exactText(Math::cos(pi / Real(5))), std::string("1/4 + sqrt(5)/4"));
    Testing::expectEqual(exactText(Math::sin(Real(7) * pi / Real(6))), std::string("-1/2"));
    Testing::expectEqual(exactText(Math::cos(Real(-100) * pi)), std::string("1"));
    Testing::expectEqual(exactText(Math::sin(Real(1001) * pi / Real(2))), std::string("1"));
    Testing::expectEqual(exactText(Math::cos(pi / Real(7))), std::string("cos(pi/7)"));
    Testing::expectEqual(exactText(Math::sin(Real(5) * pi / Real(14))), std::string("cos(pi/7)"));
    Testing::expectEqual(exactText(Math::cos(Real(3) * pi / Real(7))), std::string("sin(pi/14)"));
    Testing::expectEqual(exactText(Math::power(Math::sin(pi / Real(7)), Real(2)) + Math::power(Math::cos(pi / Real(7)), Real(2))), std::string("1"));
    Testing::expectEqual(exactText(Math::sin(Real(-1))), std::string("-sin(1)"));
    Testing::expectEqual(exactText(Math::cos(Real(-1))), std::string("cos(1)"));
    Testing::expectEqual(exactText(Math::sin(Real(1) + pi)), std::string("-sin(1)"));
    Testing::expectEqual(exactText(Math::sin(Real(1) + pi / Real(2))), std::string("cos(1)"));
    Testing::expectEqual(exactText(Math::power(Math::sin(Real(1)), Real(2)) + Math::power(Math::cos(Real(1)), Real(2))), std::string("1"));
    Testing::expectEqual(exactText(Math::power(Math::cos(Real(2)), Real(4))), std::string("1 - 2*sin(2)^2 + sin(2)^4"));
    Testing::expectEqual(exactText(Math::tan(Real(1)) * Math::cos(Real(1))), std::string("sin(1)"));
    Testing::expectEqual(exactText(Math::atan(Real(1)) * Real(4)), std::string("pi"));
    Testing::expectEqual(exactText(Math::atan(Math::sqrt(Real(3)))), std::string("pi/3"));
    Testing::expectEqual(exactText(Math::atan(Real(-1))), std::string("-pi/4"));
    Testing::expectEqual(exactText(Math::asin(fraction(1, 2))), std::string("pi/6"));
    Testing::expectEqual(exactText(Math::asin(Real(-1))), std::string("-pi/2"));
    Testing::expectEqual(exactText(Math::acos(Real(-1))), std::string("pi"));
    Testing::expectEqual(exactText(Math::acos(fraction(1, 2))), std::string("pi/3"));
    Testing::expectEqual(exactText(Math::acos(Real(1))), std::string("0"));
    Testing::expectEqual(exactText(Math::asin(Math::sin(pi / Real(5)))), std::string("pi/5"));
    Testing::expectEqual(exactText(Math::asin(Math::sin(pi / Real(7)))), std::string("pi/7"));
    Testing::expectEqual(exactText(Math::acos(Math::cos(Real(9) * pi / Real(7)))), std::string("5*pi/7"));
    Testing::expectEqual(exactText(Math::atan(Math::tan(Real(6) * pi / Real(7)))), std::string("-pi/7"));
    Testing::expectThrows<std::domain_error>([&] { (void)Math::tan(pi / Real(2)); }, "tan(pi/2)");
    Testing::expectThrows<std::domain_error>([] { (void)Math::asin(Real(2)); }, "asin(2)");
    Testing::expectThrows<std::domain_error>([] { (void)Math::acos(fraction(-3, 2)); }, "acos(-3/2)");
}

TEST_CASE(realPowersWithLongExponentsStayShort)
{
    const Real power = Math::power(Real(10), Real(Rational("0.881373587")));
    Testing::expectEqual(exactText(power), std::string("10^(881373587/1000000000)"));
    Testing::expectEqual(digits(power, 20), std::string("7.6098060305070269777"));
    Testing::expectEqual(exactText(Math::power(Real(2), Real(Rational("100/101"))) * Math::power(Real(3), Real(Rational("100/101")))), std::string("6^(100/101)"));
    Testing::expectEqual(exactText(Math::power(Real(2), Real(Rational("50/101"))) / Math::power(Real(7), Real(Rational("99/101")))), std::string("7^(2/101)*2^(50/101)/7"));
    Testing::expectEqual(exactText(Math::power(Real(2), Real(Rational("5/7"))) * Math::power(Real(3), Real(Rational("2/7")))), std::string("root(288, 7)"));
}

TEST_CASE(realFunctionsUndoTheirInverses)
{
    const Real pi = Math::pi();
    Testing::expectEqual(exactText(Math::sin(Math::asin(fraction(1, 3)))), std::string("1/3"));
    Testing::expectEqual(exactText(Math::cos(Math::acos(fraction(-1, 3)))), std::string("-1/3"));
    Testing::expectEqual(exactText(Math::tan(Math::atan(Real(5)))), std::string("5"));
    Testing::expectEqual(exactText(Math::tan(Math::atan(pi))), std::string("pi"));
    Testing::expectEqual(exactText(Math::cos(Math::asin(fraction(1, 3)))), std::string("2*sqrt(2)/3"));
    Testing::expectEqual(exactText(Math::sin(Math::atan(Real(2)))), std::string("2*sqrt(5)/5"));
    Testing::expectEqual(exactText(Math::cos(Real(2) * Math::atan(fraction(1, 2)))), std::string("3/5"));
    Testing::expectEqual(exactText(Math::sin(Real(3) * Math::asin(fraction(1, 3)))), std::string("23/27"));
    Testing::expectEqual(exactText(Math::tan(Math::atan(fraction(1, 2)) + Math::atan(fraction(1, 3)))), std::string("1"));
    Testing::expectEqual(exactText(Math::sin(Real(4) * Math::atan(fraction(1, 2)) + Real(4) * Math::atan(fraction(1, 3)))), std::string("0"));
    Testing::expectEqual(exactText(Math::asin(Math::sin(Real(1)))), std::string("1"));
    Testing::expectEqual(exactText(Math::asin(Math::sin(Real(2)))), std::string("pi - 2"));
    Testing::expectEqual(exactText(Math::asin(Math::sin(Real(-5)))), std::string("2*pi - 5"));
    Testing::expectEqual(exactText(Math::acos(Math::cos(Real(5)))), std::string("2*pi - 5"));
    Testing::expectEqual(exactText(Math::acos(Math::cos(Real(100)))), std::string("32*pi - 100"));
    Testing::expectEqual(exactText(Math::atan(Math::tan(Real(1)))), std::string("1"));
    Testing::expectEqual(exactText(Math::atan(Math::tan(Real(2)))), std::string("2 - pi"));
    Testing::expectEqual(exactText(Math::atan(Real(1) / Math::tan(Real(1)))), std::string("pi/2 - 1"));
    Testing::expectEqual(exactText(Math::sqrt(Math::power(Math::sin(Real(1)), Real(2)))), std::string("sin(1)"));
    Testing::expectEqual(exactText(Math::sqrt(Math::power(Math::sin(Real(4)), Real(2)))), std::string("-sin(4)"));
    Testing::expectThrows<std::domain_error>([] { (void)Math::sqrt(Math::sin(Real(4))); }, "the root of a negative sine");
    Testing::expectThrows<std::domain_error>([] { (void)(Real(1) / Math::sin(Real(4) * Math::atan(fraction(1, 2)) + Real(4) * Math::atan(fraction(1, 3)))); }, "a hidden division by zero");
}

namespace {

struct NumberPair {
    const char* left;
    const char* right;
};

Real realOf(const char* expression) { return Expressions::evaluateToNumber(expression).toReal(); }

}

TEST_CASE(realEqualitiesAreProven)
{
    const NumberPair equalPairs[] = {
        // Nested roots.
        {"sqrt(3 + 2 sqrt(2))", "1 + sqrt(2)"},
        {"sqrt(5 + 2 sqrt(6))", "sqrt(2) + sqrt(3)"},
        {"sqrt(2 + sqrt(3))", "(sqrt(6) + sqrt(2)) / 2"},
        {"cbrt(2 + sqrt(5)) + cbrt(2 - sqrt(5))", "1"},
        {"cbrt(20 + 14 sqrt(2)) + cbrt(20 - 14 sqrt(2))", "4"},
        {"cbrt(cbrt(2) - 1)", "cbrt(1/9) - cbrt(2/9) + cbrt(4/9)"},
        {"sqrt(cbrt(28) - 3)", "(cbrt(98) - cbrt(28) - 1) / 3"},
        {"root(4, 4) root(9, 4)", "sqrt(6)"},
        {"sqrt(1 + 2 pi + pi^2)", "1 + pi"},
        {"cbrt(1 + 3 e + 3 e^2 + e^3)", "1 + e"},
        {"sqrt(1 + pi) sqrt(2 + pi)", "sqrt(2 + 3 pi + pi^2)"},
        {"sqrt(1 + pi) + sqrt(2 + pi)", "sqrt(3 + 2 pi + 2 sqrt(2 + 3 pi + pi^2))"},
        // The multiples of pi.
        {"cos(pi/7) - cos(2pi/7) + cos(3pi/7)", "1/2"},
        {"cos(pi/9) cos(2pi/9) cos(4pi/9)", "1/8"},
        {"sin(pi/18) sin(5pi/18) sin(7pi/18)", "1/8"},
        {"tan(3pi/11) + 4 sin(2pi/11)", "sqrt(11)"},
        {"16 cos(2pi/17)", "sqrt(17) - 1 + sqrt(34 - 2 sqrt(17)) + 2 sqrt(17 + 3 sqrt(17) - sqrt(34 - 2 sqrt(17)) - 2 sqrt(34 + 2 sqrt(17)))"},
        {"8 sin(pi/9)^3 + sqrt(3)", "6 sin(pi/9)"},
        // Trigonometry.
        {"sin(2)", "2 sin(1) cos(1)"},
        {"cos(3)", "4 cos(1)^3 - 3 cos(1)"},
        {"sin(sqrt(2) + ln(3))", "sin(sqrt(2)) cos(ln(3)) + cos(sqrt(2)) sin(ln(3))"},
        {"tan(3)", "(tan(1) + tan(2)) / (1 - tan(1) tan(2))"},
        {"tan(1/2)", "(1 - cos(1)) / sin(1)"},
        {"sin(1)^2 - sin(2)^2", "sin(3) sin(-1)"},
        {"asin(3/5) + asin(4/5)", "pi/2"},
        {"atan(pi) + atan(1/pi)", "pi/2"},
        {"atan(1/2) + atan(1/3)", "pi/4"},
        {"16 atan(1/5) - 4 atan(1/239)", "pi"},
        {"48 atan(1/18) + 32 atan(1/57) - 20 atan(1/239)", "pi"},
        {"2 atan(e) - atan(sinh(1))", "pi/2"},
        {"asin(sin(1) cos(2) + cos(1) sin(2))", "pi - 3"},
        // Exponentials and logarithms.
        {"ln(1 + sqrt(2)) + ln(sqrt(2) - 1)", "0"},
        {"ln(2 + sqrt(3))", "-ln(2 - sqrt(3))"},
        {"ln(1 + 2 pi + pi^2)", "2 ln(1 + pi)"},
        {"ln((1 + pi) (1 + e))", "ln(1 + pi) + ln(1 + e)"},
        {"exp(1 + ln(2))", "2 e"},
        {"2^ln(3)", "3^ln(2)"},
        {"exp(pi)^(1/pi)", "e"},
        {"cosh(1)^2 - sinh(1)^2", "1"},
        {"tanh(2)", "2 tanh(1) / (1 + tanh(1)^2)"},
        {"log(8, 4)", "3/2"},
        {"log10(2) + log10(5)", "1"},
        {"e^(pi + 1) / e^pi", "e"},
        // Quotients of sums, and the same number under two writings inside a function.
        {"1/(1 + pi) + 1/(1 - pi)", "2/(1 - pi^2)"},
        {"(pi^2 - 1) / (pi - 1)", "pi + 1"},
        {"cos(90558/(7 - sqrt(6)))", "cos(14742 + 2106 sqrt(6))"},
        {"ln(sin(2))", "ln(2) + ln(sin(1)) + ln(cos(1))"},
        {"exp(sin(2))", "exp(sin(1) cos(1))^2"},
        {"sin(1/(1 + pi) + 1/(1 - pi))", "sin(2/(1 - pi^2))"},
        {"sqrt(sin(2))", "sqrt(2 sin(1) cos(1))"},
    };
    const auto start = std::chrono::steady_clock::now();
    for (const NumberPair& pair : equalPairs) {
        std::string outcome = "proven";
        try {
            if (realOf(pair.left).compare(realOf(pair.right)) != 0) {
                outcome = "different";
            }
        } catch (const std::exception& error) {
            outcome = error.what();
        }
        Testing::expectEqual(std::string(pair.left) + " == " + pair.right + ": " + outcome, std::string(pair.left) + " == " + pair.right + ": proven");
    }
    // Proofs, not thousands of digits.
    Testing::expectTrue(std::chrono::steady_clock::now() - start < std::chrono::seconds(20), "the proofs are found quickly");
}

TEST_CASE(realNumbersThatAreAlmostEqualAreNotConfused)
{
    const NumberPair closePairs[] = {
        {"262537412640768743.999999999", "exp(pi sqrt(163))"},
        {"exp(pi sqrt(163))", "262537412640768744"},
        {"2143/22", "pi^4 + 1/10^6"},
        {"pi^4 + pi^5", "e^6"},
        {"sqrt(2)", "sqrt(2) + pi / 10^400"},
        {"1/2 - pi / 10^300", "cos(pi/7) - cos(2pi/7) + cos(3pi/7)"},
        {"16 atan(1/5) - 4 atan(1/239)", "pi + e / 10^500"},
        {"sqrt(3 + 2 sqrt(2)) - sqrt(5) / 10^1000", "1 + sqrt(2)"},
        {"ln(10^40)", "ln(10^40 + 1)"},
        {"sqrt(10^60) - 1/10^20", "sqrt(10^60 - 1/10^40)"},
        {"sin(1/10^50)", "1/10^50"},
        {"1", "cos(1/10^50) + 1/10^100"},
        {"atan(10^60)", "pi/2"},
        {"cbrt(2 + sqrt(5)) + cbrt(2 - sqrt(5)) - 1/10^200", "1"},
    };
    for (const NumberPair& pair : closePairs) {
        const Real left = realOf(pair.left);
        const Real right = realOf(pair.right);
        Testing::expectTrue(left < right && right > left && left != right, std::string(pair.left) + " < " + pair.right);
    }
}

// Numbers next to a short decimal, much nearer than the digits that a decision may take: the first digits below are the
// ones of Arb.
TEST_CASE(realTellsTheSideOfTheNearestDecimal)
{
    const struct {
        const char* expression;
        const char* digits;
    } cases[] = {
        {"1 + exp(-10^9)", "1e0"},
        {"1 - exp(-10^9)", "9.99999999999e-1"},
        {"exp(-10^9) - 1", "-9.99999999999e-1"},
        {"-1 - exp(-10^9)", "-1e0"},
        {"3 - exp(-exp(9))", "2.99999999999e0"},
        {"tanh(4000)", "9.99999999999e-1"},
        {"tanh(-4000)", "-9.99999999999e-1"},
        {"tanh(sinh(7)^4)", "9.99999999999e-1"},
        {"1 - tanh(4000)", "8.81403497797e-3475"},
        {"ln(1 + 10^-25)", "9.99999999999e-26"},
        {"exp(1 + exp(-10000)) - e", "3.08656515759e-4343"},
        {"atan(exp(10000)) - pi/2", "-1.13548386531e-4343"},
        {"1 - cos(exp(-10000))", "6.44661804195e-8687"},
        {"ln(1 + exp(-10000))", "1.13548386531e-4343"},
        {"sin(exp(-3000)) - exp(-3000)", "-3.72830660581e-3910"},
        {"sqrt(1 + exp(-10000)) - 1", "5.67741932657e-4344"},
        {"acos(1 - 10^-6000)", "1.41421356237e-3000"},
        {"acos(1 - 10^-6000) - sqrt(2) 10^-3000", "1.17851130197e-9001"},
    };
    for (const auto& [expression, digits] : cases) {
        const Decimal value = realOf(expression).toDecimal(Precision::significantDigits(12, RoundingMode::TowardZero));
        Testing::expectEqual(std::string(expression) + " = " + value.toString(true), std::string(expression) + " = " + digits);
    }
    const auto floorAndCeiling = [](const char* expression) { return realOf(expression).rounded(RoundingMode::Floor).toString() + " " + realOf(expression).rounded(RoundingMode::Ceiling).toString(); };
    Testing::expectEqual(floorAndCeiling("1 - exp(-10^9)") + ", " + floorAndCeiling("1 + exp(-10^9)"), std::string("0 1, 1 2"));
    Testing::expectTrue(realOf("tanh(4000)") < realOf("1") && realOf("-1") < realOf("tanh(-4000)"), "a hyperbolic tangent is never 1");
    Testing::expectEqual(exactText(realOf("tanh(1)")) + ", " + exactText(realOf("tanh(-1)")) + ", " + exactText(realOf("tanh(-1) + tanh(1)")), std::string("1 - 2/(1 + e^2), 2/(1 + e^2) - 1, 0"));
    Testing::expectTrue(realOf("tanh(4000)").toDouble() == 1 && realOf("1 + exp(-10^9)").toDouble() == 1, "the nearest double");
}

TEST_CASE(realHiddenRationalsAreFound)
{
    const auto rationalText = [](const char* expression) {
        const std::optional<Rational> rational = realOf(expression).asRational();
        return rational ? rational->toString() : std::string("none");
    };
    Testing::expectEqual(rationalText("cbrt(2 + sqrt(5)) + cbrt(2 - sqrt(5))"), std::string("1"));
    Testing::expectEqual(rationalText("cos(pi/7) - cos(2pi/7) + cos(3pi/7)"), std::string("1/2"));
    Testing::expectEqual(rationalText("sin(2) - 2 sin(1) cos(1)"), std::string("0"));
    Testing::expectEqual(rationalText("sin(2) - 2 sin(1) cos(1) - 355/113"), std::string("-355/113"));
    Testing::expectEqual(rationalText("(16 atan(1/5) - 4 atan(1/239)) / pi"), std::string("1"));
    Testing::expectEqual(rationalText("sin(1) cos(1) / (7 sin(2))"), std::string("1/14"));
    Testing::expectEqual(rationalText("123456.789 + sqrt(3 + 2 sqrt(2)) - sqrt(2)"), std::string("123457789/1000"));
    for (const char* irrational : {"sqrt(2)", "pi", "e^pi - pi", "sin(1)", "pi / 10^50", "10^50 pi", "1 + sqrt(2) / 10^40", "22/7 + sin(pi/5) / 10^30", "ln(2) / ln(3)"}) {
        Testing::expectEqual(std::string(irrational) + " " + rationalText(irrational), std::string(irrational) + " none");
    }
    // The language gives the rational itself.
    Testing::expectTrue(Expressions::evaluateToNumber("cbrt(2 + sqrt(5)) + cbrt(2 - sqrt(5))").isRational(), "a hidden 1");
    Testing::expectTrue(Expressions::evaluateToNumber("sin(2) - 2 sin(1) cos(1)").isZero(), "a hidden 0");
    // A value that sits on a rounding boundary is rounded from what it is.
    const Real quarter = Real(Rational("1/4")) + Math::sin(Real(2)) - Real(2) * Math::sin(Real(1)) * Math::cos(Real(1));
    Testing::expectEqual(quarter.toString(Precision::significantDigits(30)), std::string("0.25"));
    Testing::expectEqual(quarter.toString(Precision::significantDigits(1)), std::string("0.2"));
    Testing::expectEqual(quarter.toString(Precision::significantDigits(1, RoundingMode::HalfAwayFromZero)), std::string("0.3"));
    Testing::expectEqual(quarter.toString(Precision::decimalPlaces(2, RoundingMode::Floor)), std::string("0.25"));
    Testing::expectEqual((quarter + fraction(1, 4)).rounded(RoundingMode::HalfEven).toString(), std::string("0"));
    Testing::expectEqual(Math::floor(quarter + fraction(7, 4)).toString(), std::string("2"));
    Testing::expectEqual((Math::sin(Real(2)) - Real(2) * Math::sin(Real(1)) * Math::cos(Real(1))).toString(), std::string("0"));
    Testing::expectEqual(quarter.toDouble(), 0.25);
}

TEST_CASE(realAtomsAreShared)
{
    const Real first = Math::sin(Real(1)) + Math::exp(Math::sqrt(Real(2)));
    const Real second = Math::exp(Math::sqrt(Real(2))) + Math::sin(Real(1));
    Testing::expectTrue(first.hasSameFormAs(second), "the order of a sum does not matter");
    // The digits of an atom are computed once, whoever asks.
    const auto timeOf = [](const Real& value) {
        const auto start = std::chrono::steady_clock::now();
        (void)value.toString(Precision::significantDigits(3000));
        return std::chrono::steady_clock::now() - start;
    };
    const Real slow = Math::atan(Real(Rational("355/114")));
    const auto firstTime = timeOf(slow);
    const auto secondTime = timeOf(Math::atan(Real(Rational("355/114"))) + Real(1));
    Testing::expectTrue(secondTime * 2 < firstTime, "the second number reuses the digits of the first one");
}

TEST_CASE(realDigitsAreCorrectlyRounded)
{
    Testing::expectEqual(digits(Math::pi(), 50), std::string("3.1415926535897932384626433832795028841971693993751"));
    Testing::expectEqual(digits(Math::e(), 50), std::string("2.7182818284590452353602874713526624977572470937"));
    Testing::expectEqual(digits(Math::sqrt(Real(2)), 40), std::string("1.41421356237309504880168872420969807857"));
    Testing::expectEqual(digits(Math::exp(Math::pi()) - Math::pi(), 30), std::string("19.9990999791894757672664429847"));
    Testing::expectEqual(digits(Math::sin(Real("1e30")), 30), std::string("-0.090116901912138058030386428953"));
    Testing::expectEqual(digits(Math::power(Real(2), Math::pi()), 30), std::string("8.82497782707628762385642960421"));
    Testing::expectEqual(digits(Math::sin(Math::pi() / Real(7)), 30), std::string("0.433883739117558120475768332848"));
    Testing::expectEqual(digits(fraction(2, 3), 5), std::string("0.66667"));
    // Every mode, on a number that is not a tie.
    const Real root = Math::sqrt(Real(2));
    Testing::expectEqual(root.toString(Precision::decimalPlaces(4, RoundingMode::Floor)), std::string("1.4142"));
    Testing::expectEqual(root.toString(Precision::decimalPlaces(4, RoundingMode::Ceiling)), std::string("1.4143"));
    Testing::expectEqual((-root).toString(Precision::decimalPlaces(4, RoundingMode::Floor)), std::string("-1.4143"));
    Testing::expectEqual((-root).toString(Precision::decimalPlaces(4, RoundingMode::TowardZero)), std::string("-1.4142"));
    Testing::expectEqual(root.toString(Precision::decimalPlaces(0)), std::string("1"));
    Testing::expectEqual(root.toString(Precision::decimalPlaces(-1)), std::string("0"));
    Testing::expectEqual(root.toString(Precision::decimalPlaces(-1, RoundingMode::Ceiling)), std::string("10"));
    // A long run of nines after the digits asked for: 1 - 10^-60 + pi * 10^-90.
    const Real nearOne = Real(1) - Real("1e-60") + Math::pi() * Real("1e-90");
    Testing::expectEqual(digits(nearOne, 30), std::string("1"));
    Testing::expectEqual(nearOne.toString(Precision::significantDigits(30, RoundingMode::Floor)), "0." + std::string(30, '9'));
    Testing::expectEqual(nearOne.toString(Precision::decimalPlaces(62, RoundingMode::Floor)), "0." + std::string(60, '9'));
    Testing::expectEqual(nearOne.toString(Precision::decimalPlaces(92, RoundingMode::Floor)), "0." + std::string(60, '9') + std::string(29, '0') + "314");
    Testing::expectNear(Math::sqrt(Real(2)).toDouble(), 1.4142135623730951, 0);
    Testing::expectNear(Math::pi().toDouble(), 3.141592653589793, 0);
    Testing::expectEqual(Math::floor(Math::pi() * Real("1e20")).toString(), std::string("314159265358979323846"));
    Testing::expectEqual(Math::floor(-Math::pi()).toString(), std::string("-4"));
    Testing::expectEqual(Math::ceil(-Math::pi()).toString(), std::string("-3"));
    Testing::expectEqual(Math::trunc(-Math::pi()).toString(), std::string("-3"));
    Testing::expectEqual(Math::e().rounded(RoundingMode::HalfEven).toString(), std::string("3"));
}

// A Real shows 50 digits, and no zero in the place of a digit that it leaves out.
TEST_CASE(realTextsShowNoFalseZero)
{
    const Integer tenToTheSixtieth = Math::power(10, 60);
    Testing::expectEqual(Math::sqrt(Real(2)).toString(), std::string("1.4142135623730950488016887242096980785696718753769"));
    Testing::expectEqual((Math::sqrt(Real(2)) * tenToTheSixtieth).toString(), std::string("1.4142135623730950488016887242096980785696718753769e60"));
    Testing::expectEqual((Math::sqrt(Real(2)) * Math::power(10, 49)).toString(), std::string("14142135623730950488016887242096980785696718753769"));
    Testing::expectEqual((-Math::sqrt(Real(2)) * Math::power(10, 50)).toString(), std::string("-1.4142135623730950488016887242096980785696718753769e50"));
    Testing::expectEqual((Math::sqrt(Real(2)) / Math::power(10, 5)).toString(), std::string("0.000014142135623730950488016887242096980785696718753769"));
    // An integer is written in full.
    const std::string everyDigit = "1606938044258990275541962092341162602522202993782792835301376";
    Testing::expectEqual(Real(Math::power(2, 200)).toString(), everyDigit);
    Testing::expectEqual(Math::sqrt(Math::power(2, 400)).toString(), everyDigit);
    Testing::expectEqual((Math::sqrt(Real(2)) * Math::sqrt(Real(2)) * Math::power(2, 199)).toString(), everyDigit);
    Testing::expectEqual(Real(tenToTheSixtieth).toString(), "1" + std::string(60, '0'));
    Testing::expectEqual(Real(0).toString() + Real(-7).toString(), std::string("0-7"));
    Testing::expectEqual((Real(tenToTheSixtieth) + 0.5).toString(), std::string("1e60"));
    Testing::expectEqual((Real(1) / 3 * tenToTheSixtieth).toString(), std::string("3.3333333333333333333333333333333333333333333333333e59"));
    // The precision asked is the one written.
    Testing::expectEqual((Math::sqrt(Real(2)) * tenToTheSixtieth).toString(Precision::significantDigits(5)), "14142" + std::string(56, '0'));
    Testing::expectEqual(Real(123'456).toString(Precision::significantDigits(2)), std::string("120000"));
    std::ostringstream output;
    output << Math::sqrt(Real(2)) * tenToTheSixtieth << ' ' << Real(Math::power(2, 200));
    Testing::expectEqual(output.str(), "1.4142135623730950488016887242096980785696718753769e60 " + everyDigit);
}

TEST_CASE(realFunctionsOfLargeArgumentsHaveTheirDigits)
{
    // Values of mpmath. The last arguments are differences of numbers of 41 digits that agree on all of them.
    struct Case {
        const char* expression;
        const char* digits;
    };
    static constexpr Case cases[] = {
        {"sin(40^40 - 1)", "0.437442840037866652537334092911505658052"},
        {"cos(3^100)", "-0.2309698203305426619095924425576310456469"},
        {"tan(10^100 - 1)", "-0.7115445525161554192866208520382016332583"},
        {"sin(10^5000 - 1)", "0.9828624210099308531802932958221146102531"},
        {"sin(2^10000)", "-0.6104079172368957994326309785211938065874"},
        {"sin(exp(100))", "0.1421981236582386377724503064786852563347"},
        {"10^40 pi - 31415926535897932384626433832795028841971", "0.69399375105820974944592307816406286209"},
        {"exp(10^40 pi - 31415926535897932384626433832795028841971)", "2.001693857880420723862313094007176890077"},
        {"cosh(10^40 pi - 31415926535897932384626433832795028841971)", "1.250635375875570605051854275138816227003"},
        {"2^(10^40 pi - 31415926535897932384626433832795028841971)", "1.617755689502449545710293083132973479321"},
    };
    for (const Case& expected : cases) {
        Testing::expectEqual(Number(expected.expression).toDecimal(Precision::significantDigits(40)).toString(), std::string(expected.digits));
    }
    Testing::expectEqual(Number("exp(10^12 ln(2))").toDecimal(Precision::significantDigits(20)).toString(true), std::string("9.5762442314927432848e301029995663"));
    Testing::expectEqual(Number("sin(10^30 pi)").toExactString(), std::string("0"));
    // Differences that need as many digits as their terms have before the point.
    Testing::expectEqual(Number("(10^20000 pi) % 1").toDecimal(Precision::significantDigits(30, RoundingMode::TowardZero)).toString(), std::string("0.20385653909910477594141321543284406250301802757169").substr(0, 32));
    Testing::expectEqual(Number("10^20000 e % 7").toDecimal(Precision::significantDigits(5)), Number("7 (10^20000 e / 7 - floor(10^20000 e / 7))").toDecimal(Precision::significantDigits(5)));
    Testing::expectTrue(Number("floor(10^5000 sqrt(2))") < Number("10^5000 sqrt(2)"), "below its floor");
    Testing::expectThrows<std::overflow_error>([] { (void)Number("exp(10^40 pi)").toDecimal(); }, "exp(10^40 pi)");
}

// The terms far below the largest one are read to a few digits: pi and e are not computed to a million digits here.
TEST_CASE(sumsOfVeryDifferentTermsNeedFewDigits)
{
    Testing::expectEqual(Number("10^1000000 - pi").toDecimal(Precision::significantDigits(20, RoundingMode::TowardZero)).toString(true), std::string("9.9999999999999999999e999999"));
    Testing::expectEqual(Number("10^1000000 + pi").toDecimal(Precision::significantDigits(20, RoundingMode::Ceiling)).toString(true), std::string("1.0000000000000000001e1000000"));
    Testing::expectEqual((Number("10^1000000 + pi") - Number("10^1000000")).toDecimal(Precision::significantDigits(10)).toString(), std::string("3.141592654"));
    Testing::expectEqual(Number("(10^500000 + pi + sqrt(2)) % 1").toDecimal(Precision::decimalPlaces(12)).toString(), std::string("0.555806215963"));
    const auto toPlaces = [](const char* text, std::int64_t places) { return Number(text).toDecimal(Precision::decimalPlaces(places, RoundingMode::TowardZero)); };
    Testing::expectEqual(toPlaces("sqrt(2) * 10^3000 + sin(1) + 10^-3000 pi", 3010), (toPlaces("sqrt(2) * 10^3000", 3030) + toPlaces("sin(1)", 3030) + toPlaces("10^-3000 pi", 3030)).rounded(Precision::decimalPlaces(3010, RoundingMode::TowardZero)));
    Testing::expectTrue(Number("10^400000 - e") < Number("10^400000 - 2.718281828459045235360287471352662497757247093699959574966967627724076630353547594571382178525"), "a difference far below the digits before the point");
    Testing::expectEqual(Math::floor(Number("10^300000 - 1/pi")).toExactString(), (Number("10^300000") - 1).toExactString());
}

TEST_CASE(realComparisonsAreExactOrRefuseToGuess)
{
    const Real two(2);
    Testing::expectTrue(Math::sqrt(two) < fraction(3, 2) && Math::sqrt(two) > fraction(7, 5), "sqrt(2) between 7/5 and 3/2");
    Testing::expectTrue(Math::pi() > Real(3) && Math::pi() < fraction(22, 7), "pi between 3 and 22/7");
    Testing::expectTrue(Math::sqrt(two) * Math::sqrt(two) == two, "sqrt(2)^2 is 2");
    Testing::expectTrue(Math::exp(Math::pi()) > Math::power(Math::pi(), Math::e()), "e^pi > pi^e");
    Testing::expectTrue(Real(1) / (Real(1) + Math::sqrt(two)) == Math::sqrt(two) - Real(1), "1 / (1 + sqrt(2)) is sqrt(2) - 1");
    Testing::expectTrue((Math::sqrt(two) - Real(1)).signum() == 1 && (Real(1) - Math::sqrt(two)).signum() == -1 && (Math::sin(Real(4))).signum() == -1, "signs");
    Testing::expectTrue(Math::abs(Real(1) - Math::sqrt(two)) == Math::sqrt(two) - Real(1), "abs");
    // A difference of 10^-200 is seen.
    Testing::expectTrue(Math::pi() + Real("1e-200") > Math::pi(), "pi + 10^-200 > pi");
    Testing::expectTrue(Math::sin(two) + Real("1e-300") > Math::sin(two), "sin(2) + 10^-300 > sin(2)");
    Testing::expectTrue(Math::sin(two) == two * Math::sin(Real(1)) * Math::cos(Real(1)), "sin(2) = 2 sin(1) cos(1) needs a proof");
    // The constants written in the numbers say how close they may be.
    for (const char* text : {"exp(10^-5000) > 1", "sin(10^-5000) < 10^-5000", "cos(10^-3000) < 1", "atan(10^6000) < pi / 2", "(1 + 10^-4000)^(1/3) > 1", "sinh(10^-5000) > 10^-5000", "sqrt(2) exp(pi / 10^9000) > sqrt(2)"}) {
        Testing::expectEqual(Calculator().evaluateToText(text), std::string("true"));
    }
    // Two writings of the same number, 9 square roots inside one another, for which no proof is found.
    const std::int64_t usualDigits = Real::decisionDigits();
    Real::setDecisionDigits(500);
    Real nestedRoots;
    for (int level = 0; level < 9; ++level) {
        nestedRoots = Math::sqrt(Real(2) + nestedRoots);
    }
    const Real difference = nestedRoots - Real(2) * Math::cos(Math::pi() / Real(1024));
    Testing::expectThrows<Undecidable>([&] { (void)difference.signum(); }, "numbers that agree to every digit allowed");
    Testing::expectThrows<Undecidable>([&] { (void)difference.toString(Precision::decimalPlaces(20, RoundingMode::Floor)); }, "a value too close to zero to be floored");
    Testing::expectEqual(difference.toString(Precision::decimalPlaces(20, RoundingMode::TowardZero)), std::string("0"));
    Real::setDecisionDigits(usualDigits);
    Testing::expectThrows<std::invalid_argument>([] { Real::setDecisionDigits(0); }, "no decision digit");
    Testing::expectTrue(Math::sqrt(two).hasSameFormAs(Math::power(two, fraction(1, 2))) && !Math::sqrt(two).hasSameFormAs(Real(2)), "the same form");
}

TEST_CASE(realDigitStreamsGoOnAsLongAsTheyAreRead)
{
    const auto prefixOf = [](const Real& value, std::size_t characters) {
        const std::unique_ptr<TextStream> stream = value.openDigitStream();
        return readTextStreamPrefix(*stream, characters);
    };
    const std::string pi = prefixOf(Math::pi(), 1002);
    Testing::expectEqual(pi.size(), std::size_t{1002});
    Testing::expectEqual(pi.substr(0, 52), std::string("3.14159265358979323846264338327950288419716939937510"));
    Testing::expectEqual(pi.substr(2 + 990), std::string("2164201989"));
    // The same digits whatever the size of the reads.
    const std::unique_ptr<TextStream> byThrees = Math::pi().openDigitStream();
    std::string pieces;
    while (pieces.size() < 600) {
        Testing::expectTrue(byThrees->readNextCharacters(pieces, 3), "pi never ends");
    }
    Testing::expectEqual(pieces, pi.substr(0, pieces.size()));
    Testing::expectEqual(prefixOf(fraction(1, 3), 12), std::string("0.3333333333"));
    Testing::expectEqual(prefixOf(fraction(-1, 4), 30), std::string("-0.25"));
    Testing::expectEqual(prefixOf(Real(42), 30), std::string("42"));
    Testing::expectEqual(prefixOf(Real(0), 30), std::string("0"));
    Testing::expectEqual(prefixOf(fraction(-1, 1000), 30), std::string("-0.001"));
    Testing::expectEqual(prefixOf(-Math::sqrt(Real(2)) / Real(10), 12), std::string("-0.141421356"));
    Testing::expectEqual(prefixOf(Math::sqrt(Real(2)) * Real("1e30"), 36), std::string("1414213562373095048801688724209.6980"));
    Testing::expectEqual(prefixOf(fraction(1, 7), 200).substr(194), std::string("142857"));
}

TEST_CASE(realRandomExpressionsAgreeWithTheMachine)
{
    std::mt19937_64 random(20261212);
    int compared = 0;
    for (int round = 0; round < 3000; ++round) {
        BothValues values{Real(), 0.0, 0.0, ""};
        try {
            values = randomExpression(random, 1 + static_cast<int>(random() % 3));
        } catch (const std::domain_error&) {
            continue;
        }
        // Small divisors and large exponentials make the machine lose every digit: such values prove nothing.
        if (!std::isfinite(values.approximate) || values.largest > 1e6) {
            continue;
        }
        const double tolerance = 1e-9 * std::max(1.0, values.largest);
        double exact = 0;
        try {
            exact = values.exact.toDouble();
        } catch (const Undecidable&) {
            // A zero that the rules do not see: the machine must find it small too.
            Testing::expectTrue(std::fabs(values.approximate) < tolerance, "an undecided value is close to zero");
            continue;
        }
        if (std::fabs(exact - values.approximate) > tolerance) {
            Testing::fail(values.text + ": the exact value " + values.exact.toExactString() + " = " + std::to_string(exact) + " differs from the machine value " + std::to_string(values.approximate));
        }
        ++compared;
    }
    Testing::expectTrue(compared > 1500, "most of the random expressions are compared");
}
