#include "NewType/MemoryBudget.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/Rational.hpp"

#include "tools/TestData.hpp"
#include "tools/Testing.hpp"

#include <cstdlib>
#include <format>
#include <fstream>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace NewType;

namespace {

Rational rational(std::string_view text) { return Rational(text); }

}

TEST_CASE(rationalOneThirdHasAnInfiniteRepeatingThree)
{
    const Rational third(1, 3);
    Testing::expectTrue(!third.hasFiniteDecimalExpansion(), "!third.hasFiniteDecimalExpansion()");
    Testing::expectEqual(third.toString(), std::string("1/3"));
    Testing::expectEqual(third.toRepeatingNotation(), std::string("0.(3)"));
    Testing::expectEqual(third.toFixedPlaces(5), std::string("0.33333"));
    Testing::expectEqual(third.toFixedPlaces(0), std::string("0"));

    const DecimalExpansion expansion = third.decimalExpansion();
    Testing::expectTrue(expansion.isInfinite(), "expansion.isInfinite()");
    Testing::expectTrue(!expansion.isFinite(), "!expansion.isFinite()");
    Testing::expectTrue(expansion.repeatingBlock.has_value(), "expansion.repeatingBlock.has_value()");
    Testing::expectEqual(expansion.repeatingBlock->digits, std::string("3"));
    Testing::expectTrue(!expansion.repeatingBlock->repetitionCount.has_value(), "!expansion.repeatingBlock->repetitionCount.has_value()"); // no end: repeats forever
    Testing::expectTrue(expansion.repeatingBlock->repeatsForever(), "expansion.repeatingBlock->repeatsForever()");
    Testing::expectEqual(expansion.nonRepeatingFractionDigits, std::string(""));
    Testing::expectEqual(expansion.periodLength(), 1u);
}

TEST_CASE(rationalChangingThePrecisionNeverLosesAnything)
{
    const Rational third(1, 3);
    // A longer expansion starts with the shorter one: only the number of 3s changes.
    for (std::uint64_t places : {1u, 7u, 50u, 200u, 1000u}) {
        Testing::expectEqual(third.toFixedPlaces(places), "0." + std::string(places, '3'));
    }
    const Rational twoThirds(2, 3);
    Testing::expectEqual(twoThirds.toFixedPlaces(30), "0." + std::string(30, '6')); // truncated: never ...67
    // Same with a richer quotient: the 60-digit prefix is the start of the 200-digit one.
    const Rational ratio(22, 7);
    const std::string long200 = ratio.toFixedPlaces(200);
    Testing::expectEqual(ratio.toFixedPlaces(60), long200.substr(0, long200.find('.') + 1 + 60));
    // A Decimal is truncated to the requested precision once and for all:
    const Decimal truncated = third.toDecimal(10);
    Testing::expectEqual(truncated.toString(), std::string("0.3333333333"));
    Testing::expectEqual(third.toDecimal(80).toString(), "0." + std::string(80, '3')); // nothing was lost meanwhile
}

TEST_CASE(rationalOneSeventhHasTheRepeatingBlock142857)
{
    const Rational seventh(1, 7);
    Testing::expectTrue(!seventh.hasFiniteDecimalExpansion(), "!seventh.hasFiniteDecimalExpansion()");
    Testing::expectEqual(seventh.toRepeatingNotation(), std::string("0.(142857)"));
    Testing::expectEqual(seventh.repeatingBlockLength().value(), 6u);
    Testing::expectEqual(seventh.nonRepeatingFractionLength(), 0u);

    const DecimalExpansion expansion = seventh.decimalExpansion();
    Testing::expectTrue(expansion.repeatingBlock.has_value(), "expansion.repeatingBlock.has_value()");
    Testing::expectEqual(expansion.repeatingBlock->digits, std::string("142857"));
    Testing::expectTrue(expansion.repeatingBlock->repeatsForever(), "expansion.repeatingBlock->repeatsForever()");

    // 142857 / 999999: the block over nines
    const auto overNines = expansion.repeatingBlockOverNines();
    Testing::expectTrue(overNines.has_value(), "overNines.has_value()");
    Testing::expectEqual(overNines->first, std::string("142857"));
    Testing::expectEqual(overNines->second, std::string("999999"));
    Testing::expectTrue(Rational(Integer("142857"), Integer("999999")) == seventh, "Rational(Integer(\"142857\"), Integer(\"999999\")) == seventh"); // 142857/999999 = 1/7
    Testing::expectEqual(seventh.toFixedPlaces(20), std::string("0.14285714285714285714"));
}

TEST_CASE(rationalFiniteExpansionsHaveNoRepeatingBlock)
{
    const Rational fiveQuarters(5, 4);
    Testing::expectTrue(fiveQuarters.hasFiniteDecimalExpansion(), "fiveQuarters.hasFiniteDecimalExpansion()");
    const DecimalExpansion expansion = fiveQuarters.decimalExpansion();
    Testing::expectTrue(expansion.isFinite(), "expansion.isFinite()");
    Testing::expectTrue(!expansion.isInfinite(), "!expansion.isInfinite()");
    Testing::expectTrue(!expansion.repeatingBlock.has_value(), "!expansion.repeatingBlock.has_value()");
    Testing::expectTrue(!expansion.repeatingBlockOverNines().has_value(), "!expansion.repeatingBlockOverNines().has_value()");
    Testing::expectEqual(expansion.integerDigits, std::string("1"));
    Testing::expectEqual(expansion.nonRepeatingFractionDigits, std::string("25"));
    Testing::expectEqual(fiveQuarters.toRepeatingNotation(), std::string("1.25"));
    Testing::expectEqual(fiveQuarters.repeatingBlockLength().value(), 0u);
    Testing::expectEqual(fiveQuarters.toFixedPlaces(5), std::string("1.25000")); // padded with zeros
    Testing::expectEqual(Rational(7).toRepeatingNotation(), std::string("7"));
    Testing::expectTrue(Rational().hasFiniteDecimalExpansion(), "Rational().hasFiniteDecimalExpansion()");
}

TEST_CASE(rationalPrefixBeforeTheRepeatingBlock)
{
    const Rational sixth(1, 6);
    const DecimalExpansion expansion = sixth.decimalExpansion();
    Testing::expectEqual(expansion.nonRepeatingFractionDigits, std::string("1"));
    Testing::expectEqual(expansion.repeatingBlock->digits, std::string("6"));
    Testing::expectEqual(sixth.toRepeatingNotation(), std::string("0.1(6)"));
    Testing::expectEqual(sixth.nonRepeatingFractionLength(), 1u);
    Testing::expectEqual(Rational(1, 12).toRepeatingNotation(), std::string("0.08(3)"));
    Testing::expectEqual(Rational(-1, 12).toRepeatingNotation(), std::string("-0.08(3)"));
    Testing::expectEqual(Rational(7, 3).toRepeatingNotation(), std::string("2.(3)"));
    Testing::expectEqual(Rational(1, 11).toRepeatingNotation(), std::string("0.(09)")); // the leading zero of the block stays
    Testing::expectEqual(Rational(1, 97).repeatingBlockLength().value(), 96u);
    Testing::expectEqual(Rational(1, 97).decimalExpansion().repeatingBlock->digits.size(), 96u);
}

TEST_CASE(rationalExactArithmeticHasNoRoundingError)
{
    const Rational third(1, 3);
    Testing::expectEqual((third * 3).toString(), std::string("1")); // never 0.999...
    Testing::expectEqual((third + third + third).toString(), std::string("1"));
    Testing::expectEqual((third + Rational(1, 6)).toString(), std::string("1/2")); // 0.(3) + 0.1(6) = 0.5
    Testing::expectEqual((Rational(1, 7) * 7).toString(), std::string("1"));
    Testing::expectEqual((Rational(1, 3) - Rational(1, 3)).toString(), std::string("0"));
    Testing::expectEqual((Rational(2, 3) / Rational(4, 9)).toString(), std::string("3/2"));
    Testing::expectEqual((Rational(-3, 4) * Rational(2, 9)).toString(), std::string("-1/6"));
    Testing::expectEqual((Rational(7, 2) % Rational(1)).toString(), std::string("1/2"));
    Testing::expectEqual((Rational(-7, 2) % Rational(1)).toString(), std::string("-1/2")); // sign of the dividend
    Testing::expectEqual(Math::power(Rational(3, 4), 3).toString(), std::string("27/64"));
    Testing::expectEqual(Math::power(Rational(3, 4), -2).toString(), std::string("16/9"));
    Testing::expectEqual(Math::power(Rational(5, 7), 0).toString(), std::string("1"));
    Testing::expectEqual(Rational(1, 3).reciprocal().toString(), std::string("3"));
    Testing::expectEqual(Math::abs(Rational(-2, 5)).toString(), std::string("2/5"));
}

TEST_CASE(rationalConstructionNormalizes)
{
    Testing::expectEqual(Rational(2, 4).toString(), std::string("1/2"));
    Testing::expectEqual(Rational(4, -6).toString(), std::string("-2/3"));
    Testing::expectEqual(Rational(-4, -6).toString(), std::string("2/3"));
    Testing::expectEqual(Rational(0, 5).toString(), std::string("0"));
    Testing::expectEqual(Rational(10, 5).toString(), std::string("2"));
    Testing::expectEqual(Rational(1000000000000000000ll * 3, 1000000000000000000ll * 6).toString(), std::string("1/2"));
    Testing::expectThrows<std::domain_error>([&] { (void)(Rational(1, 0)); }, "Rational(1, 0)");
    Testing::expectThrows<std::domain_error>([&] { (void)(Rational(1) / Rational(0)); }, "Rational(1) / Rational(0)");
    Testing::expectThrows<std::domain_error>([&] { (void)(Rational(1) % Rational(0)); }, "Rational(1) % Rational(0)");
    Testing::expectThrows<std::domain_error>([&] { (void)(Rational(0).reciprocal()); }, "Rational(0).reciprocal()");
    Testing::expectEqual(Rational(3, 7).numerator().toString(), std::string("3"));
    Testing::expectEqual(Rational(-3, 7).numerator().toString(), std::string("-3"));
    Testing::expectEqual(Rational(-3, 7).denominator().toString(), std::string("7"));
}

TEST_CASE(rationalParsesFractionsDecimalsAndRepeatingNotation)
{
    Testing::expectEqual(rational("3/4").toString(), std::string("3/4"));
    Testing::expectEqual(rational("-7").toString(), std::string("-7"));
    Testing::expectEqual(rational("1.25").toString(), std::string("5/4"));
    Testing::expectEqual(rational("1e-3").toString(), std::string("1/1000"));
    Testing::expectEqual(rational("2.5e2").toString(), std::string("250"));
    Testing::expectEqual(rational("1.5/3").toString(), std::string("1/2"));
    Testing::expectEqual(rational(" 6/8 ").toString(), std::string("3/4"));
    Testing::expectEqual(rational("0.(3)").toString(), std::string("1/3"));
    Testing::expectEqual(rational("-0.(3)").toString(), std::string("-1/3"));
    Testing::expectEqual(rational("0.1(6)").toString(), std::string("1/6"));
    Testing::expectEqual(rational("1.2(34)").toString(), std::string("611/495"));
    Testing::expectEqual(rational("0.(142857)").toString(), std::string("1/7"));
    Testing::expectEqual(rational("0.(9)").toString(), std::string("1")); // 0.999... is exactly 1
    Testing::expectEqual(rational("12.(9)").toString(), std::string("13"));
    Testing::expectEqual(rational(".(1)").toString(), std::string("1/9"));
    Testing::expectEqual(rational("3.(0)").toString(), std::string("3"));
    Testing::expectEqual(rational("0.0(3)").toString(), std::string("1/30"));
}

TEST_CASE(rationalRejectsMalformedText)
{
    for (const char* bad : {"", "  ", "abc", "1/", "/2", "1/2/3", "0.(", "0.()", "0.(3", "0.3)", "(3)", "0.(a)", "0.(3)(4)", "1.2.3", "--1"}) {
        bool rejected = false;
        try {
            (void)Rational(bad);
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        if (!rejected) {
            Testing::expectEqual(std::string("accepted: ") + bad, std::string("rejected"));
        }
    }
    Testing::expectThrows<std::domain_error>([&] { (void)(Rational("1/0")); }, "Rational(\"1/0\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(Rational("1/0.0")); }, "Rational(\"1/0.0\")");
}

TEST_CASE(rationalRepeatingBlockEndIsOptional)
{
    // No end: repeats forever; a finite end: the block repeats a bounded number of times.
    DecimalExpansion infinite;
    infinite.repeatingBlock = RepeatingBlock{"3", std::nullopt};
    Testing::expectTrue(infinite.isInfinite(), "infinite.isInfinite()");
    Testing::expectEqual(infinite.toRepeatingNotation(), std::string("0.(3)"));
    Testing::expectEqual(infinite.toFixedPlaces(6), std::string("0.333333"));

    DecimalExpansion bounded;
    bounded.repeatingBlock = RepeatingBlock{"3", std::uint64_t{3}}; // 0.333 and nothing more
    Testing::expectTrue(!bounded.isInfinite(), "!bounded.isInfinite()");
    Testing::expectTrue(bounded.isFinite(), "bounded.isFinite()");
    Testing::expectEqual(bounded.toRepeatingNotation(), std::string("0.333"));
    Testing::expectEqual(bounded.toFixedPlaces(6), std::string("0.333000"));
    Testing::expectTrue(!bounded.repeatingBlockOverNines().has_value(), "!bounded.repeatingBlockOverNines().has_value()");

    DecimalExpansion twice;
    twice.integerDigits = "1";
    twice.nonRepeatingFractionDigits = "2";
    twice.repeatingBlock = RepeatingBlock{"45", std::uint64_t{2}};
    twice.isNegative = true;
    Testing::expectEqual(twice.toRepeatingNotation(), std::string("-1.24545"));
    Testing::expectEqual(twice.toFixedPlaces(3), std::string("-1.245"));
    Testing::expectEqual(twice.toFixedPlaces(8), std::string("-1.24545000"));

    // no "-0.000"
    DecimalExpansion negativeZero;
    negativeZero.isNegative = true;
    Testing::expectEqual(negativeZero.toFixedPlaces(3), std::string("0.000"));
}

TEST_CASE(rationalFixedPlacesTruncateTowardZero)
{
    Testing::expectEqual(Rational(-1, 3).toFixedPlaces(4), std::string("-0.3333"));
    Testing::expectEqual(Rational(-1, 3).toFixedPlaces(0), std::string("0")); // no "-0"
    Testing::expectEqual(Rational(-5, 2).toFixedPlaces(0), std::string("-2"));
    Testing::expectEqual(Rational(1, 8).toFixedPlaces(2), std::string("0.12"));
    Testing::expectEqual(Rational(123456789, 1000).toFixedPlaces(1), std::string("123456.7"));
    Testing::expectEqual(Rational(1, 1000000).toFixedPlaces(3), std::string("0.000"));
}

TEST_CASE(rationalVeryLongPeriodsAreMeasuredWithoutBeingMaterialized)
{
    // 1/(10^9+7): a period of more than a billion digits, measured without long division.
    const Rational huge(1, 1000000007);
    Testing::expectEqual(huge.repeatingBlockLength().value(), 1000000006ull);
    Testing::expectThrows<std::length_error>([&] { (void)(huge.decimalExpansion()); }, "huge.decimalExpansion()"); // limit of 10 million digits
    Testing::expectThrows<std::length_error>([&] { (void)(huge.toRepeatingNotation()); }, "huge.toRepeatingNotation()");
    // ...but any number of decimal places can still be asked for:
    const std::string fifty = huge.toFixedPlaces(50);
    Testing::expectEqual(fifty, std::string("0.00000000099999999300000004899999965700000240099998")); // 1/(10^9+7) = 10^-9 (1 - 7 10^-9 + ...)
}

TEST_CASE(rationalHugeDenominatorsFallBackToSimulationWithACap)
{
    // 10^20 - 1 exceeds 64 bits: the period (20) is found by following the remainders.
    const Rational nearPowerOfTen(Integer(1), Integer("99999999999999999999"));
    Testing::expectEqual(nearPowerOfTen.repeatingBlockLength().value(), 20u);
    Testing::expectEqual(nearPowerOfTen.decimalExpansion().repeatingBlock->digits, std::string("00000000000000000001"));
    // 3^70 > 2^64: the period 3^68 ~ 2.8e32 is out of reach, so it is unknown rather than an endless loop.
    const Rational tooLong(Integer(1), Integer("2503155504993241601315571986085849")); // 3^70
    Testing::expectTrue(!tooLong.repeatingBlockLength(100000).has_value(), "!tooLong.repeatingBlockLength(100000).has_value()");
    Testing::expectThrows<std::length_error>([&] { (void)(tooLong.decimalExpansion(100000)); }, "tooLong.decimalExpansion(100000)");
    // The decimal places stay available:
    Testing::expectEqual(tooLong.toDecimal(5).toString(true), std::string("3.9949e-34"));
}

TEST_CASE(rationalConvertsFromAndToDecimalTypesExactly)
{
    Testing::expectTrue(Rational(Decimal("0.1")) == Rational(1, 10), "Rational(Decimal(\"0.1\")) == Rational(1, 10)");
    Testing::expectEqual(Rational(Decimal("-123.456")).toString(), std::string("-15432/125"));
    Testing::expectEqual(Rational(Fractional("0.125")).toString(), std::string("1/8"));
    Testing::expectEqual(Rational(Decimal("1e30")).toString(), "1" + std::string(30, '0'));
    Testing::expectEqual(Rational(Decimal("1e-30")).toString(), "1/1" + std::string(30, '0'));
    Testing::expectEqual(Rational(Decimal("2.5e-20")).toString(), std::string("1/40000000000000000000"));

    Testing::expectEqual(Rational(5, 4).toExactDecimal()->toString(), std::string("1.25"));
    Testing::expectEqual(Rational(-3, 8).toExactDecimal()->toString(), std::string("-0.375"));
    Testing::expectTrue(!Rational(1, 3).toExactDecimal().has_value(), "!Rational(1, 3).toExactDecimal().has_value()");
    Testing::expectEqual(Rational(1, 3).toDecimal(20).toString(), "0." + std::string(20, '3'));
    Testing::expectEqual(Rational(2, 3).toDecimal(20).toString(), "0." + std::string(20, '6'));
    Testing::expectEqual(Rational(1, 3).toDecimalTruncatedToPlaces(7).toString(), std::string("0.3333333"));

    // Decimal truncates the quotient, Rational keeps it exact.
    const Decimal truncatedQuotient = Decimal("1") / Decimal("3");
    const Rational exactQuotient = Rational(Decimal(1)) / Decimal(3);
    Testing::expectTrue(truncatedQuotient * Decimal("3") != Decimal("1"), "truncatedQuotient * Decimal(\"3\") != Decimal(\"1\")"); // 0.999...9
    Testing::expectTrue((exactQuotient * 3) == Rational(1), "(exactQuotient * 3) == Rational(1)"); // exactly 1
}

TEST_CASE(rationalMixedOperationsWithDecimalsAreExact)
{
    const Rational third(1, 3);
    Testing::expectEqual((third + Decimal("0.5")).toString(), std::string("5/6"));
    Testing::expectEqual((Decimal("0.5") + third).toString(), std::string("5/6"));
    Testing::expectEqual((third * Integer(6)).toString(), std::string("2"));
    Testing::expectEqual((Integer(1) / Rational(3)).toString(), std::string("1/3"));
    Testing::expectEqual((third - Fractional("0.25")).toString(), std::string("1/12"));
    Testing::expectEqual((third + 1).toString(), std::string("4/3"));
    Testing::expectTrue(third == Rational("0.(3)"), "third == Rational(\"0.(3)\")");
    Testing::expectTrue(third < Decimal("0.34"), "third < Decimal(\"0.34\")");
    Testing::expectTrue(third > Decimal("0.33"), "third > Decimal(\"0.33\")");
    Testing::expectTrue(Rational(1, 4) == Decimal("0.25"), "Rational(1, 4) == Decimal(\"0.25\")");
}

TEST_CASE(rationalIntegerPartsAndRounding)
{
    struct Case {
        const char* value;
        const char* integerPart;
        const char* floorValue;
        const char* ceilValue;
        const char* roundValue;
        const char* fractional;
    };
    const Case cases[] = {
        {"7/2", "3", "3", "4", "4", "1/2"},
        {"-7/2", "-3", "-4", "-3", "-4", "-1/2"},
        {"1/3", "0", "0", "1", "0", "1/3"},
        {"-1/3", "0", "-1", "0", "0", "-1/3"},
        {"2/3", "0", "0", "1", "1", "2/3"},
        {"5", "5", "5", "5", "5", "0"},
        {"-5", "-5", "-5", "-5", "-5", "0"},
        {"0", "0", "0", "0", "0", "0"},
        {"22/7", "3", "3", "4", "3", "1/7"},
        {"-22/7", "-3", "-4", "-3", "-3", "-1/7"},
    };
    for (const auto& c : cases) {
        const Rational value(c.value);
        Testing::expectEqual(Integer(value).toString(), std::string(c.integerPart));
        Testing::expectEqual(Math::floor(value).toString(), std::string(c.floorValue));
        Testing::expectEqual(Math::ceil(value).toString(), std::string(c.ceilValue));
        Testing::expectEqual(Math::round(value).toString(), std::string(c.roundValue));
        Testing::expectEqual(value.fractionalPart().toString(), std::string(c.fractional));
    }
}

TEST_CASE(rationalFieldAxiomsHoldOnRandomFractions)
{
    std::mt19937_64 rng(0xF1E1D);
    auto randomRational = [&] {
        const std::int64_t numerator = static_cast<std::int64_t>(rng() % 2000001) - 1000000;
        const std::int64_t denominator = 1 + static_cast<std::int64_t>(rng() % 5000);
        return Rational(numerator, denominator);
    };
    for (int round = 0; round < 400; ++round) {
        const Rational a = randomRational(), b = randomRational(), c = randomRational();
        Testing::expectTrue(((a + b) - b) == a, "((a + b) - b) == a");
        Testing::expectTrue((a + b) == (b + a), "(a + b) == (b + a)");
        Testing::expectTrue((a * b) == (b * a), "(a * b) == (b * a)");
        Testing::expectTrue((a * (b + c)) == (a * b + a * c), "(a * (b + c)) == (a * b + a * c)");
        Testing::expectTrue(((a + b) + c) == (a + (b + c)), "((a + b) + c) == (a + (b + c))");
        if (!b.isZero()) {
            Testing::expectTrue(((a * b) / b) == a, "((a * b) / b) == a");
            Testing::expectTrue((a / b) * b == a, "(a / b) * b == a");
            // a = b trunc(a / b) + (a mod b)
            Testing::expectEqual(b * Integer(a / b) + a % b, a);
        }
        // the order agrees with addition
        if (a < b) {
            Testing::expectTrue((a + c) < (b + c), "(a + c) < (b + c)");
        }
        // the repeating notation reads back as the same fraction
        Testing::expectTrue(Rational(a.toRepeatingNotation()) == a, "Rational(a.toRepeatingNotation()) == a");
    }
}

std::string expectedRationalResultOf(const std::vector<std::string>& fields)
{
    const std::string& operation = fields[0];
    if (operation == "PATTERN") {
        return fields[2] + " " + fields[3] + " " + fields[4] + " " + fields[5];
    }
    if (operation == "FINITE" || operation == "NOTATION" || operation == "PARSE" || operation == "PERIOD") {
        return fields[2];
    }
    return fields[3];
}

std::string actualRationalResultOf(const std::vector<std::string>& fields)
{
    const std::string& operation = fields[0];
    if (operation == "ADD") {
        return (rational(fields[1]) + rational(fields[2])).toString();
    }
    if (operation == "SUB") {
        return (rational(fields[1]) - rational(fields[2])).toString();
    }
    if (operation == "MUL") {
        return (rational(fields[1]) * rational(fields[2])).toString();
    }
    if (operation == "DIV") {
        return (rational(fields[1]) / rational(fields[2])).toString();
    }
    if (operation == "REM") {
        return (rational(fields[1]) % rational(fields[2])).toString();
    }
    if (operation == "CMP") {
        return std::to_string(rational(fields[1]).compare(rational(fields[2])));
    }
    if (operation == "FINITE") {
        return rational(fields[1]).hasFiniteDecimalExpansion() ? "1" : "0";
    }
    if (operation == "FIXED") {
        return rational(fields[1]).toFixedPlaces(std::stoull(fields[2]));
    }
    if (operation == "FLOAT") {
        return rational(fields[1]).toDecimal(std::stoll(fields[2])).toString();
    }
    if (operation == "PATTERN") {
        const DecimalExpansion expansion = rational(fields[1]).decimalExpansion();
        const std::string block = expansion.repeatingBlock ? expansion.repeatingBlock->digits : "";
        return std::string(expansion.isNegative ? "1" : "0") + " " + expansion.integerDigits + " " + (expansion.nonRepeatingFractionDigits.empty() ? "-" : expansion.nonRepeatingFractionDigits) + " " + (block.empty() ? "-" : block);
    }
    if (operation == "NOTATION") {
        return rational(fields[1]).toRepeatingNotation();
    }
    if (operation == "PARSE") {
        return rational(fields[1]).toString();
    }
    if (operation == "PERIOD") {
        return std::to_string(rational(fields[1]).repeatingBlockLength().value_or(~0ull));
    }
    return "unknown operation " + operation;
}

// tests/data/RationalOperations.txt comes from Python's fractions.Fraction, with repeating blocks found by long
// division and cycle detection (tests/tools/GenerateRationalOperations.py).
TEST_CASE(rationalMatchesPythonFractions)
{
    const std::vector<Testing::DataLine> lines = Testing::readTestData("RationalOperations.txt");
    Testing::MismatchReport mismatches;
    for (const Testing::DataLine& line : lines) {
        const std::string expected = expectedRationalResultOf(line.fields);
        std::string actual;
        try {
            actual = actualRationalResultOf(line.fields);
        } catch (const std::exception& error) {
            actual = std::string("exception: ") + error.what();
        }
        if (actual != expected) {
            mismatches.record(line, actual, expected);
        }
    }
    Testing::expectTrue(lines.size() > 10000, "the whole reference file was read");
    mismatches.expectNone();
}

TEST_CASE(rationalLongExpansionsWithShortPeriodsMatchTheirDigits)
{
    // The expansions take a prefix and a periodic segment instead of a division; their text says the same digits.
    const std::pair<long long, long long> fractions[] = {{1, 7}, {-22, 7}, {1, 97}, {123456, 990}, {5, 168}, {1000000007, 3}, {1, 9999991}, {-3, 1024}, {7, 6}, {1, 81}};
    for (const auto& [numerator, denominator] : fractions) {
        const Rational value(numerator, denominator);
        for (std::uint64_t places : {4096u, 4097u, 4113u, 5000u, 18000u, 100003u}) {
            const std::string expected = value.decimalExpansion().toFixedPlaces(places);
            if (value.toFixedPlaces(places) != expected) {
                Testing::fail(std::format("{}/{} to {} places differs from its expansion", numerator, denominator, places));
            }
            const Decimal truncated = value.toDecimalTruncatedToPlaces(places);
            const Rational back = Rational(truncated);
            const Rational unit = Math::power(Rational(10), -static_cast<std::int64_t>(places));
            if (!(Math::abs(value - back) < unit) || Math::abs(back) > Math::abs(value)) {
                Testing::fail(std::format("{}/{} truncated to {} places is not truncated toward zero", numerator, denominator, places));
            }
        }
    }
}

TEST_CASE(rationalLongPeriodicExpansionsTakeLittleMemory)
{
    const std::uint64_t before = memoryInUse();
    const Decimal sevenths = Rational(22, 7).toDecimalTruncatedToPlaces(10'000'000);
    Testing::expectTrue(memoryInUse() - before < 4096, "ten million places of 22/7 take a few limbs");
    Testing::expectEqual(sevenths.significantDigitCount(), 10'000'001u);
    const Decimal doubled = sevenths + sevenths;
    Testing::expectTrue(memoryInUse() - before < 16384, "their sum stays periodic");
    const std::string digits = doubled.toString();
    Testing::expectEqual(digits.substr(0, 20), std::string("6.285714285714285714"));
    Testing::expectEqual(digits.substr(digits.size() - 12), std::string("142857142856")); // twice ...571428571428
}
