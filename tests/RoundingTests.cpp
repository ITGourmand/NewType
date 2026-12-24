#include "NewType/DecimalNumber.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/Rational.hpp"

#include "tools/TestData.hpp"
#include "tools/Testing.hpp"

#include <array>
#include <string>
#include <string_view>

using namespace NewType;

namespace {

constexpr std::array<std::pair<std::string_view, RoundingMode>, 7> namedModes{{
    {"HalfEven", RoundingMode::HalfEven},
    {"HalfAwayFromZero", RoundingMode::HalfAwayFromZero},
    {"HalfTowardZero", RoundingMode::HalfTowardZero},
    {"TowardZero", RoundingMode::TowardZero},
    {"AwayFromZero", RoundingMode::AwayFromZero},
    {"Floor", RoundingMode::Floor},
    {"Ceiling", RoundingMode::Ceiling},
}};

RoundingMode modeNamed(std::string_view name)
{
    for (const auto& [modeName, mode] : namedModes) {
        if (modeName == name) {
            return mode;
        }
    }
    Testing::fail("unknown rounding mode " + std::string(name));
}

Precision precisionOf(const std::string& kind, const std::string& count, RoundingMode mode)
{
    return kind == "S" ? Precision::significantDigits(std::stoll(count), mode) : Precision::decimalPlaces(std::stoll(count), mode);
}

std::string roundedText(std::string_view value, const Precision& precision) { return Decimal(value).rounded(precision).toString(); }

}

// tests/data/RoundingOperations.txt comes from Python's fractions (tests/tools/GenerateRoundingOperations.py).
TEST_CASE(roundingMatchesExactFractionsInEveryMode)
{
    const std::vector<Testing::DataLine> lines = Testing::readTestData("RoundingOperations.txt");
    Testing::MismatchReport mismatches;
    for (const Testing::DataLine& line : lines) {
        const std::vector<std::string>& fields = line.fields;
        std::string actual;
        std::string expected;
        try {
            if (fields[0] == "ROUND") {
                expected = fields[5];
                const Precision precision = precisionOf(fields[3], fields[4], modeNamed(fields[2]));
                actual = Decimal(fields[1]).rounded(precision).toString();
                Decimal inPlace(fields[1]);
                inPlace.roundTo(precision);
                if (inPlace.toString() != actual) {
                    actual += " but roundTo gives " + inPlace.toString();
                }
            } else {
                expected = fields[6];
                const Precision precision = precisionOf(fields[4], fields[5], modeNamed(fields[3]));
                const Decimal dividend(fields[1]);
                const Decimal divisor(fields[2]);
                actual = Math::divide(dividend, divisor, precision).toString();
                const std::string throughRational = (Rational(dividend) / divisor).toDecimal(precision).toString();
                if (throughRational != actual) {
                    actual += " but the fraction gives " + throughRational;
                }
            }
        } catch (const std::exception& error) {
            actual = std::string("exception: ") + error.what();
        }
        if (actual != expected) {
            mismatches.record(line, actual, expected);
        }
    }
    Testing::expectTrue(lines.size() > 12000, "the whole reference file was read");
    mismatches.expectNone();
}

TEST_CASE(roundingModesOnTies)
{
    const Precision places = Precision::decimalPlaces(2);
    Testing::expectEqual(roundedText("0.125", places), std::string("0.12"));
    Testing::expectEqual(roundedText("0.135", places), std::string("0.14"));
    Testing::expectEqual(roundedText("-0.125", places), std::string("-0.12"));
    Testing::expectEqual(roundedText("0.125", places.with(RoundingMode::HalfAwayFromZero)), std::string("0.13"));
    Testing::expectEqual(roundedText("-0.125", places.with(RoundingMode::HalfAwayFromZero)), std::string("-0.13"));
    Testing::expectEqual(roundedText("0.135", places.with(RoundingMode::HalfTowardZero)), std::string("0.13"));
    Testing::expectEqual(roundedText("0.1350000000000000000000000000001", places.with(RoundingMode::HalfTowardZero)), std::string("0.14"));
    Testing::expectEqual(roundedText("0.129", places.with(RoundingMode::TowardZero)), std::string("0.12"));
    Testing::expectEqual(roundedText("0.121", places.with(RoundingMode::AwayFromZero)), std::string("0.13"));
    Testing::expectEqual(roundedText("0.12", places.with(RoundingMode::AwayFromZero)), std::string("0.12"));
    Testing::expectEqual(roundedText("-0.121", places.with(RoundingMode::Floor)), std::string("-0.13"));
    Testing::expectEqual(roundedText("0.129", places.with(RoundingMode::Floor)), std::string("0.12"));
    Testing::expectEqual(roundedText("-0.129", places.with(RoundingMode::Ceiling)), std::string("-0.12"));
    Testing::expectEqual(roundedText("0.121", places.with(RoundingMode::Ceiling)), std::string("0.13"));
}

TEST_CASE(roundingCarriesAndVanishingValues)
{
    Testing::expectEqual(roundedText("9.995", Precision::decimalPlaces(2)), std::string("10"));
    Testing::expectEqual(roundedText("999999999999999999.5", Precision::decimalPlaces(0)), std::string("1000000000000000000"));
    Testing::expectEqual(roundedText("99.5", Precision::significantDigits(2)), std::string("100"));
    Testing::expectEqual(roundedText("0.00999", Precision::significantDigits(1)), std::string("0.01"));
    Testing::expectEqual(roundedText("1e-30", Precision::decimalPlaces(2)), std::string("0"));
    Testing::expectEqual(roundedText("1e-30", Precision::decimalPlaces(2, RoundingMode::Ceiling)), std::string("0.01"));
    Testing::expectEqual(roundedText("-1e-30", Precision::decimalPlaces(2, RoundingMode::Floor)), std::string("-0.01"));
    Testing::expectEqual(roundedText("-1e-30", Precision::decimalPlaces(2, RoundingMode::Ceiling)), std::string("0"));
    Testing::expectTrue(!Decimal("-1e-30").rounded(Precision::decimalPlaces(2)).isNegative(), "a value rounded to zero has no sign");
    Testing::expectEqual(roundedText("1234.5678", Precision::decimalPlaces(-2)), std::string("1200"));
    Testing::expectEqual(roundedText("1250", Precision::decimalPlaces(-2)), std::string("1200"));
    Testing::expectEqual(roundedText("1350", Precision::decimalPlaces(-2)), std::string("1400"));
    Testing::expectEqual(roundedText("49", Precision::decimalPlaces(-2)), std::string("0"));
    Testing::expectEqual(roundedText("51", Precision::decimalPlaces(-2)), std::string("100"));
    Testing::expectEqual(roundedText("0", Precision::significantDigits(3)), std::string("0"));
    Testing::expectEqual(roundedText("123.456", Precision::significantDigits(50)), std::string("123.456"));
    Testing::expectEqual(roundedText("123.456", Precision::decimalPlaces(50)), std::string("123.456"));
    Testing::expectEqual(Decimal("1e1000000000").rounded(Precision::significantDigits(5)).toString(true), std::string("1e1000000000"));
    Testing::expectEqual(Decimal("1.23456789e1000000000").rounded(Precision::significantDigits(5)).toString(true), std::string("1.2346e1000000000"));
    Testing::expectEqual(Decimal("1.23456789e-1000000000").rounded(Precision::significantDigits(5)).toString(true), std::string("1.2346e-1000000000"));
    Testing::expectEqual(Decimal("1e1000000000").rounded(Precision::decimalPlaces(-1000000001)).toString(), std::string("0"));
    Testing::expectEqual(Decimal("5e1000000000").rounded(Precision::decimalPlaces(-1000000001, RoundingMode::HalfAwayFromZero)).toString(true), std::string("1e1000000001"));
}

TEST_CASE(roundedDivisionIsCorrect)
{
    Testing::expectEqual(Math::divide(Decimal(2), Decimal(3), Precision::significantDigits(5)).toString(), std::string("0.66667"));
    Testing::expectEqual(Math::divide(Decimal(2), Decimal(3), Precision::significantDigits(5, RoundingMode::TowardZero)).toString(), std::string("0.66666"));
    Testing::expectEqual(Math::divide(Decimal(1), Decimal(8), Precision::decimalPlaces(2)).toString(), std::string("0.12"));
    Testing::expectEqual(Math::divide(Decimal(3), Decimal(8), Precision::decimalPlaces(2)).toString(), std::string("0.38"));
    Testing::expectEqual(Math::divide(Decimal(-7), Decimal(2), Precision::decimalPlaces(0, RoundingMode::Floor)).toString(), std::string("-4"));
    Testing::expectEqual(Math::divide(Decimal(1), Decimal("1e40"), Precision::decimalPlaces(10)).toString(), std::string("0"));
    Testing::expectEqual(Math::divide(Decimal(1), Decimal("1e40"), Precision::decimalPlaces(10, RoundingMode::AwayFromZero)).toString(), std::string("0.0000000001"));
    Testing::expectEqual(Math::divide(Decimal(0), Decimal(7), Precision::significantDigits(10)).toString(), std::string("0"));

    Testing::expectEqual(Integer(Math::divide(Integer(-7), 2, Precision::decimalPlaces(0, RoundingMode::Floor))), Integer(-4));

    Testing::expectEqual(Rational("2/3").toDecimal(Precision::decimalPlaces(3)).toString(), std::string("0.667"));
    Testing::expectEqual(Rational("1/3").toFixedPlaces(4, RoundingMode::HalfEven), std::string("0.3333"));
    Testing::expectEqual(Rational("5/2").toFixedPlaces(2, RoundingMode::HalfEven), std::string("2.50"));
    Testing::expectEqual(Rational("5").toFixedPlaces(3, RoundingMode::HalfEven), std::string("5.000"));
    Testing::expectEqual(Rational("5/2").toFixedPlaces(0, RoundingMode::HalfEven), std::string("2"));
    Testing::expectEqual(Rational("7/2").toFixedPlaces(0, RoundingMode::HalfEven), std::string("4"));
    Testing::expectEqual(Rational("-1/1000").toFixedPlaces(2, RoundingMode::HalfEven), std::string("0.00"));
    Testing::expectEqual(Rational("5/2").rounded(RoundingMode::HalfEven).toString(), std::string("2"));
    Testing::expectEqual(Rational("-5/2").rounded(RoundingMode::HalfAwayFromZero).toString(), std::string("-3"));
    Testing::expectEqual(Rational("-5/2").rounded(RoundingMode::Ceiling).toString(), std::string("-2"));

    Testing::expectThrows<std::domain_error>([] { (void)Math::divide(Decimal(1), Decimal(0), Precision::significantDigits(5)); }, "a zero divisor");
    Testing::expectThrows<std::invalid_argument>([] { (void)Precision::significantDigits(0); }, "no significant digit");
    Testing::expectThrows<std::invalid_argument>([] { (void)Precision::significantDigits(-3); }, "a negative count of digits");
}

TEST_CASE(quotientsThatEndTakeAnyPrecision)
{
    constexpr std::int64_t absurd = 1'000'000'000'000'000;
    for (const Precision precision : {Precision::significantDigits(absurd), Precision::decimalPlaces(absurd, RoundingMode::Ceiling)}) {
        Testing::expectEqual(Math::divide(Decimal(3), Decimal(24), precision).toString(), std::string("0.125"));
        Testing::expectEqual(Rational(Integer(-7), Math::power(Integer(2), 40)).toDecimal(precision).toString(), std::string("-0.0000000000063664629124104976654052734375"));
        Testing::expectEqual(Rational(5).toDecimal(precision).toString(), std::string("5"));
        Testing::expectEqual(Math::power(Decimal("6.25"), Decimal("-1.5"), precision).toString(), std::string("0.064"));
        // One limb repeated.
        const Decimal lastPlace("1e-" + std::to_string(absurd));
        Testing::expectTrue(3 * Math::divide(Decimal(1), Decimal(3), precision) == 1 + (precision.mode() == RoundingMode::Ceiling ? 2 : -1) * lastPlace, "three thirds");
        Testing::expectThrows<std::length_error>([&] { (void)Math::divide(Decimal(1), Decimal(1'000'000'007), precision); }, "a repeating block of a billion digits");
    }
    Testing::expectThrows<std::overflow_error>([] { (void)Math::divide(Decimal(1), Decimal(7), Precision::significantDigits(std::numeric_limits<std::int64_t>::max() - 1)); }, "digits below the smallest exponent");
}

TEST_CASE(roundedDivisionOfLongNumbers)
{
    // 1/7 has the period 142857: the digits at any length are known.
    const Decimal sevenths = Math::divide(Decimal(1), Decimal(7), Precision::significantDigits(6000));
    const std::string text = sevenths.toString();
    Testing::expectEqual(text.size(), std::size_t{6002});
    for (std::size_t index = 0; index < 6000; ++index) {
        Testing::expectEqual(text[index + 2], "142857"[index % 6]);
    }
    // 2/3 = 0.666...67 rounded, 0.666...6 truncated.
    const std::string rounded = Math::divide(Decimal(2), Decimal(3), Precision::decimalPlaces(5000)).toString();
    Testing::expectEqual(rounded, "0." + std::string(4999, '6') + "7");
    const std::string truncated = Math::divide(Decimal(2), Decimal(3), Precision::decimalPlaces(5000, RoundingMode::TowardZero)).toString();
    Testing::expectEqual(truncated, "0." + std::string(5000, '6'));
    // (10^3000 - 1) / 10^3000 rounds up to 1 at any shorter precision.
    const Decimal nines = Decimal("1e3000") - Decimal(1);
    Testing::expectEqual(Math::divide(nines, Decimal("1e3000"), Precision::significantDigits(2999)).toString(), std::string("1"));
    Testing::expectEqual(Math::divide(nines, Decimal("1e3000"), Precision::significantDigits(2999, RoundingMode::TowardZero)).toString(), "0." + std::string(2999, '9'));
    Testing::expectEqual(Math::divide(nines, Decimal("1e3000"), Precision::significantDigits(3000)).toString(), "0." + std::string(3000, '9'));
}
