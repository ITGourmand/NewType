#include "NewType/NewMath.hpp"
#include "NewType/Number.hpp"

#include "tools/Testing.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>

using namespace NewType;

namespace {

template <class NumberType>
std::int64_t hashOf(const NumberType& number)
{
    return static_cast<std::int64_t>(std::hash<NumberType>()(number));
}

}

TEST_CASE(hashesAreThoseOfPython)
{
    // hash(fractions.Fraction(text)) of CPython on 64 bits, which counts modulo 2^61 - 1.
    struct Case {
        const char* text;
        std::int64_t hash;
    };
    static constexpr Case cases[] = {
        {"0", 0},
        {"1", 1},
        {"-7", -7},
        {"2305843009213693951", 0},
        {"2305843009213693952", 1},
        {"-2305843009213693953", -2},
        {"1/10", 2075258708292324556},
        {"-1/3", -1537228672809129301},
        {"22/7", 1976436865040309104},
        {"1/2305843009213693951", 314159},
        {"-5/4611686018427387902", -314159},
        {"999999999999999999", 999999999999999999},
        {"1000000000000000000", 1000000000000000000},
        {"1000000000000000000000000000000000007", 1824060670036424884},
        {"-10000000000000000000000000000000000000003", -1388497483929617593},
        {"7^200", 790471870335901833},
        {"7^50/3^60", 1259117855647653429},
        {"-1e-30", -1318993825257351686},
        {"123456789012345678901234567890e-25", 1642272873983605406},
    };
    for (const Case& expected : cases) {
        const Rational value(expected.text);
        Testing::expectEqual(hashOf(value), expected.hash);
        Testing::expectEqual(hashOf(Number(value)), expected.hash);
        Testing::expectEqual(hashOf(Real(value)), expected.hash);
        if (const std::optional<Decimal> decimal = value.toExactDecimal()) {
            Testing::expectEqual(hashOf(*decimal), expected.hash);
        }
        if (value.isInteger()) {
            Testing::expectEqual(hashOf(value.numerator()), expected.hash);
        }
    }
    Testing::expectEqual(hashOf(Integer("7^200") + 10), std::int64_t{790471870335901843});
}

TEST_CASE(equalNumbersHaveEqualHashes)
{
    Testing::expectEqual(hashOf(Number("sqrt(8)")), hashOf(Number("2 sqrt(2)")));
    Testing::expectEqual(hashOf(Number("sqrt(3 + 2 sqrt(2))")), hashOf(Number("1 + sqrt(2)")));
    Testing::expectEqual(hashOf(Number("sin(pi / 5)^2")), hashOf(Number("(5 - sqrt(5)) / 8")));
    Testing::expectEqual(hashOf(Number("cbrt(2 + sqrt(5)) + cbrt(2 - sqrt(5))")), std::int64_t{1});
    Testing::expectTrue(hashOf(Number("sqrt(2)")) != hashOf(Number("sqrt(3)")), "different numbers, different hashes");

    // A giant has the hash of its value, as if its digits were stored: 10^(2^61 - 2) is 1 modulo 2^61 - 1.
    Testing::expectEqual(hashOf(Number("10^2305843009213693950")), std::int64_t{1});
    Testing::expectEqual(hashOf(Number("10^2305843009213693950 + 41")), std::int64_t{42});
    Testing::expectEqual(hashOf(Number("2 - 5 * 10^2305843009213693950")), std::int64_t{-3});
    const Integer stored = Math::power(Integer(10), 1'000'001);
    const Number giant("10^10^20 / 10^(10^20 - 1000001)");
    Testing::expectTrue(giant.isGiant() && giant == Number(stored), "10^1000001 as a giant");
    Testing::expectEqual(hashOf(giant), hashOf(stored));
    Testing::expectEqual(hashOf(giant + 3), hashOf(stored + 3));
    Testing::expectEqual(hashOf(-(giant / 7 + Number("1/3"))), hashOf(-(Rational(stored) / 7 + Rational("1/3"))));
    Testing::expectEqual(hashOf(1 - Number(1) / giant), hashOf(Rational(1) - Rational(Integer(1), stored)));
}

TEST_CASE(numbersAreKeysOfHashedContainers)
{
    std::unordered_map<Integer, int> counts;
    for (int value = 0; value < 5000; ++value) {
        ++counts[Integer(value) % 7];
        ++counts[Math::power(Integer(10), value % 40)];
    }
    // 0 to 6, then 10^0 to 10^39 of which 10^0 is there already.
    Testing::expectEqual(counts.size(), std::size_t{46});
    Testing::expectEqual(counts.at(Integer(0)), 715);
    Testing::expectEqual(counts.at(Integer(1)), 715 + 125);
    Testing::expectEqual(counts.at(Integer("10^39")), 125);

    std::unordered_set<Decimal> decimals{Decimal("1.50"), Decimal("1.5"), Decimal("15e-1"), Decimal("0"), Decimal("-0.0")};
    Testing::expectEqual(decimals.size(), std::size_t{2});
    std::unordered_set<Rational> fractions{Rational("1/2"), Rational("0.5"), Rational("2/4"), Rational("-1/2")};
    Testing::expectEqual(fractions.size(), std::size_t{2});
    std::unordered_set<Number> numbers{Number("sqrt(2)^2"), Number(2), Number("10^10^20"), Number("10^10^20 + 1 - 1"), Number("pi"), Number("4 atan(1)")};
    Testing::expectEqual(numbers.size(), std::size_t{3});
}
