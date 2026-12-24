// The number that picks its representation: what it is built from, its operators, its texts and streams, its
// roundings, and the comparisons of representations that do not combine.

#include "NewType/Expression.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/Number.hpp"
#include "NewType/NumberExpression.hpp"

#include "tools/Testing.hpp"

#include <cmath>
#include <limits>
#include <string>

using namespace NewType;

namespace {

const char* const hugePower = "10**40**40";

std::string firstCharactersOf(const Number& number, std::size_t count)
{
    const std::unique_ptr<TextStream> stream = number.openDigitStream();
    return readTextStreamPrefix(*stream, count);
}

}

TEST_CASE(numbersAreBuiltFromEverything)
{
    Testing::expectTrue(Number() == Number(0) && Number().isZero(), "a number starts at zero");
    Testing::expectTrue(Number(3) == Number(Integer(3)) && Number(3u) == Number(Rational(3)), "integers");
    Testing::expectTrue(Number(Decimal("0.25")) == Number(Rational("1/4")) && Number("1/4") == Number("0.25"), "decimals, fractions and texts");
    Testing::expectTrue(Number("sqrt(8) / 2") == Number(Math::sqrt(Real(2))), "an expression");
    Testing::expectTrue(Number("10^19") == Number(Integer("10000000000000000000")), "a power");
    Testing::expectTrue(Number(hugePower).isGiant() && Number(Math::pi()).isReal() && Number(Real(2)).isRational() && Number(Giant(Rational(7))).isRational(), "the simplest representation");
    Testing::expectThrows<Expressions::ExpressionError>([] { (void)Number(""); }, "an empty text");
    Testing::expectThrows<Expressions::ExpressionError>([] { (void)Number("1 < 2"); }, "a condition");
    Testing::expectThrows<Expressions::ExpressionError>([] { (void)Number("one"); }, "a word");
    Testing::expectThrows<std::logic_error>([] { (void)Number(1).real(); }, "real() of a fraction");
    Testing::expectThrows<std::logic_error>([] { (void)Number(1).giant(); }, "giant() of a fraction");
    Testing::expectThrows<std::logic_error>([] { (void)Number("pi").rational(); }, "rational() of an irrational number");
}

TEST_CASE(numbersHaveOperators)
{
    Number total;
    for (int index = 1; index <= 100; ++index) {
        total += Number(1) / Number(index);
    }
    for (int index = 100; index >= 1; --index) {
        total -= Number(1) / Number(index);
    }
    Testing::expectTrue(total.isZero(), "a sum undone");
    Number value(7);
    value *= Number("1/2");
    value /= Number("sqrt(2)");
    value *= Number("sqrt(2)");
    value %= Number(2);
    Testing::expectEqual(value.toString(), std::string("3/2"));
    const Number& itself = value;
    value = itself;
    value -= value;
    Testing::expectTrue(value == Number(0), "a number minus itself");
    value = Number("sqrt(3)");
    value *= value;
    Testing::expectEqual(value.toString(), std::string("3"));
    value += value;
    value /= value;
    Testing::expectEqual(value.toString(), std::string("1"));
    Testing::expectEqual((-Number("pi") + Number("pi")).toString(), std::string("0"));
    Testing::expectTrue(Number("1/3") < Number("0.34") && Number("pi") > Number(3) && Number("e") <= Number("e") && Number(1) != Number(2), "comparisons");
    Testing::expectThrows<std::domain_error>([] { (void)(Number(1) / Number(0)); }, "1/0");
    Testing::expectThrows<std::domain_error>([] { (void)(Number(1) % Number("sin(2) - 2 sin(1) cos(1)")); }, "a remainder by a hidden zero");
}

TEST_CASE(numbersHaveTheFunctionsOfTheCalculator)
{
    const Number pi = Math::pi();
    Testing::expectTrue(Math::sqrt(Number(8)) == Number("2 sqrt(2)") && Math::cbrt(Number(-27)) == -3 && Math::root(Number(-32), 5) == -2, "roots");
    Testing::expectTrue(Math::exp(Math::ln(Number(3))) == 3 && Math::ln(Math::exp(Number("2/7"))) == Number("2/7") && Math::log(Number(8), 2) == 3 && Math::log2(Number("1/1024")) == -10 && Math::log10(Number("0.001")) == -3, "logarithms");
    Testing::expectTrue(Math::sin(pi / 6) == Number("1/2") && Math::cos(pi) == -1 && Math::tan(pi / 4) == 1 && Math::asin(Number(1)) == pi / 2 && Math::acos(Number(-1)) == pi && Math::atan(Number(1)) * 4 == pi, "angles");
    Testing::expectTrue(Math::sinh(Number(0)) == 0 && Math::cosh(Number(0)) == 1 && Math::tanh(Math::ln(Number(2))) == Number("3/5"), "hyperbolic functions");
    Testing::expectTrue(Math::power(Number(2), -3) == Number("1/8") && Math::power(2, Number(10)) == 1024 && Math::power(Number(2), Rational(1, 2)) == Math::sqrt(Number(2)), "powers, mixed with other types");
    Testing::expectTrue(Math::abs(Number("-1/3")) == Number("1/3") && Math::floor(Number("-7/2")) == -4 && Math::ceil(Number("-7/2")) == -3 && Math::trunc(Number("-7/2")) == -3 && Math::round(Number("-5/2")) == -3 && Math::round(Math::sqrt(Number(2))) == 1, "integers around");
    // On numbers too long to be stored: what can be written.
    Testing::expectTrue(Math::sqrt(Number("4 * 10^10^30")) == Number("2 * 10^(10^30 / 2)") && Math::cbrt(Number("-8/27 * 10^(3 * 10^20)")) == Number("-2/3 * 10^10^20") && Math::log10(Number("10^10^30")) == Number("10^30"), "exact results of giants");
    Testing::expectTrue(Math::abs(Number("7 - 10^10^30")) == Number("10^10^30 - 7") && Math::floor(Number("10^10^30 + 1/3")) == Number("10^10^30") && Math::round(Number("10^10^30 + 1/2")) == Number("10^10^30 + 1"), "integers around giants");
    Testing::expectThrows<std::invalid_argument>([] { (void)Math::sqrt(Number("10^10^30 + 1")); }, "a root of a giant that is not exact");
    Testing::expectThrows<std::invalid_argument>([] { (void)Math::sin(Number("10^10^30")); }, "the sine of a giant");
    Testing::expectThrows<std::domain_error>([] { (void)Math::root(Number(2), 0); }, "a root of degree zero");
    Testing::expectThrows<std::domain_error>([] { (void)Math::root(Number("10^10^30"), 0); }, "a root of degree zero of a giant");
    Testing::expectThrows<std::domain_error>([] { (void)Math::sqrt(Number(-1)); }, "the root of a negative number");
    Testing::expectThrows<std::domain_error>([] { (void)Math::log(Number(2), 1); }, "a logarithm in base 1");

    // Each type keeps its own absolute value; the other functions of fractions are exact real numbers.
    static_assert(std::is_same_v<decltype(Math::abs(Integer(-5))), Integer> && std::is_same_v<decltype(Math::abs(Decimal("-0.5"))), Decimal> && std::is_same_v<decltype(Math::abs(Fractional("-0.5"))), Decimal>);
    static_assert(std::is_same_v<decltype(Math::abs(Rational(-1, 2))), Rational> && std::is_same_v<decltype(Math::abs(Real(-1))), Real> && std::is_same_v<decltype(Math::abs(Number(-1))), Number>);
    static_assert(std::is_same_v<decltype(Math::sqrt(Integer(16))), Real> && std::is_same_v<decltype(Math::sqrt(Rational(1, 4))), Real> && std::is_same_v<decltype(Math::sqrt(Number(16))), Number>);
    Testing::expectTrue(Math::abs(Integer(-5)) == 5 && Math::abs(Decimal("-0.5")) == Decimal("0.5") && Math::abs(Rational(-1, 2)) == Rational(1, 2) && Math::sqrt(Rational(1, 4)) == Real(Rational(1, 2)), "absolute values");
}

TEST_CASE(giantsCompareWithIrrationalNumbers)
{
    const Number huge(hugePower);
    const Number tiny("10**-40**40");
    const Number pi("pi");
    Testing::expectTrue(huge > pi && pi < huge && -huge < pi && pi > -huge, "a huge number and pi");
    Testing::expectTrue(tiny < pi && pi > tiny && tiny > -pi, "a tiny number and pi");
    Testing::expectTrue(Number(3) + tiny < pi && Number("22/7") - tiny > pi, "numbers close to pi");
    Testing::expectTrue(tiny > Number("-pi / 10^5000") && tiny < Number("pi / 10^5000"), "a tiny number and tinier ones");
    Testing::expectTrue(Number("3.14159265358979323846264338327950288419716939937510") + tiny < pi, "fifty digits of pi");
    Testing::expectTrue(Number("max(10**40**40, pi)") == huge && Number("min(10**40**40, pi)") == pi, "max and min");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(huge + pi); }, "a sum of the two");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(huge * pi); }, "a product of the two");
}

TEST_CASE(numbersRaisedToGiantPowers)
{
    Testing::expectEqual(Number("1^(10**40**40)").toString(), std::string("1"));
    Testing::expectEqual(Number("(-1)^(10**40**40)").toString(), std::string("1"));
    Testing::expectEqual(Number("(-1)^(10**40**40 + 1)").toString(), std::string("-1"));
    Testing::expectEqual(Number("0^(10**40**40)").toString(), std::string("0"));
    Testing::expectThrows<std::domain_error>([] { (void)Number("0^(-(10**40**40))"); }, "zero to a negative power");
    Testing::expectThrows<std::invalid_argument>([] { (void)Number("2^(10**40**40)"); }, "2 to a giant power");
    Testing::expectEqual(Number("(10**40**40)^0").toString(), std::string("1"));
    Testing::expectEqual(Number("(10**40**40)^-1 * 10**40**40").toString(), std::string("1"));
}

TEST_CASE(numbersReadTheirExactTextsBack)
{
    for (const char* expression : {"0", "-3/14", "10^30", "2*sqrt(2)", "pi/6 - e^2", "10**40**40", "-(10**40**40) + 1/7", "3 * 10**(10**20) - 5 * 10**(-10**20)",
             "(10**40**40 - 1) / 9", "(10**40**40 - 1)^3", "10**-40**40 / 3", "sin(1)^3 + ln(5)"}) {
        const Number value(expression);
        const std::string text = value.toExactString();
        Testing::expectTrue(Number(text) == value, std::string(expression) + " written " + text);
    }
    Testing::expectEqual(Number("(10**10**20 - 1) / 9").toExactString(), std::string("1/9*10^100000000000000000000 - 1/9"));
    Testing::expectEqual(Number("-(10**10**20) + 5").toExactString(), std::string("-10^100000000000000000000 + 5"));
    Testing::expectEqual(Number("3 * 10**-10**20").toExactString(), std::string("3*10^-100000000000000000000"));
}

TEST_CASE(numbersRoundToDecimals)
{
    Testing::expectEqual(Number("2/3").rounded(Precision::decimalPlaces(3)).toString(), std::string("667/1000"));
    Testing::expectEqual(Number("pi").rounded(Precision::significantDigits(5)).toDecimal().toString(), std::string("3.1416"));
    Testing::expectEqual(Number("pi").toDecimal(Precision::decimalPlaces(4, RoundingMode::Floor)).toString(), std::string("3.1415"));
    Testing::expectEqual(Number("1/3").toDecimal().toString(), "0." + std::string(50, '3'));
    // Giants keep their exponent.
    Testing::expectEqual(Number("10**40**40 / 3").rounded(Precision::significantDigits(3)).toExactString(), std::string("333*10^12089258196146291747061759999999999999999999999999999999999999997"));
    Testing::expectTrue(Number("10**40**40 - 1").rounded(Precision::significantDigits(10)) == Number(hugePower), "nines round up to the power of ten");
    Testing::expectTrue(Number("10**40**40 - 1").rounded(Precision::significantDigits(10, RoundingMode::TowardZero)) == Number("(10^10 - 1) * 10^(40^40 - 10)"), "nines cut");
    Testing::expectTrue(Number("10**40**40 + 2/3").rounded(Precision::decimalPlaces(2)) == Number("10**40**40 + 0.67"), "the places of a giant");
    Testing::expectTrue(Number("10**40**40 + 1/2").rounded(Precision::decimalPlaces(0)) == Number(hugePower), "half to even");
    Testing::expectEqual(Number("10**-40**40").rounded(Precision::decimalPlaces(100)).toString(), std::string("0"));
    Testing::expectEqual(Number("10**-40**40").rounded(Precision::decimalPlaces(3, RoundingMode::Ceiling)).toString(), std::string("1/1000"));
    Testing::expectEqual(Number("7 + 10**-40**40").toDecimal(Precision::significantDigits(5)).toString(), std::string("7"));
    Testing::expectThrows<std::length_error>([] { (void)Number(hugePower).toDecimal(); }, "the digits of a giant");
}

TEST_CASE(numbersConvertToTheNearestDouble)
{
    const double infinity = std::numeric_limits<double>::infinity();
    Testing::expectEqual(Number("1/3").toDouble(), 1.0 / 3.0);
    Testing::expectEqual(Number("pi").toDouble(), 3.141592653589793);
    Testing::expectEqual(Number(hugePower).toDouble(), infinity);
    Testing::expectEqual(Number("-(10**40**40)").toDouble(), -infinity);
    Testing::expectEqual(Number("10**-40**40").toDouble(), 0.0);
    Testing::expectTrue(std::signbit(Number("-(10**-40**40)").toDouble()), "a tiny negative number is -0.0");
    Testing::expectEqual(Number("1 + 10**-40**40").toDouble(), 1.0);
    // Exactly between two doubles, and just above or below: the tie goes to the even one, the others to their side.
    const Number tie = Number(1) + Number("2^-53");
    Testing::expectEqual(tie.toDouble(), 1.0);
    Testing::expectEqual((tie + Number("10**-40**40")).toDouble(), 1.0 + std::numeric_limits<double>::epsilon());
    Testing::expectEqual((tie - Number("10**-40**40")).toDouble(), 1.0);
    Testing::expectEqual((tie + Number("10^-2000")).toDouble(), 1.0 + std::numeric_limits<double>::epsilon());
    Testing::expectEqual((tie - Number("10^-2000")).toDouble(), 1.0);
    Testing::expectEqual((tie + Number("pi / 10^900")).toDouble(), 1.0 + std::numeric_limits<double>::epsilon());
    Testing::expectEqual(Number("2^-1074").toDouble(), std::numeric_limits<double>::denorm_min());
    Testing::expectEqual(Number("2^-1075").toDouble(), 0.0);
    Testing::expectEqual(Number("2^-1075 + 10^-3000").toDouble(), std::numeric_limits<double>::denorm_min());
    Testing::expectEqual(Number("2^1024 - 2^970").toDouble(), infinity);
    Testing::expectEqual(Number("2^1024 - 2^970 - 1").toDouble(), std::numeric_limits<double>::max());
    Testing::expectEqual(Number("7^2000000 / 7^2000001").toDouble(), 1.0 / 7.0);
}

TEST_CASE(numbersStreamTheirDigits)
{
    Testing::expectEqual(firstCharactersOf(Number("-1/7"), 12), std::string("-0.142857142"));
    Testing::expectEqual(firstCharactersOf(Number("5/4"), 100), std::string("1.25"));
    Testing::expectEqual(firstCharactersOf(Number(0), 100), std::string("0"));
    Testing::expectEqual(firstCharactersOf(Number("2^100"), 100), std::string("1267650600228229401496703205376"));
    Testing::expectEqual(firstCharactersOf(Number("pi"), 12), std::string("3.1415926535"));
    Testing::expectEqual(firstCharactersOf(Number(hugePower), 5), std::string("10000"));
    Testing::expectEqual(Number("pi").preview(5), std::string("3.14159..."));
    Testing::expectEqual(Number("10^30 pi").preview(5), std::string("31415...83279.50288... (31 digits before the point)"));
    Testing::expectEqual(Number("-pi / 10^30").preview(5), std::string("-3.1415...e-30"));
    Testing::expectEqual(Number("1/7").preview(5), std::string("0.14285..."));
    Testing::expectEqual(Number("10**40**40 - 1").preview(3), std::string("999...999 (12089258196146291747061760000000000000000000000000000000000000000 digits)"));
}
