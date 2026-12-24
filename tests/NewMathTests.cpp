#include "NewType/NewMath.hpp"
#include "NewType/Number.hpp"

#include "tools/TestData.hpp"
#include "tools/Testing.hpp"

#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using namespace NewType;

namespace {

Decimal decimal(std::string_view text) { return Decimal(text); }

Decimal applyFunction(const std::string& name, const Decimal& argument, std::int64_t digits)
{
    if (name == "sqrt") {
        return Math::sqrt(argument, digits);
    }
    if (name == "exp") {
        return Math::exp(argument, digits);
    }
    if (name == "ln") {
        return Math::ln(argument, digits);
    }
    if (name == "log10") {
        return Math::log10(argument, digits);
    }
    if (name == "log2") {
        return Math::log2(argument, digits);
    }
    if (name == "sin") {
        return Math::sin(argument, digits);
    }
    if (name == "cos") {
        return Math::cos(argument, digits);
    }
    if (name == "tan") {
        return Math::tan(argument, digits);
    }
    if (name == "atan") {
        return Math::atan(argument, digits);
    }
    throw std::invalid_argument("unknown function " + name);
}

// |actual - expected| <= one unit of the last significant digit of expected.
bool withinOneUlp(const Decimal& actual, const Decimal& expected, std::int64_t digits)
{
    if (expected.isZero()) {
        return actual.isZero();
    }
    const Decimal ulp = decimal("1e" + std::to_string(expected.leadingDigitExponent() - digits + 1));
    return Math::abs(actual - expected) <= ulp;
}

}

// tests/data/MathFunctions.txt comes from mpmath (tests/tools/GenerateMathFunctions.py).
TEST_CASE(mathMatchesMpmath)
{
    const std::vector<Testing::DataLine> lines = Testing::readTestData("MathFunctions.txt");
    Testing::MismatchReport mismatches;
    for (const Testing::DataLine& line : lines) {
        const std::vector<std::string>& fields = line.fields;
        const std::string& name = fields[0];
        Decimal actual;
        Decimal expected;
        std::int64_t digits = 0;
        std::string error;
        try {
            if (name == "pi" || name == "e") {
                digits = std::stoll(fields[1]);
                expected = decimal(fields[2]);
                actual = name == "pi" ? Math::pi(digits) : Math::e(digits);
            } else if (name == "pow") {
                digits = std::stoll(fields[3]);
                expected = decimal(fields[4]);
                actual = Math::power(decimal(fields[1]), decimal(fields[2]), digits);
            } else {
                digits = std::stoll(fields[2]);
                expected = decimal(fields[3]);
                actual = applyFunction(name, decimal(fields[1]), digits);
            }
        } catch (const std::exception& exception) {
            error = std::string("exception: ") + exception.what();
        }
        // Correct rounding: the very digits of the reference.
        if (!error.empty() || !(actual == expected)) {
            mismatches.record(line, error.empty() ? actual.toString(true) : error, expected.toString(true));
        }
    }
    Testing::expectTrue(lines.size() > 1000, "the whole reference file was read");
    mismatches.expectNone();
}

TEST_CASE(mathConstants)
{
    Testing::expectEqual(Math::pi(1).toString(), std::string("3"));
    Testing::expectEqual(Math::pi(2).toString(), std::string("3.1"));
    Testing::expectEqual(Math::pi(10).toString(), std::string("3.141592654"));
    Testing::expectEqual(Math::pi(50).toString(), std::string("3.1415926535897932384626433832795028841971693993751"));
    Testing::expectEqual(Math::e(3).toString(), std::string("2.72"));
    Testing::expectEqual(Math::ln2(20).toString(), std::string("0.69314718055994530942"));
    Testing::expectEqual(Math::ln10(20).toString(), std::string("2.302585092994045684"));
    // The cache changes no result, whatever the order of the precisions.
    const Decimal p100 = Math::pi(100);
    Testing::expectEqual(Math::pi(20).toString(), std::string("3.1415926535897932385"));
    Testing::expectTrue(Math::pi(100) == p100, "Math::pi(100) == p100");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(Math::pi(0)); }, "Math::pi(0)");
}

TEST_CASE(constantsHaveTheirPublishedDigits)
{
    std::map<std::string, std::vector<Testing::DataLine>> linesOf;
    for (Testing::DataLine& line : Testing::readTestData("PublishedDigits.txt")) {
        linesOf[line.fields[0]].push_back(std::move(line));
    }
    Testing::expectEqual(linesOf.size(), std::size_t{6});
    Testing::MismatchReport mismatches;
    for (const auto& [constant, lines] : linesOf) {
        const std::int64_t places = std::stoll(lines.back().fields[1]);
        const std::string text = Number(constant).toDecimal(Precision::decimalPlaces(places, RoundingMode::TowardZero)).toString();
        const std::size_t point = text.find('.');
        for (const Testing::DataLine& line : lines) {
            const std::string& published = line.fields[2];
            const std::string digits = text.substr(point + 1 + std::stoull(line.fields[1]) - published.size(), published.size());
            if (digits != published) {
                mismatches.record(line, digits, published);
            }
        }
    }
    mismatches.expectNone();
}

TEST_CASE(mathSqrt)
{
    Testing::expectEqual(Math::sqrt(decimal("4")).toString(), std::string("2"));
    Testing::expectEqual(Math::sqrt(decimal("0.25")).toString(), std::string("0.5"));
    Testing::expectEqual(Math::sqrt(decimal("1e100")).toString(), "1" + std::string(50, '0'));
    Testing::expectEqual(Math::sqrt(decimal("0")).toString(), std::string("0"));
    Testing::expectEqual(Math::sqrt(decimal("2")).toString(), std::string("1.4142135623730950488016887242096980785696718753769"));
    // The exact root of a perfect square with many digits.
    const Decimal root = decimal("123456789012345678901234567890.5");
    Testing::expectTrue(Math::sqrt(root * root, 100) == root, "Math::sqrt(root * root, 100) == root");
    Testing::expectThrows<std::domain_error>([&] { (void)(Math::sqrt(decimal("-1"))); }, "Math::sqrt(decimal(\"-1\"))");
    // Rounded to nearest: the true root is within half a unit of the last digit.
    const Decimal s = Math::sqrt(decimal("2"), 30);
    const Decimal halfUlp = decimal("5e-30");
    Testing::expectTrue((s - halfUlp) * (s - halfUlp) <= decimal("2"), "(s - halfUlp) * (s - halfUlp) <= decimal(\"2\")");
    Testing::expectTrue(decimal("2") <= (s + halfUlp) * (s + halfUlp), "decimal(\"2\") <= (s + halfUlp) * (s + halfUlp)");
}

TEST_CASE(mathRoundsTheFunctionsOfTinyNumbers)
{
    // Every function is a hair away from a decimal: the directed roundings must see on which side.
    const Precision nearest = Precision::significantDigits(20);
    const Precision up = nearest.with(RoundingMode::Ceiling);
    const Precision down = nearest.with(RoundingMode::Floor);
    const Decimal tiny("1e-5000");
    const auto text = [](const Decimal& value) { return value.toString(true); };
    Testing::expectEqual(text(Math::exp(tiny, up)), std::string("1.0000000000000000001e0"));
    Testing::expectEqual(text(Math::exp(-tiny, down)), std::string("9.9999999999999999999e-1"));
    Testing::expectEqual(text(Math::exp(tiny, nearest)), std::string("1e0"));
    Testing::expectEqual(text(Math::sin(tiny, down)), std::string("9.9999999999999999999e-5001"));
    Testing::expectEqual(text(Math::sin(tiny, up)), std::string("1e-5000"));
    Testing::expectEqual(text(Math::cos(tiny, down)), std::string("9.9999999999999999999e-1"));
    Testing::expectEqual(text(Math::tan(tiny, up)), std::string("1.0000000000000000001e-5000"));
    Testing::expectEqual(text(Math::sinh(tiny, nearest)), std::string("1e-5000"));
    Testing::expectEqual(text(Math::sinh(tiny, up)), std::string("1.0000000000000000001e-5000"));
    Testing::expectEqual(text(Math::tanh(tiny, down)), std::string("9.9999999999999999999e-5001"));
    Testing::expectEqual(text(Math::cosh(tiny, up)), std::string("1.0000000000000000001e0"));
    Testing::expectEqual(text(Math::atan(tiny, down)), std::string("9.9999999999999999999e-5001"));
    Testing::expectEqual(text(Math::ln(Decimal(1) + tiny, down)), std::string("9.9999999999999999999e-5001"));
    Testing::expectEqual(text(Math::sqrt(Decimal(1) + tiny, up)), std::string("1.0000000000000000001e0"));
    Testing::expectEqual(text(Math::cbrt(Decimal(1) + tiny, up)), std::string("1.0000000000000000001e0"));
    Testing::expectEqual(text(Math::power(Decimal(1) + tiny, 1'000'000, up)), std::string("1.0000000000000000001e0"));
}

TEST_CASE(mathRoundsTheHyperbolicTangentOfLargeNumbers)
{
    // The distance to 1 is 2 / (e^(2x) + 1): as many nines come first, which every rounding must take into account.
    for (const char* text : {"0.3", "11.5", "1000", "3541.202064", "20000"}) {
        const Decimal x(text);
        const Decimal distance = Math::divide(Decimal(2), Math::exp(x * 2, 60) + 1, Precision::significantDigits(40));
        const std::int64_t nines = -distance.leadingDigitExponent() - 1;
        for (const std::int64_t places : {std::int64_t{1}, std::int64_t{30}, nines - 2, nines - 1, nines, nines + 1, nines + 2, nines + 30}) {
            for (int mode = 0; mode < 7 && places > 0; ++mode) {
                const Precision precision = Precision::decimalPlaces(places, static_cast<RoundingMode>(mode));
                const std::string context = "tanh(" + x.toString() + ") to " + std::to_string(places) + " places, mode " + std::to_string(mode);
                Testing::expectTrue(Math::tanh(x, precision) == (1 - distance).rounded(precision), context);
                Testing::expectTrue(Math::tanh(-x, precision) == (distance - 1).rounded(precision), "-" + context);
            }
        }
    }
    const Precision down = Precision::significantDigits(5, RoundingMode::Floor);
    Testing::expectEqual(Math::tanh(Decimal("123456789.5"), down).toString(), std::string("0.99999"));
    Testing::expectEqual(Math::tanh(Decimal("-123456789.5"), down).toString(), std::string("-1"));
}

// Numbers whose digits could never be written out, near the ends of the range of the exponents.
TEST_CASE(mathReachesTheEndsOfTheRange)
{
    const Decimal tiny("1e-72057594037927000");
    const Decimal huge("1e72057594037927000");
    const auto text = [](const Decimal& value) { return value.toString(true); };
    using Function = Decimal (*)(const Decimal&, const Precision&);
    const Precision precision = Precision::significantDigits(40);
    for (const Function function : {Function(Math::sin), Function(Math::tan), Function(Math::atan), Function(Math::asin), Function(Math::sinh), Function(Math::tanh)}) {
        Testing::expectEqual(text(function(tiny, precision)), text(tiny));
        Testing::expectEqual(text(function(-tiny, precision)), text(-tiny));
    }
    for (const Function function : {Function(Math::cos), Function(Math::cosh), Function(Math::exp)}) {
        Testing::expectEqual(text(function(tiny, precision)), std::string("1e0"));
    }
    Testing::expectEqual(text(Math::ln(Decimal(1) + tiny, precision)), text(tiny));
    Testing::expectEqual(text(Math::atan(huge, precision)), std::string("1.570796326794896619231321691639751442099e0"));
    Testing::expectEqual(text(Math::ln(huge, precision)), std::string("1.659187418687473331384058875948656761213e17"));
    Testing::expectEqual(text(Math::ln(tiny, precision)), std::string("-1.659187418687473331384058875948656761213e17"));
    for (const RoundingMode mode : {RoundingMode::HalfEven, RoundingMode::Floor, RoundingMode::Ceiling}) {
        const Precision directed = precision.with(mode);
        Testing::expectEqual(text(Math::sqrt(huge, directed)), std::string("1e36028797018963500"));
        Testing::expectEqual(text(Math::sqrt(tiny, directed)), std::string("1e-36028797018963500"));
        Testing::expectEqual(text(Math::root(huge, 100, directed)), std::string("1e720575940379270"));
        // 72057594037927000 is one more than a multiple of 3.
        Testing::expectEqual(text(Math::cbrt(huge, directed)), mode == RoundingMode::Ceiling ? std::string("2.15443469003188372175929356651935049526e24019198012642333") : std::string("2.154434690031883721759293566519350495259e24019198012642333"));
    }
    Testing::expectEqual(text(Math::sqrt(Decimal(144), Precision::significantDigits(std::int64_t{1} << 62))), std::string("1.2e1"));
    Testing::expectEqual(text(Math::power(Decimal("6.25"), Decimal("1.5"), Precision::significantDigits(1'000'000'000'000))), std::string("1.5625e1"));
}

TEST_CASE(mathPowersAreOnlyWrittenOutWhenTheyAreShort)
{
    // The exact powers have billions of digits. The values are those of mpmath.
    Testing::expectEqual(Math::power(Decimal("1.0000001"), 1'000'000'000, Precision::decimalPlaces(5)).toString(), std::string("26881037012649238105056003014775037465638377.75157"));
    Testing::expectEqual(Math::power(Decimal("0.999999"), 10'000'000, Precision::decimalPlaces(30)).toString(), std::string("0.000045399702763252204831490437"));
    Testing::expectEqual(Math::power(Decimal(4), Decimal("1000000000000000.5"), 20).toString(true), std::string("4.9142525699441903953e602059991327962"));
    Testing::expectEqual(Math::power(Decimal("0.5"), 1'000'000'000, Precision::decimalPlaces(5)).toString(), std::string("0"));
    Testing::expectEqual(Math::power(Decimal("0.7"), 100'000, Precision::decimalPlaces(3, RoundingMode::Ceiling)).toString(), std::string("0.001"));
    Testing::expectEqual(Math::power(Decimal(4), Decimal("2.5"), 20).toString(), std::string("32"));
}

TEST_CASE(mathPower)
{
    Testing::expectEqual(Math::power(decimal("2"), 100).toString(), std::string("1267650600228229401496703205376"));
    Testing::expectEqual(Math::power(decimal("-2"), 3).toString(), std::string("-8"));
    Testing::expectEqual(Math::power(decimal("2"), -3).toString(), std::string("0.125"));
    Testing::expectEqual(Math::power(decimal("0"), 0).toString(), std::string("1"));
    Testing::expectEqual(Math::power(decimal("1.5"), decimal("2")).toString(), std::string("2.25"));
    Testing::expectEqual(Math::power(decimal("7"), decimal("0")).toString(), std::string("1"));
    Testing::expectThrows<std::domain_error>([&] { (void)(Math::power(decimal("0"), -1)); }, "Math::power(decimal(\"0\"), -1)");
    Testing::expectThrows<std::domain_error>([&] { (void)(Math::power(decimal("-8"), decimal("0.5"))); }, "Math::power(decimal(\"-8\"), decimal(\"0.5\"))");
    Testing::expectTrue(withinOneUlp(Math::power(decimal("2"), decimal("0.5"), 40), Math::sqrt(decimal("2"), 41), 40), "withinOneUlp(Math::power(decimal(\"2\"), decimal(\"0.5\"), 40), Math::sqrt(decimal(\"2\"), 41), 40)");
    // 10^(10^15): one significant digit, instant thanks to the sparse storage.
    const Decimal huge = Math::power(decimal("10"), decimal("1000000000000000"));
    Testing::expectEqual(huge.leadingDigitExponent(), 1000000000000000);
    Testing::expectEqual(huge.significantDigitCount(), 1u);
    // A base close to 1 to an exponent beyond 64 bits, and results that cannot be represented, refused at once.
    Testing::expectEqual(Math::power(decimal("1.000000000000000000000000000001"), decimal("1e30"), 40).toString(), std::string("2.718281828459045235360287471351303356843"));
    Testing::expectEqual(Math::power(decimal("-1.000000000000000000000000000001"), decimal("1e30"), 40).toString(), std::string("2.718281828459045235360287471351303356843"));
    Testing::expectEqual(Math::power(decimal("-1.000000000000000000000000000001"), decimal("1e30") + 1, Precision::significantDigits(10, RoundingMode::Floor)).toString(), std::string("-2.718281829"));
    Testing::expectEqual(Math::power(decimal("-1.000000000000000000000000000001"), decimal("1e30") + 1, Precision::significantDigits(10, RoundingMode::Ceiling)).toString(), std::string("-2.718281828"));
    Testing::expectThrows<std::overflow_error>([&] { (void)(Math::power(decimal("-2"), decimal("1e40"), 50)); }, "(-2)^(10^40) to 50 digits");
    Testing::expectThrows<std::overflow_error>([&] { (void)(Math::power(decimal("10"), Math::power(Decimal(10), 1'000'000'000))); }, "10^(10^(10^9))");
    Testing::expectThrows<std::overflow_error>([&] { (void)(Math::power(decimal("0.5"), decimal("1e40"), 50)); }, "0.5^(10^40) to 50 digits");
    Testing::expectThrows<std::length_error>([&] { (void)(Math::power(decimal("0.5"), decimal("1e40"))); }, "every digit of 0.5^(10^40)");
    Testing::expectEqual(Math::power(decimal("-1"), Math::power(Decimal(10), 1'000'000'000) + 1).toString(), std::string("-1"));
    Testing::expectEqual(Math::power(decimal("-1"), Math::power(Decimal(10), 1'000'000'000) + 1, 50).toString(), std::string("-1"));
}

TEST_CASE(mathExpLnRoundTripsAndDomains)
{
    Testing::expectEqual(Math::exp(decimal("0")).toString(), std::string("1"));
    Testing::expectEqual(Math::ln(decimal("1")).toString(), std::string("0"));
    Testing::expectThrows<std::domain_error>([&] { (void)(Math::ln(decimal("0"))); }, "Math::ln(decimal(\"0\"))");
    Testing::expectThrows<std::domain_error>([&] { (void)(Math::ln(decimal("-1"))); }, "Math::ln(decimal(\"-1\"))");
    Testing::expectThrows<std::overflow_error>([&] { (void)(Math::exp(decimal("1e18"))); }, "Math::exp(decimal(\"1e18\"))");
    Testing::expectThrows<std::domain_error>([&] { (void)(Math::log(decimal("8"), decimal("1"))); }, "Math::log(decimal(\"8\"), decimal(\"1\"))");
    Testing::expectThrows<std::domain_error>([&] { (void)(Math::log(decimal("8"), decimal("-2"))); }, "Math::log(decimal(\"8\"), decimal(\"-2\"))");
    Testing::expectEqual(Math::log(decimal("8"), decimal("2")).toString(), std::string("3"));
    Testing::expectEqual(Math::log10(decimal("1000")).toString(), std::string("3"));
    Testing::expectEqual(Math::log2(decimal("1024")).toString(), std::string("10"));
    for (const char* x : {"0.001", "0.5", "3", "42.42", "1e20", "123456.789"}) {
        const Decimal v = decimal(x);
        Testing::expectTrue(withinOneUlp(Math::exp(Math::ln(v, 70), 60), v, 58), "withinOneUlp(Math::exp(Math::ln(v, 70), 60), v, 58)");
    }
}

TEST_CASE(mathTrigonometricIdentities)
{
    for (const char* x : {"0.1", "1", "2.5", "-4", "100", "12345.6789", "1e10"}) {
        const Decimal v = decimal(x);
        const Decimal s = Math::sin(v, 60), c = Math::cos(v, 60);
        const Decimal unit = s * s + c * c;
        Testing::expectTrue(Math::abs(unit - Decimal(1)) < decimal("1e-57"), "Math::abs(unit - Decimal(1)) < decimal(\"1e-57\")");
        const Decimal reference = Math::divide(Math::sin(v, 80), Math::cos(v, 80), 70);
        Testing::expectTrue(withinOneUlp(Math::tan(v, 50), reference, 50), "withinOneUlp(Math::tan(v, 50), reference, 50)");
    }
    Testing::expectEqual(Math::sin(decimal("0")).toString(), std::string("0"));
    Testing::expectEqual(Math::cos(decimal("0")).toString(), std::string("1"));
    Testing::expectEqual(Math::atan(decimal("0")).toString(), std::string("0"));
    // atan(1) = pi/4
    Testing::expectTrue(withinOneUlp(Math::atan(decimal("1"), 50), Math::pi(60) / decimal("4"), 50), "withinOneUlp(Math::atan(decimal(\"1\"), 50), Math::pi(60) / decimal(\"4\"), 50)");
    Testing::expectTrue(Math::atan(decimal("-1"), 40) == -Math::atan(decimal("1"), 40), "Math::atan(decimal(\"-1\"), 40) == -Math::atan(decimal(\"1\"), 40)");
    Testing::expectTrue(Math::sin(decimal("-0.7"), 40) == -Math::sin(decimal("0.7"), 40), "Math::sin(decimal(\"-0.7\"), 40) == -Math::sin(decimal(\"0.7\"), 40)");
}

TEST_CASE(mathFloorCeilTruncRound)
{
    struct Case {
        const char* in;
        const char* floor;
        const char* ceil;
        const char* trunc;
        const char* round;
    };
    const Case cases[] = {
        {"2.5", "2", "3", "2", "3"},
        {"-2.5", "-3", "-2", "-2", "-3"},
        {"2", "2", "2", "2", "2"},
        {"-2", "-2", "-2", "-2", "-2"},
        {"0", "0", "0", "0", "0"},
        {"0.2", "0", "1", "0", "0"},
        {"-0.2", "-1", "0", "0", "0"},
        {"1e30", "1000000000000000000000000000000", "1000000000000000000000000000000",
            "1000000000000000000000000000000", "1000000000000000000000000000000"},
    };
    for (const auto& c : cases) {
        Testing::expectEqual(Math::floor(decimal(c.in)).toString(), std::string(c.floor));
        Testing::expectEqual(Math::ceil(decimal(c.in)).toString(), std::string(c.ceil));
        Testing::expectEqual(Math::trunc(decimal(c.in)).toString(), std::string(c.trunc));
        Testing::expectEqual(Math::round(decimal(c.in)).toString(), std::string(c.round));
    }
}

TEST_CASE(mathRejectsInvalidPrecision)
{
    Testing::expectThrows<std::invalid_argument>([&] { (void)(Math::sqrt(decimal("2"), 0)); }, "Math::sqrt(decimal(\"2\"), 0)");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(Math::exp(decimal("1"), -5)); }, "Math::exp(decimal(\"1\"), -5)");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(Math::sin(decimal("1"), 0)); }, "Math::sin(decimal(\"1\"), 0)");
}
