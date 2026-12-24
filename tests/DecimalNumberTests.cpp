#include "NewType/DecimalNumber.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/Rational.hpp"

#include "tools/Testing.hpp"

#include <cstdint>
#include <format>
#include <iterator>
#include <limits>
#include <numeric>
#include <random>
#include <sstream>
#include <string>

using namespace NewType;

namespace {
Decimal decimal(std::string_view s) { return Decimal(s); }
Integer integer(std::string_view s) { return Integer(s); }
Fractional fractional(std::string_view s) { return Fractional(s); }

std::string nines(std::size_t n) { return std::string(n, '9'); }
}

TEST_CASE(legacyNegativeZeroIsNeverProduced)
{
    Decimal a("-1");
    a += Decimal("1");
    Testing::expectEqual(a.toString(), std::string("0"));
    Testing::expectTrue(!a.isNegative(), "!a.isNegative()");
}

TEST_CASE(legacyLeadingChunksVanishOnCancellation)
{
    Decimal a("1.000000000000000000000000001");
    a += Decimal("-1");
    Testing::expectEqual(a.toString(), std::string("0.000000000000000000000000001"));
}

TEST_CASE(legacyMultiplyHugeBySmallExponents)
{
    Decimal a("1e50");
    a *= Decimal("1e-50");
    Testing::expectEqual(a.toString(), std::string("1"));
}

TEST_CASE(legacyBaseBoundaryWithFraction)
{
    Decimal a("899999999.999999999");
    a += Decimal("0.000000001");
    Testing::expectEqual(a.toString(), std::string("900000000"));
}

TEST_CASE(legacyVeryLongIntegerParsing)
{
    const std::string longNum = "1" + std::string(100, '0');
    Testing::expectEqual(Decimal(longNum).toString(), longNum);
}

TEST_CASE(legacySignChangesThroughZero)
{
    Decimal a("10");
    a += Decimal("-20");
    Testing::expectEqual(a.toString(), std::string("-10"));
    Decimal b("-5"), c("-5");
    b *= c;
    Testing::expectEqual(b.toString(), std::string("25"));
}

TEST_CASE(legacyCarryPropagatesAcrossLongRunsOfNines)
{
    Decimal big9(nines(1000));
    big9 += Decimal("1");
    Testing::expectEqual(big9.toString(), "1" + std::string(1000, '0'));
    Decimal huge(nines(10000));
    huge += Decimal("1");
    Testing::expectEqual(huge.toString(), "1" + std::string(10000, '0'));
}

TEST_CASE(legacyAbsorptionAndCancellation)
{
    Decimal a("1");
    a += Decimal("0." + std::string(99, '0') + "1");
    Testing::expectEqual(a.toString(), "1." + std::string(99, '0') + "1");

    Decimal v("1.001");
    v += Decimal("-0.999");
    Testing::expectEqual(v.toString(), std::string("0.002"));

    Decimal w("1");
    w += Decimal("-0." + std::string(49, '0') + "1");
    Testing::expectEqual(w.toString(), "0." + std::string(50, '9'));
}

TEST_CASE(legacyExoticFormats)
{
    Testing::expectEqual(Decimal(".5").toString(), std::string("0.5"));
    Testing::expectEqual(Decimal("1.").toString(), std::string("1"));
    Testing::expectEqual(Decimal("-0").toString(), std::string("0"));
}

TEST_CASE(legacyMultiplyByBase)
{
    Decimal a("1.23456789");
    a *= Decimal("1000000000");
    Testing::expectEqual(a.toString(), std::string("1234567890"));
}

TEST_CASE(legacyDivisionByZeroThrowsDomainError)
{
    Decimal a("10"), b("0");
    Testing::expectThrows<std::domain_error>([&] { (void)(a /= b); }, "a /= b");
    Testing::expectEqual(a.toString(), std::string("10")); // strong guarantee: a is unchanged
}

TEST_CASE(legacyScientificNotation)
{
    Testing::expectEqual(Decimal("1.2345e10").toString(true), std::string("1.2345e10"));
    Testing::expectEqual(Decimal("6.789e-5").toString(true), std::string("6.789e-5"));
    Testing::expectEqual(Decimal("12345000000").toString(true), std::string("1.2345e10"));
}

TEST_CASE(legacyIntegerAndFractionalSemantics)
{
    Testing::expectEqual(Integer("123.45").toString(), std::string("123"));
    Testing::expectEqual(Integer("-123.99").toString(), std::string("-123"));
    Testing::expectEqual(Fractional("0.12345").toString(), std::string("0.12345"));
    Testing::expectEqual(Fractional("123.45").toString(), std::string("0.45"));
    Testing::expectEqual(Fractional("-123.45").toString(), std::string("-0.45"));
}

TEST_CASE(legacyMixedOperationsPromoteToDecimal)
{
    Decimal f("10.5");
    Integer i("2");
    Fractional d("0.5");
    static_assert(std::is_same_v<decltype(f + i), Decimal>);
    static_assert(std::is_same_v<decltype(i * d), Decimal>);
    static_assert(std::is_same_v<decltype(i + i), Integer>);
    static_assert(std::is_same_v<decltype(d + d), Fractional>);
    Testing::expectEqual((f + i).toString(), std::string("12.5"));
    Testing::expectEqual((i * d).toString(), std::string("1"));
    Testing::expectEqual((f - d).toString(), std::string("10"));
    Testing::expectEqual((Integer("5") + Integer("3")).toString(), std::string("8"));
    Testing::expectEqual((Fractional("0.1") + Fractional("0.2")).toString(), std::string("0.3"));
}

TEST_CASE(legacyRoundAndKeepDigits)
{
    Decimal f("123.456789");
    f.roundAt(0);
    Testing::expectEqual(f.toString(), std::string("123"));
    Decimal f2("123.556789");
    f2.roundAt(0);
    Testing::expectEqual(f2.toString(), std::string("124"));
    Decimal f3("123.456789");
    f3.keepDigitsAtOrAbove(0);
    Testing::expectEqual(f3.toString(), std::string("123"));
    Decimal f4("123.456789");
    f4.keepDigitsBelow(0);
    Testing::expectEqual(f4.toString(), std::string("0.456789"));
    Decimal f5("0.000123");
    f5.roundAt(-3);
    Testing::expectEqual(f5.toString(), std::string("0"));
    Decimal f6("0.000523");
    f6.roundAt(-3);
    Testing::expectEqual(f6.toString(), std::string("0.001"));
}

TEST_CASE(legacyFiniteReciprocal)
{
    for (const char* s : {"0.5", "0.25", "0.125", "0.1", "0.2", "0.0625", "1", "0"}) {
        Testing::expectTrue(Decimal(s).reciprocalHasFiniteExpansion(), "Decimal(s).reciprocalHasFiniteExpansion()");
    }
    for (const char* text : {"0.3", "0.33333333333333333333333333333333333333333333333333",
             "0.14285714285714285714285714285714285714285714285714"}) {
        Testing::expectTrue(!Decimal(text).reciprocalHasFiniteExpansion(), "!Decimal(text).reciprocalHasFiniteExpansion()");
    }
}

TEST_CASE(legacyStressMultiplication2001Digits)
{
    Decimal product("1" + std::string(2000, '1'));
    const Decimal factor("1" + std::string(2000, '1'));
    product *= factor;
    // The digits run 1 2 3 ... 9 0 1 2 ...: check the ends and the length.
    const std::string productText = product.toString();
    Testing::expectEqual(productText.size(), 4001u);
    Testing::expectEqual(productText.front(), '1');
    Testing::expectEqual(productText.back(), '1');
    Testing::expectEqual(productText.substr(0, 12), std::string("123456790123"));
}

TEST_CASE(legacyDivisionOneThird)
{
    const Decimal result = decimal("1") / decimal("3");
    Testing::expectEqual(result.toString(), "0." + std::string(50, '3'));
}

TEST_CASE(multiplicationKnownProducts)
{
    Testing::expectEqual((decimal("123456789") * decimal("987654321")).toString(), std::string("121932631112635269"));
    Testing::expectEqual((decimal("18446744073709551616") * decimal("1")).toString(), std::string("18446744073709551616"));
    Testing::expectEqual((decimal("99999999999999999999") * decimal("99999999999999999999")).toString(), std::string("9999999999999999999800000000000000000001"));
    Testing::expectEqual((decimal("1.5") * decimal("1.5")).toString(), std::string("2.25"));
    Testing::expectEqual((decimal("0.1") * decimal("0.1")).toString(), std::string("0.01"));
    Testing::expectEqual((decimal("-2.5") * decimal("4")).toString(), std::string("-10"));
    Testing::expectEqual((decimal("0") * decimal("-4")).toString(), std::string("0"));
    Testing::expectEqual((decimal("1e-400") * decimal("1e400")).toString(), std::string("1"));
}

TEST_CASE(multiplicationPowersOfTwo)
{
    Decimal p("1");
    const Decimal two("2");
    for (int i = 0; i < 200; ++i) {
        p *= two;
    }
    Testing::expectEqual(p.toString(), std::string("1606938044258990275541962092341162602522202993782792835301376"));
}

TEST_CASE(multiplicationRepunitSquare)
{
    Testing::expectEqual((decimal("111111111") * decimal("111111111")).toString(), std::string("12345678987654321"));
    Testing::expectEqual((decimal("1111111111") * decimal("1111111111")).toString(), std::string("1234567900987654321"));
}

TEST_CASE(divisionDecimalSignificantDigits)
{
    Testing::expectEqual((decimal("2") / decimal("3")).toString(), "0." + std::string(50, '6')); // truncated, not rounded
    Testing::expectEqual((decimal("10") / decimal("4")).toString(), std::string("2.5"));
    Testing::expectEqual((decimal("1") / decimal("8")).toString(), std::string("0.125"));
    Testing::expectEqual((decimal("-1") / decimal("8")).toString(), std::string("-0.125"));
    Testing::expectEqual((decimal("0") / decimal("7")).toString(), std::string("0"));
    Testing::expectEqual((decimal("22") / decimal("7")).toString(), std::string("3.1428571428571428571428571428571428571428571428571"));
    Testing::expectEqual(Math::divide(22, 7, 20).toString(), std::string("3.1428571428571428571"));
    Testing::expectEqual(Math::divide(decimal("1e-100"), 3, 5).toString(true), std::string("3.3333e-101"));
}

TEST_CASE(divisionExactQuotientsAreExactWhateverThePrecision)
{
    Decimal a("123456789012345678901234567890");
    a /= decimal("10");
    Testing::expectEqual(a.toString(), std::string("12345678901234567890123456789"));
    // 0.0009765625 exactly, but only 3 digits asked.
    Testing::expectEqual(Math::divide(1, 1024, 3).toString(true), std::string("9.77e-4"));
    Testing::expectEqual(Math::divide(1, 1024, Precision::significantDigits(3, RoundingMode::TowardZero)).toString(true), std::string("9.76e-4"));
}

TEST_CASE(divisionRejectsInvalidArguments)
{
    Testing::expectThrows<std::domain_error>([&] { (void)(decimal("1") / decimal("0")); }, "decimal(\"1\") / decimal(\"0\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(decimal("1") % decimal("0")); }, "decimal(\"1\") % decimal(\"0\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(integer("1") / integer("0")); }, "integer(\"1\") / integer(\"0\")");
    Testing::expectThrows<std::domain_error>([&] { (void)Math::divide(1, 0, 5); }, "Math::divide(1, 0, 5)");
    Testing::expectThrows<std::invalid_argument>([&] { (void)Math::divide(1, 3, 0); }, "Math::divide(1, 3, 0)");
    Testing::expectThrows<std::domain_error>([&] { (void)(Fractional("0.5") / Fractional("0")); }, "Fractional(\"0.5\") / Fractional(\"0\")");
}

TEST_CASE(divisionIntegerDivisionAndRemainder)
{
    Testing::expectEqual((integer("7") / integer("2")).toString(), std::string("3"));
    Testing::expectEqual((integer("-7") / integer("2")).toString(), std::string("-3")); // toward zero
    Testing::expectEqual((integer("7") / integer("-2")).toString(), std::string("-3"));
    Testing::expectEqual((integer("7") % integer("3")).toString(), std::string("1"));
    Testing::expectEqual((integer("-7") % integer("3")).toString(), std::string("-1")); // sign of the dividend
    Testing::expectEqual((integer("1") / integer("2")).toString(), std::string("0"));
    Testing::expectEqual((integer("1000000000000000000000") / integer("7")).toString(), std::string("142857142857142857142"));
    Testing::expectEqual((integer("1000000000000000000000") % integer("7")).toString(), std::string("6"));
    Testing::expectEqual((decimal("7.5") % decimal("2")).toString(), std::string("1.5"));
    Testing::expectEqual((decimal("-7.5") % decimal("2")).toString(), std::string("-1.5"));
    Testing::expectEqual((decimal("0.75") % decimal("0.5")).toString(), std::string("0.25"));
}

// The quotients of short integers take other ways than those of long ones, on either side of 10^18.
TEST_CASE(divisionOfShortIntegersMatchesTheBuiltinOne)
{
    std::mt19937_64 generator(18);
    const auto randomInteger = [&] {
        const std::int64_t near[] = {1, 2, 3, 10, 999'999'999'999'999'999, 1'000'000'000'000'000'000, 1'000'000'000'000'000'001, INT64_MAX};
        const std::int64_t size = generator() % 3 == 0 ? near[generator() % std::size(near)] : static_cast<std::int64_t>(generator() >> (1 + generator() % 62));
        return generator() % 2 == 0 ? size : -size;
    };
    for (int round = 0; round < 50'000; ++round) {
        const std::int64_t dividend = randomInteger();
        const std::int64_t divisor = randomInteger();
        if (divisor == 0) {
            continue;
        }
        const Integer left(dividend);
        const Integer right(divisor);
        if (!(left / right == dividend / divisor) || !(left % right == dividend % divisor) || (left % right).isNegative() != (dividend % divisor < 0)) {
            Testing::fail(std::format("{} / {} or its remainder is wrong", dividend, divisor));
        }
        Integer quotient = left;
        Integer remainder = left;
        quotient /= divisor;
        remainder %= divisor;
        if (!(quotient == left / right) || !(remainder == left % right) || !(left / divisor == quotient) || !(left % divisor == remainder)) {
            Testing::fail(std::format("{} divided by the builtin {} is wrong", dividend, divisor));
        }
        const Integer common = Math::gcd(left, right);
        if (!(common == std::gcd(dividend, divisor)) || !(Math::lcm(left, right) * common == Math::abs(left * right))) {
            Testing::fail(std::format("the gcd or the lcm of {} and {} is wrong", dividend, divisor));
        }
    }
    Testing::expectEqual(Math::gcd(Integer("123456789012345678901234567890") * 91, Integer("123456789012345678901234567890") * -65).toString(), std::string("1604938257160493825716049382570"));
    Testing::expectTrue(Math::gcd(Integer(), Integer(-5)) == 5 && Math::gcd(Integer(), Integer()).isZero() && Math::lcm(Integer(), Integer(7)).isZero(), "zero has every divisor");
    Testing::expectThrows<std::domain_error>([] { (void)(Integer(5) / Integer()); }, "a short integer divided by zero");
    Testing::expectThrows<std::domain_error>([] { (void)(Integer() % Integer()); }, "the remainder of zero by zero");
    Testing::expectThrows<std::domain_error>([] { (void)(Integer(5) / 0); }, "a short integer divided by a builtin zero");
    Testing::expectTrue(Integer("-123456789012345678901234567890") / 7 == Integer("-17636684144620811271604938270") && Integer("-123456789012345678901234567890") % 7 == 0, "a long integer divided by a builtin one");
}

TEST_CASE(divisionAlgebraRoundTrips)
{
    // (a * b) / b == a exactly when the precision is enough.
    const char* values[] = {"123456789.987654321", "-0.000000001", "99999999999999999999999.5", "7"};
    for (const char* x : values) {
        for (const char* y : values) {
            const Decimal a(x), b(y);
            Testing::expectEqual(Math::divide(a * b, b, 400), a);
        }
    }
}

TEST_CASE(integerAlwaysStaysIntegral)
{
    Testing::expectEqual(Integer(3.99).toString(), std::string("3"));
    Testing::expectEqual(Integer(-3.99).toString(), std::string("-3"));
    Integer a("10");
    a += Integer("5.9");
    Testing::expectEqual(a.toString(), std::string("15"));
    Testing::expectEqual(Integer("1e5").toString(), std::string("100000"));
    Testing::expectEqual(Integer("1e-5").toString(), std::string("0"));
    Testing::expectEqual(Integer(Decimal("12.5")).toString(), std::string("12"));
    Testing::expectEqual(Decimal(Integer("12")).toString(), std::string("12"));
}

TEST_CASE(fractionalWrapsAroundTheIntegerPart)
{
    Testing::expectEqual((fractional("0.7") + fractional("0.6")).toString(), std::string("0.3"));
    Testing::expectEqual((fractional("-0.7") - fractional("0.6")).toString(), std::string("-0.3"));
    Testing::expectEqual((fractional("0.5") * fractional("0.5")).toString(), std::string("0.25"));
    Testing::expectEqual(Fractional("1.5").toString(), std::string("0.5"));
    Testing::expectEqual(Fractional(Decimal("-42.125")).toString(), std::string("-0.125"));
    Testing::expectEqual((fractional("0.3") / fractional("0.6")).toString(), std::string("0.5"));
    Testing::expectEqual((fractional("0.6") / fractional("0.3")).toString(), std::string("0")); // 2: the integer part is dropped
    Testing::expectEqual(Fractional(7).toString(), std::string("0"));
}

TEST_CASE(fractionalConstructorsAreExplicitWherePotentiallyLossy)
{
    static_assert(!std::is_convertible_v<int, Fractional>);
    static_assert(!std::is_convertible_v<double, Fractional>);
    static_assert(!std::is_convertible_v<double, Integer>);
    static_assert(std::is_convertible_v<int, Integer>);
    static_assert(std::is_convertible_v<double, Decimal>);
    static_assert(!std::is_convertible_v<Decimal, Integer>);
    static_assert(!std::is_convertible_v<const char*, Decimal>);
    Testing::expectTrue(true, "true");
}

TEST_CASE(constructionFromIntegers)
{
    Testing::expectEqual(Decimal(0).toString(), std::string("0"));
    Testing::expectEqual(Decimal(-42).toString(), std::string("-42"));
    Testing::expectEqual(Decimal(std::numeric_limits<std::int64_t>::min()).toString(), std::string("-9223372036854775808"));
    Testing::expectEqual(Decimal(std::numeric_limits<std::int64_t>::max()).toString(), std::string("9223372036854775807"));
    Testing::expectEqual(Decimal(std::numeric_limits<std::uint64_t>::max()).toString(), std::string("18446744073709551615"));
    Testing::expectEqual(Integer(static_cast<short>(-7)).toString(), std::string("-7"));
}

TEST_CASE(constructionFromFloatingUsesShortestRepresentation)
{
    Testing::expectEqual(Decimal(0.1).toString(), std::string("0.1"));
    Testing::expectEqual(Decimal(0.1f).toString(), std::string("0.1"));
    Testing::expectEqual(Decimal(-2.5).toString(), std::string("-2.5"));
    Testing::expectEqual(Decimal(1e-7).toString(), std::string("0.0000001"));
    Testing::expectEqual(Decimal(1e22).toString(), "1" + std::string(22, '0'));
    Testing::expectEqual(Decimal(0.0).toString(), std::string("0"));
    Testing::expectEqual(Decimal(-0.0).toString(), std::string("0"));
    Testing::expectThrows<std::domain_error>([&] { (void)(Decimal(std::numeric_limits<double>::quiet_NaN())); }, "Decimal(std::numeric_limits<double>::quiet_NaN())");
    Testing::expectThrows<std::domain_error>([&] { (void)(Decimal(std::numeric_limits<double>::infinity())); }, "Decimal(std::numeric_limits<double>::infinity())");
}

TEST_CASE(constructionRejectsMalformedText)
{
    Testing::expectThrows<std::invalid_argument>([&] { (void)(Decimal("")); }, "Decimal(\"\")");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(Decimal("abc")); }, "Decimal(\"abc\")");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(Decimal("1.2.3")); }, "Decimal(\"1.2.3\")");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(Integer("12abc")); }, "Integer(\"12abc\")");
    Testing::expectThrows<std::out_of_range>([&] { (void)(Decimal("1e999999999999999999999")); }, "Decimal(\"1e999999999999999999999\")");
}

TEST_CASE(conversionToNativeTypes)
{
    Testing::expectNear(Decimal("3.14159").toDouble(), 3.14159, 1e-15);
    Testing::expectEqual(Decimal("-0").toDouble(), 0.0);
    Testing::expectEqual(Decimal("1e400").toDouble(), HUGE_VAL);
    Testing::expectEqual(Decimal("-1e400").toDouble(), -HUGE_VAL);
    Testing::expectEqual(Decimal("1e-400").toDouble(), 0.0);
    Testing::expectEqual(Decimal("12345.99").toInt64(), 12345);
    Testing::expectEqual(Decimal("-12345.99").toInt64(), -12345);
    Testing::expectEqual(Decimal("0.999").toInt64(), 0);
    Testing::expectEqual(Decimal("9223372036854775807").toInt64(), std::numeric_limits<std::int64_t>::max());
    Testing::expectEqual(Decimal("-9223372036854775808").toInt64(), std::numeric_limits<std::int64_t>::min());
    Testing::expectThrows<std::out_of_range>([&] { (void)(Decimal("9223372036854775808").toInt64()); }, "Decimal(\"9223372036854775808\").toInt64()");
    Testing::expectThrows<std::out_of_range>([&] { (void)(Decimal("-9223372036854775809").toInt64()); }, "Decimal(\"-9223372036854775809\").toInt64()");
    Testing::expectThrows<std::out_of_range>([&] { (void)(Decimal("1e30").toInt64()); }, "Decimal(\"1e30\").toInt64()");
}

TEST_CASE(comparisonOrderingAndEquality)
{
    Testing::expectTrue(decimal("1") < decimal("2"), "decimal(\"1\") < decimal(\"2\")");
    Testing::expectTrue(decimal("-2") < decimal("-1"), "decimal(\"-2\") < decimal(\"-1\")");
    Testing::expectTrue(decimal("-1") < decimal("0"), "decimal(\"-1\") < decimal(\"0\")");
    Testing::expectTrue(decimal("0") < decimal("1e-100"), "decimal(\"0\") < decimal(\"1e-100\")");
    Testing::expectTrue(decimal("1.0000000000000000000001") > decimal("1"), "decimal(\"1.0000000000000000000001\") > decimal(\"1\")");
    Testing::expectTrue(decimal("999999999.999999999") < decimal("1000000000"), "decimal(\"999999999.999999999\") < decimal(\"1000000000\")");
    Testing::expectTrue(decimal("1.50") == decimal("1.5"), "decimal(\"1.50\") == decimal(\"1.5\")");
    Testing::expectTrue(decimal("-0") == decimal("0"), "decimal(\"-0\") == decimal(\"0\")");
    Testing::expectTrue(decimal("1e3") == decimal("1000"), "decimal(\"1e3\") == decimal(\"1000\")");
    Testing::expectTrue(decimal("1e400") > decimal("9" + std::string(399, '9')), "decimal(\"1e400\") > decimal(\"9\" + std::string(399, '9'))");
    Testing::expectTrue(decimal("1") != decimal("2"), "decimal(\"1\") != decimal(\"2\")");
    Testing::expectTrue(integer("3") == Decimal("3"), "integer(\"3\") == Decimal(\"3\")"); // comparaison inter-types
    Testing::expectTrue(integer("3") < Decimal("3.5"), "integer(\"3\") < Decimal(\"3.5\")");
    Testing::expectTrue(decimal("1") == 1, "decimal(\"1\") == 1");
    Testing::expectTrue(decimal("1.5") > 1, "decimal(\"1.5\") > 1");
    Testing::expectEqual(decimal("2").compare(decimal("1")), 1);
}

TEST_CASE(comparisonStreamingOperator)
{
    std::ostringstream oss;
    oss << decimal("-12.5") << ' ' << integer("7");
    Testing::expectEqual(oss.str(), std::string("-12.5 7"));
    std::ostringstream sci;
    decimal("12345").writeTo(sci, true);
    Testing::expectEqual(sci.str(), std::string("1.2345e4"));
}

TEST_CASE(roundingNegativeNumbersAndCarries)
{
    Testing::expectEqual(decimal("-123.456").roundAt(0).toString(), std::string("-123"));
    Testing::expectEqual(decimal("-123.5").roundAt(0).toString(), std::string("-124")); // half away from zero
    Testing::expectEqual(decimal("0.5").roundAt(0).toString(), std::string("1"));
    Testing::expectEqual(decimal("0.49999").roundAt(0).toString(), std::string("0"));
    Testing::expectEqual(decimal("999.9").roundAt(0).toString(), std::string("1000"));
    Testing::expectEqual(decimal("0.9996").roundAt(-3).toString(), std::string("1"));
    Testing::expectEqual(decimal("123456").roundAt(2).toString(), std::string("123500"));
    Testing::expectEqual(decimal("123456").keepDigitsAtOrAbove(2).toString(), std::string("123400"));
    Testing::expectEqual(decimal("123.456789").keepDigitsAtOrAbove(-2).toString(), std::string("123.45"));
    Testing::expectEqual(decimal("-123.456789").keepDigitsAtOrAbove(-2).toString(), std::string("-123.45"));
    Testing::expectEqual(decimal("-123.456789").keepDigitsBelow(0).toString(), std::string("-0.456789"));
    Testing::expectEqual(decimal("123.456789").keepDigitsBelow(-2).toString(), std::string("0.006789"));
    Testing::expectEqual(decimal("0.00000000000000000000123").roundAt(-20).toString(), std::string("0"));
    Testing::expectEqual(decimal("0.0000000000000000000050").roundAt(-20).toString(), std::string("0.00000000000000000001"));
    Testing::expectEqual(decimal("-0.4").roundAt(0).toString(), std::string("0")); // never a negative zero
    Testing::expectEqual(decimal("123456789123456789.5").roundAt(0).toString(), std::string("123456789123456790"));
}

TEST_CASE(roundingIsIdempotentAndConsistent)
{
    Decimal x("98765.4321098765");
    for (int p : {-8, -4, -1, 0, 2}) {
        Decimal once = Decimal(x).roundAt(p);
        Decimal twice = Decimal(once).roundAt(p);
        Testing::expectTrue(once == twice, "rounding twice changes nothing");
        // The two parts add up to the number.
        Decimal high = Decimal(x).keepDigitsAtOrAbove(p);
        Decimal low = Decimal(x).keepDigitsBelow(p);
        Testing::expectTrue((high + low) == x, "(high + low) == x");
    }
}

TEST_CASE(finiteReciprocalPowersOfTwoAndFive)
{
    Decimal p2("1"), p5("1");
    for (int i = 0; i < 100; ++i) {
        p2 *= Decimal("2");
    }
    for (int i = 0; i < 50; ++i) {
        p5 *= Decimal("5");
    }
    Testing::expectTrue(p2.reciprocalHasFiniteExpansion(), "p2.reciprocalHasFiniteExpansion()");
    Testing::expectTrue(p5.reciprocalHasFiniteExpansion(), "p5.reciprocalHasFiniteExpansion()");
    Testing::expectTrue((p2 * p5).reciprocalHasFiniteExpansion(), "(p2 * p5).reciprocalHasFiniteExpansion()");
    Testing::expectTrue(!(p2 * Decimal("3")).reciprocalHasFiniteExpansion(), "!(p2 * Decimal(\"3\")).reciprocalHasFiniteExpansion()");
    Testing::expectTrue(!(p5 * Decimal("7")).reciprocalHasFiniteExpansion(), "!(p5 * Decimal(\"7\")).reciprocalHasFiniteExpansion()");
    Testing::expectTrue(decimal("0.000025").reciprocalHasFiniteExpansion(), "decimal(\"0.000025\").reciprocalHasFiniteExpansion()"); // 25 = 5²
    Testing::expectTrue(decimal("-0.5").reciprocalHasFiniteExpansion(), "decimal(\"-0.5\").reciprocalHasFiniteExpansion()");
    Testing::expectTrue(decimal("10").reciprocalHasFiniteExpansion(), "decimal(\"10\").reciprocalHasFiniteExpansion()");
    Testing::expectTrue(decimal("1e50").reciprocalHasFiniteExpansion(), "decimal(\"1e50\").reciprocalHasFiniteExpansion()");
    Testing::expectTrue(!decimal("3").reciprocalHasFiniteExpansion(), "!decimal(\"3\").reciprocalHasFiniteExpansion()");
    Testing::expectTrue(!decimal("6").reciprocalHasFiniteExpansion(), "!decimal(\"6\").reciprocalHasFiniteExpansion()");
    Testing::expectTrue(!decimal("1.1").reciprocalHasFiniteExpansion(), "!decimal(\"1.1\").reciprocalHasFiniteExpansion()"); // 11
    Testing::expectTrue(!(decimal("1e-30") + decimal("1e-60")).reciprocalHasFiniteExpansion(), "!(decimal(\"1e-30\") + decimal(\"1e-60\")).reciprocalHasFiniteExpansion()"); // 10^30 + 1 is odd and 5 does not divide it
}

TEST_CASE(scaleAstronomicalNumbersAreCheap)
{
    const Decimal big("1e1000000000"); // 1 followed by a billion zeros
    const Decimal one("1");
    Testing::expectTrue((big + one) > big, "(big + one) > big");
    Testing::expectTrue(((big + one) - big) == one, "((big + one) - big) == one");
    Testing::expectTrue(((big - one) + one) == big, "((big - one) + one) == big");
    Testing::expectTrue((big * big) == Decimal("1e2000000000"), "(big * big) == Decimal(\"1e2000000000\")");
    Testing::expectTrue((big / big) == one, "(big / big) == one");
    Testing::expectTrue((big * Decimal("1e-1000000000")) == one, "(big * Decimal(\"1e-1000000000\")) == one");
    Testing::expectEqual(big.toString(true), std::string("1e1000000000"));
    Testing::expectEqual((big - one).leadingDigitExponent(), 999999999); // 999...9, a billion digits
    Testing::expectEqual((big - one).significantDigitCount(), 1000000000u);
    Testing::expectEqual((big + one).significantDigitCount(), 1000000001u);
}

TEST_CASE(scaleExponentOverflowIsReported)
{
    const Decimal huge("1e50000000000000000");
    Testing::expectThrows<std::overflow_error>([&] { (void)(huge * huge * huge * huge * huge); }, "huge * huge * huge * huge * huge");
}

namespace {

// A stream buffer that only counts the characters written to it.
class CountingStreamBuffer final : public std::streambuf {
public:
    [[nodiscard]] std::uint64_t count() const noexcept { return count_; }

protected:
    int_type overflow(int_type character) override
    {
        ++count_;
        return character;
    }
    std::streamsize xsputn(const char*, std::streamsize size) override
    {
        count_ += static_cast<std::uint64_t>(size);
        return size;
    }

private:
    std::uint64_t count_ = 0;
};

}

TEST_CASE(toStringRefusesTextsTooLongForAStringAndPointsToStreams)
{
    const Decimal huge("1e70000000"); // 70 million zeros: more than the 64 MiB a string may hold
    try {
        (void)huge.toString();
        Testing::expectTrue(false, "false");
    } catch (const std::length_error& error) {
        Testing::expectTrue(std::string(error.what()).find("writeTo") != std::string::npos, "std::string(error.what()).find(\"writeTo\") != std::string::npos");
    }
    Testing::expectEqual(huge.toString(true), std::string("1e70000000")); // scientific notation is always short

    CountingStreamBuffer counter;
    std::ostream countingStream(&counter);
    huge.writeTo(countingStream);
    Testing::expectEqual(counter.count(), 70000001u); // the stream has no such limit
}
