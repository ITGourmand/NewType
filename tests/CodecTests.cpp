#include "NewType/Codec.hpp"
#include "NewType/Magnitude.hpp"

#include "tools/Testing.hpp"

#include <cmath>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <utility>

using namespace NewType::Internal;

namespace {

std::string roundTrip(const std::string& text, bool scientific = false)
{
    const auto parsed = parseDecimal(text);
    return formatDecimalString(parsed.magnitude, parsed.negative, scientific);
}

// Naive oracle on strings: the canonical standard text of a number given by its parts.
std::string canonical(bool negative, std::string intPart, std::string fracPart, long long exponent)
{
    std::string all = intPart + fracPart;
    long long point = static_cast<long long>(intPart.size()) + exponent;
    if (point <= 0) {
        all = std::string(static_cast<std::size_t>(-point), '0') + all;
        point = 0;
    } else if (point > static_cast<long long>(all.size())) {
        all += std::string(static_cast<std::size_t>(point) - all.size(), '0');
    }
    std::string left = all.substr(0, static_cast<std::size_t>(point));
    std::string right = all.substr(static_cast<std::size_t>(point));
    const auto firstNonZero = left.find_first_not_of('0');
    left = firstNonZero == std::string::npos ? "0" : left.substr(firstNonZero);
    const auto lastNonZero = right.find_last_not_of('0');
    right = lastNonZero == std::string::npos ? "" : right.substr(0, lastNonZero + 1);
    const bool isZero = left == "0" && right.empty();
    std::string out = (negative && !isZero) ? "-" : "";
    out += left;
    if (!right.empty()) {
        out += "." + right;
    }
    return out;
}

}

TEST_CASE(codecParseFormatKnownValues)
{
    struct Case {
        const char* in;
        const char* out;
    };
    const Case cases[] = {
        {"0", "0"},
        {"-0", "0"},
        {"+0", "0"},
        {"000.000", "0"},
        {"0.0e55", "0"},
        {"123", "123"},
        {"+5", "5"},
        {"-7", "-7"},
        {"123.456", "123.456"},
        {"-123.456", "-123.456"},
        {".5", "0.5"},
        {"5.", "5"},
        {"-.5", "-0.5"},
        {"0.0001", "0.0001"},
        {"1e3", "1000"},
        {"1E3", "1000"},
        {"1.5e3", "1500"},
        {"1e-3", "0.001"},
        {"1e+2", "100"},
        {"00012.3400", "12.34"},
        {"100", "100"},
        {"1000000000", "1000000000"},
        {"999999999.999999999", "999999999.999999999"},
        {"1000000000.000000001", "1000000000.000000001"},
        {"0.000000000123456789000", "0.000000000123456789"},
        {"12345678901234567890", "12345678901234567890"},
        {"-1.5e-10", "-0.00000000015"},
        {"  42  ", "42"},
        {"\t-3.5\n", "-3.5"},
        {"1e30", "1000000000000000000000000000000"},
        {"123456789e-9", "0.123456789"},
        {"0.1", "0.1"},
        {"0.123456789123456789", "0.123456789123456789"},
    };
    for (const auto& c : cases) {
        Testing::expectEqual(roundTrip(c.in), std::string(c.out));
    }
}

TEST_CASE(codecScientificNotation)
{
    Testing::expectEqual(roundTrip("123.456", true), std::string("1.23456e2"));
    Testing::expectEqual(roundTrip("0.00042", true), std::string("4.2e-4"));
    Testing::expectEqual(roundTrip("100", true), std::string("1e2"));
    Testing::expectEqual(roundTrip("1", true), std::string("1e0"));
    Testing::expectEqual(roundTrip("-5", true), std::string("-5e0"));
    Testing::expectEqual(roundTrip("0", true), std::string("0e0"));
    Testing::expectEqual(roundTrip("1.2345e10", true), std::string("1.2345e10"));
    Testing::expectEqual(roundTrip("6.789e-5", true), std::string("6.789e-5"));
    Testing::expectEqual(roundTrip("123456789123456789", true), std::string("1.23456789123456789e17"));
}

TEST_CASE(codecRejectsMalformedInput)
{
    for (const char* bad : {"", " ", "abc", "1.2.3", "1e", "--1", ".", "e5", "1 2", "1,5", "0x10",
             "inf", "nan", "1e+", "+-1", "1e5.5", "- 1", "1_000", "٣"}) {
        bool threw = false;
        try {
            (void)parseDecimal(bad);
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        if (!threw) {
            Testing::expectEqual(std::string("accepted: ") + bad, std::string("rejected"));
        }
    }
}

TEST_CASE(codecExponentLimits)
{
    Testing::expectThrows<std::out_of_range>([&] { (void)(parseDecimal("1e99999999999999999999")); }, "parseDecimal(\"1e99999999999999999999\")");
    Testing::expectThrows<std::out_of_range>([&] { (void)(parseDecimal("1e-99999999999999999999")); }, "parseDecimal(\"1e-99999999999999999999\")");
    Testing::expectThrows<std::out_of_range>([&] { (void)(parseDecimal("1e80000000000000000")); }, "parseDecimal(\"1e80000000000000000\")"); // > 2^56
    (void)(parseDecimal("1e70000000000000000")); // < 2^56
    // For zero the exponent does not matter.
    const auto zero = parseDecimal("0e99999999999999999999");
    Testing::expectTrue(zero.magnitude.isZero(), "zero.magnitude.isZero()");
    Testing::expectTrue(!zero.negative, "!zero.negative");
}

TEST_CASE(codecAstronomicalExponentsAreInstant)
{
    const auto big = parseDecimal("1e1000000000"); // a 1 followed by a billion zeros
    Testing::expectTrue(big.magnitude.isInline(), "one limb");
    Testing::expectEqual(highestDigitPower(big.magnitude), 1000000000);
    Testing::expectEqual(formatDecimalString(big.magnitude, false, true), std::string("1e1000000000"));

    const auto tiny = parseDecimal("-2.5e-1000000000");
    Testing::expectTrue(tiny.negative, "tiny.negative");
    Testing::expectEqual(formatDecimalString(tiny.magnitude, true, true), std::string("-2.5e-1000000000"));

    // A large output is never built in one piece.
    std::uint64_t length = 0;
    std::size_t maxPiece = 0;
    formatDecimal(parseDecimal("1e5000000").magnitude, false, false, [&](std::string_view piece) {
        length += piece.size();
        maxPiece = std::max(maxPiece, piece.size());
    });
    Testing::expectEqual(length, 5000001u);
    Testing::expectTrue(maxPiece <= (1u << 17), "maxPiece <= (1u << 17)");
}

TEST_CASE(codecLongRunsOfNinesCollapseToSpans)
{
    const std::string nines(900000, '9'); // 50,000 equal limbs
    const auto parsed = parseDecimal(nines);
    Testing::expectTrue(parsed.magnitude.segments().size() <= 3, "a run of nines takes a few segments");
    Testing::expectEqual(formatDecimalString(parsed.magnitude, false, false), nines);
}

TEST_CASE(codecRandomRoundTripAgainstStringOracle)
{
    std::mt19937_64 rng(0xC0DEC);
    for (int round = 0; round < 3000; ++round) {
        auto digits = [&](std::size_t maxLen) {
            std::string s(rng() % (maxLen + 1), '0');
            for (auto& c : s) {
                const auto k = rng() % 8;
                c = static_cast<char>(k == 0 ? '0' : (k == 1 ? '9' : '0' + rng() % 10));
            }
            return s;
        };
        std::string intPart = digits(30);
        std::string fracPart = digits(30);
        if (intPart.empty() && fracPart.empty()) {
            intPart = "7";
        }
        const bool negative = rng() % 2;
        const bool hasExponent = rng() % 2;
        const long long exponent = hasExponent ? static_cast<long long>(rng() % 121) - 60 : 0;

        std::string text = negative ? "-" : "";
        text += intPart;
        if (!fracPart.empty() || rng() % 2) {
            text += "." + fracPart;
        }
        if (hasExponent) {
            text += (rng() % 2 ? "e" : "E") + std::string(exponent < 0 ? "-" : (rng() % 2 ? "+" : "")) + std::to_string(std::llabs(exponent));
        }
        if (intPart.empty() && fracPart.empty()) {
            continue;
        }

        const std::string expected = canonical(negative, intPart, fracPart, exponent);
        const std::string actual = roundTrip(text);
        if (actual != expected) {
            Testing::expectEqual(actual, expected);
            Testing::expectEqual(text, std::string("(input)"));
            return;
        }
        // Scientific notation parses back to the same value.
        const auto parsed = parseDecimal(text);
        const auto reparsed = parseDecimal(formatDecimalString(parsed.magnitude, parsed.negative, true));
        Testing::expectTrue(reparsed.magnitude == parsed.magnitude, "reparsed.magnitude == parsed.magnitude");
        Testing::expectEqual(reparsed.negative, parsed.negative);
        const Magnitude& magnitude = parsed.magnitude;
        Testing::expectTrue(magnitude.isZero() || (magnitude.limbAt(magnitude.lowestPosition()) != 0 && magnitude.limbAt(magnitude.highestPosition()) != 0), "no zero limb at the ends");
    }
}

TEST_CASE(doublesAreReadToTheNearestOne)
{
    const std::pair<const char*, double> numbers[] = {
        {"0", 0.0},
        {"0e5", 0.0},
        {"1", 1.0},
        {"1.", 1.0},
        {".5", 0.5},
        {"-1.25e-3", -1.25e-3},
        {"1e+5", 1e5},
        {"1E5", 1e5},
        {"0.1", 0.1},
        {"123456789012345678901234567890", 123456789012345678901234567890.0},
        {"5e-324", std::numeric_limits<double>::denorm_min()},
        {"2.2250738585072011e-308", 2.2250738585072011e-308},
        {"-4.9406564584124654e-324", -std::numeric_limits<double>::denorm_min()},
        {"1.7976931348623157e308", std::numeric_limits<double>::max()},
        {"9007199254740993", 9007199254740992.0},
        {"9007199254740993.00000000000000000000000000000001", 9007199254740994.0},
    };
    for (const auto& [text, expected] : numbers) {
        const std::optional<double> value = parseDouble(text);
        Testing::expectTrue(value.has_value() && *value == expected && std::signbit(*value) == (text[0] == '-'), std::string("the double nearest to ") + text);
    }
    for (const char* text : {"", "-", ".", "e5", "1e", "1e+", "1e5.5", "1.2.3", "--1", "+1", "1-", " 1", "1 ", "1,5", "0x10", "inf", "nan", "1e309", "-1e400", "1e-400", "1e99999999999999999999"}) {
        Testing::expectTrue(!parseDouble(text).has_value(), std::string("no double for \"") + text + "\"");
    }
}
