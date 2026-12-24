// The paths taken by counting loops: small integers combined in place, builtin operands, ++ and --, ranges, and the
// power notation of number texts. The oracle is the 128-bit arithmetic of the compiler.

#include "NewType/DecimalNumber.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/Number.hpp"
#include "NewType/Range.hpp"
#include "NewType/Rational.hpp"

#include "tools/Testing.hpp"

#include <cstdint>
#include <limits>
#include <random>
#include <ranges>
#include <string>
#include <type_traits>
#include <vector>

using namespace NewType;

namespace {

__extension__ typedef __int128 Wide;

std::string textOf(Wide value)
{
    if (value == 0) {
        return "0";
    }
    const bool negative = value < 0;
    __extension__ unsigned __int128 magnitude = negative ? -static_cast<unsigned __int128>(value) : static_cast<unsigned __int128>(value);
    std::string digits;
    while (magnitude != 0) {
        digits.insert(digits.begin(), static_cast<char>('0' + static_cast<int>(magnitude % 10)));
        magnitude /= 10;
    }
    return negative ? "-" + digits : digits;
}

Integer integerOf(Wide value) { return Integer(textOf(value)); }

// Values around the places where the storage changes: zero, one limb (10^18), 64 bits, two limbs (10^36).
std::vector<Wide> interestingValues()
{
    const Wide limb = 1'000'000'000'000'000'000;
    const Wide twoLimbs = limb * limb;
    const Wide word = static_cast<Wide>(std::numeric_limits<std::uint64_t>::max());
    std::vector<Wide> values;
    for (const Wide center : {Wide{0}, Wide{1} << 31, Wide{1} << 32, Wide{1} << 63, word, limb, 2 * limb, limb * 1000, twoLimbs / 2, twoLimbs - 1}) {
        for (int offset = -3; offset <= 3; ++offset) {
            values.push_back(center + offset);
            values.push_back(-(center + offset));
        }
    }
    return values;
}

Wide randomWide(std::mt19937_64& random)
{
    const int digits = static_cast<int>(random() % 37);
    Wide value = 0;
    for (int index = 0; index < digits; ++index) {
        value = value * 10 + static_cast<int>(random() % 10);
    }
    return (random() & 1) != 0 ? -value : value;
}

}

TEST_CASE(storedNumbersShowTheirEnds)
{
    Testing::expectEqual(Math::power(Integer(2), 1000).preview(), std::string("10715086071862673209...24386837205668069376 (302 digits)"));
    Testing::expectEqual(Integer("-12345678901234567890").preview(3), std::string("-123...890 (20 digits)"));
    Testing::expectEqual(Integer("123456789").preview(3), std::string("123456789"));
    Testing::expectEqual(Integer("1234567890").preview(3), std::string("123...890 (10 digits)"));
    Testing::expectEqual(Integer("1000000000000000000000").preview(4), std::string("1000...0000 (22 digits)"));
    Testing::expectEqual(Integer(0).preview(), std::string("0"));
    Testing::expectEqual(Decimal("12345678901234567890.0123456789").preview(4), std::string("1234...7890.0123... (20 digits before the point)"));
    Testing::expectEqual(Decimal("12.0625").preview(4), std::string("12.0625"));
    Testing::expectEqual(Decimal("-0.00012345").preview(4), std::string("-0.0001..."));
    Testing::expectEqual(Decimal("-0.000012345").preview(4), std::string("-1.234...e-5"));
    Testing::expectEqual(Decimal("5e-1000").preview(4), std::string("5e-1000"));
    Testing::expectEqual((Math::power(Integer(10), 1'000'000'000) - 1).preview(5), std::string("99999...99999 (1000000000 digits)"));
    Testing::expectEqual(Rational("-12345678901234567890/7").preview(4), std::string("-1763...1127.1428... (19 digits before the point)"));
    Testing::expectEqual(Rational("1/7").preview(4), std::string("0.1428..."));
    Testing::expectEqual(Rational("1/8").preview(4), std::string("0.125"));
    Testing::expectEqual((Rational("1/7") / Rational(1'000'000)).preview(4), std::string("1.428...e-7"));
    Testing::expectEqual(Rational("2/3").preview(1), std::string("0.6..."));
}

TEST_CASE(smallIntegersMatchWideArithmeticAtEveryBoundary)
{
    const std::vector<Wide> values = interestingValues();
    for (const Wide left : values) {
        for (const Wide right : values) {
            const Integer leftInteger = integerOf(left);
            const Integer rightInteger = integerOf(right);
            Testing::expectEqual((leftInteger + rightInteger).toString(), textOf(left + right));
            Testing::expectEqual((leftInteger - rightInteger).toString(), textOf(left - right));
            Testing::expectEqual(leftInteger.compare(rightInteger), (left > right) - (left < right));
            Testing::expectEqual(leftInteger == rightInteger, left == right);
            Testing::expectEqual(leftInteger < rightInteger, left < right);

            Integer accumulator = leftInteger;
            accumulator += rightInteger;
            Testing::expectEqual(accumulator.toString(), textOf(left + right));
            accumulator -= rightInteger;
            Testing::expectEqual(accumulator.toString(), textOf(left));
            accumulator -= rightInteger;
            Testing::expectEqual(accumulator.toString(), textOf(left - right));
        }
    }
}

TEST_CASE(smallIntegerProductsMatchWideArithmetic)
{
    std::mt19937_64 random(20261211);
    std::vector<Wide> values = {0, 1, -1, 999'999'999, 1'000'000'000, 1'000'000'001, 999'999'999'999'999'999, 1'000'000'000'000'000'000, -1'000'000'000'000'000'000};
    for (int index = 0; index < 60; ++index) {
        Wide value = 0;
        const int digits = static_cast<int>(random() % 19);
        for (int digit = 0; digit < digits; ++digit) {
            value = value * 10 + static_cast<int>(random() % 10);
        }
        values.push_back((random() & 1) != 0 ? -value : value);
    }
    for (const Wide left : values) {
        for (const Wide right : values) {
            Integer product = integerOf(left);
            product *= integerOf(right);
            Testing::expectEqual(product.toString(), textOf(left * right));
            Testing::expectEqual((integerOf(left) * integerOf(right)).toString(), textOf(left * right));
        }
    }
}

TEST_CASE(randomIntegerLoopsMatchWideArithmetic)
{
    std::mt19937_64 random(4242);
    for (int round = 0; round < 20000; ++round) {
        const Wide left = randomWide(random);
        const Wide right = randomWide(random);
        const Integer leftInteger = integerOf(left);
        const Integer rightInteger = integerOf(right);
        Testing::expectEqual((leftInteger + rightInteger).toString(), textOf(left + right));
        Testing::expectEqual((leftInteger - rightInteger).toString(), textOf(left - right));
        Testing::expectEqual(leftInteger.compare(rightInteger), (left > right) - (left < right));
        if (right != 0) {
            Testing::expectEqual((leftInteger / rightInteger).toString(), textOf(left / right));
            Testing::expectEqual((leftInteger % rightInteger).toString(), textOf(left % right));
        }
    }
}

TEST_CASE(builtinOperandsBehaveLikeNumbers)
{
    const std::int64_t lowest = std::numeric_limits<std::int64_t>::min();
    const std::int64_t highest = std::numeric_limits<std::int64_t>::max();
    const std::uint64_t highestUnsigned = std::numeric_limits<std::uint64_t>::max();

    Integer accumulator;
    accumulator += 2;
    accumulator += -5;
    Testing::expectEqual(accumulator.toString(), std::string("-3"));
    accumulator -= -3;
    Testing::expectTrue(accumulator.isZero() && !accumulator.isNegative(), "-3 - -3 is a zero without a sign");
    accumulator += lowest;
    Testing::expectEqual(accumulator.toString(), std::string("-9223372036854775808"));
    accumulator -= lowest;
    Testing::expectEqual(accumulator.toString(), std::string("0"));
    accumulator += highestUnsigned;
    accumulator += highestUnsigned;
    Testing::expectEqual(accumulator.toString(), std::string("36893488147419103230"));
    accumulator -= highestUnsigned;
    Testing::expectTrue(accumulator == highestUnsigned, "the largest 64-bit value compares equal");
    Testing::expectTrue(accumulator > highest, "2^64 - 1 > 2^63 - 1");
    Testing::expectTrue(Integer(lowest) == lowest && Integer(lowest) < 0 && Integer(lowest) < lowest + 1, "the lowest 64-bit value");

    accumulator = Integer(7);
    accumulator *= -3;
    Testing::expectEqual(accumulator.toString(), std::string("-21"));
    accumulator *= lowest;
    Testing::expectEqual(accumulator.toString(), std::string("193690812773950291968"));
    accumulator *= 0;
    Testing::expectTrue(accumulator.isZero() && !accumulator.isNegative(), "a product by zero has no sign");

    Testing::expectEqual((Integer(10) + 5).toString(), std::string("15"));
    Testing::expectEqual((5 + Integer(10)).toString(), std::string("15"));
    Testing::expectEqual((Integer(10) - 15).toString(), std::string("-5"));
    Testing::expectEqual((15 - Integer(10)).toString(), std::string("5"));
    Testing::expectEqual((3 * Integer(-4)).toString(), std::string("-12"));
    Testing::expectEqual((Integer(-4) * 3u).toString(), std::string("-12"));
    Testing::expectEqual((Decimal("2.5") + 1).toString(), std::string("3.5"));
    Testing::expectEqual((1 - Decimal("2.5")).toString(), std::string("-1.5"));
    Testing::expectEqual((Decimal("2.5") * 4).toString(), std::string("10"));

    Testing::expectTrue(Integer(5) == 5 && 5 == Integer(5) && Integer(5) != 6, "equality with builtin integers");
    Testing::expectTrue(Integer(5) < 6 && 4 < Integer(5) && Integer(5) >= 5 && Integer(-5) < 0u, "ordering with builtin integers");
    Testing::expectTrue(Decimal("2.5") > 2 && Decimal("2.5") < 3 && Decimal("-0.5") < 0 && Decimal("-0.5") > -1, "decimals against builtin integers");
    Testing::expectTrue(Integer("1e30") > highestUnsigned && Integer("-1e30") < lowest, "large numbers against builtin integers");
    Testing::expectTrue(Decimal("1e-30") > 0 && Decimal("-1e-30") < 0 && !(Decimal("1e-30") == 0), "tiny numbers against zero");
}

TEST_CASE(operationsOnTheSameNumber)
{
    for (const char* text : {"0", "7", "-7", "999999999999999999", "1000000000000000000", "123456789012345678901234567890", "-0.125", "1e40", "1e-40"}) {
        Decimal value(text);
        const Decimal original = value;
        value += value;
        Testing::expectEqual(value, original * Decimal(2));
        value -= value;
        Testing::expectTrue(value.isZero() && !value.isNegative(), "x - x is a zero without a sign");
        value = original;
        value *= value;
        Testing::expectEqual(value, original * original);
        Testing::expectTrue(!value.isNegative(), "a square is not negative");
        value = original;
        value = value + value - value;
        Testing::expectEqual(value, original);
        Testing::expectEqual(-(-original), original);
        Testing::expectEqual(Math::abs(original), original.isNegative() ? -original : original);
    }
}

TEST_CASE(incrementsAndDecrementsCrossEveryBoundary)
{
    Integer counter("999999999999999998");
    Testing::expectEqual((++counter).toString(), std::string("999999999999999999"));
    Testing::expectEqual((counter++).toString(), std::string("999999999999999999"));
    Testing::expectEqual(counter.toString(), std::string("1000000000000000000"));
    Testing::expectEqual((++counter).toString(), std::string("1000000000000000001"));
    Testing::expectEqual((--counter).toString(), std::string("1000000000000000000"));
    Testing::expectEqual((counter--).toString(), std::string("1000000000000000000"));
    Testing::expectEqual(counter.toString(), std::string("999999999999999999"));

    Integer aroundZero(1);
    --aroundZero;
    Testing::expectTrue(aroundZero.isZero() && !aroundZero.isNegative(), "1 - 1");
    --aroundZero;
    Testing::expectEqual(aroundZero.toString(), std::string("-1"));
    ++aroundZero;
    Testing::expectTrue(aroundZero.isZero() && !aroundZero.isNegative(), "-1 + 1");

    Integer large("999999999999999999999999999999999999");
    ++large;
    Testing::expectEqual(large.toString(), std::string("1000000000000000000000000000000000000"));
    --large;
    Testing::expectEqual(large.toString(), std::string("999999999999999999999999999999999999"));

    Decimal decimal("-0.5");
    ++decimal;
    Testing::expectEqual(decimal.toString(), std::string("0.5"));
    --decimal;
    --decimal;
    Testing::expectEqual(decimal.toString(), std::string("-1.5"));

    Fractional fraction("0.75");
    ++fraction;
    Testing::expectEqual(fraction.toString(), std::string("0.75"));
    fraction += Fractional("0.5");
    Testing::expectEqual(fraction.toString(), std::string("0.25"));
    fraction -= Fractional("0.5");
    Testing::expectEqual(fraction.toString(), std::string("-0.25"));
    fraction *= Fractional("0.5");
    Testing::expectEqual(fraction.toString(), std::string("-0.125"));
}

TEST_CASE(countingLoopsReachTheirLimit)
{
    std::uint64_t iterations = 0;
    Integer sum;
    for (Integer index = 0; index < Integer("10^6"); index++) {
        sum += index;
        ++iterations;
    }
    Testing::expectEqual(iterations, std::uint64_t{1'000'000});
    Testing::expectEqual(sum.toString(), std::string("499999500000"));

    // The loop of the documentation, started near its end: it crosses the limit of one limb and of 64 bits.
    iterations = 0;
    const Integer limit("10^19");
    for (Integer index = limit - 1000; index < limit; index++) {
        ++iterations;
    }
    Testing::expectEqual(iterations, std::uint64_t{1000});

    iterations = 0;
    Integer accumulator("999999999999999000");
    for (Integer index = 0; index < 2000; ++index) {
        accumulator += 2;
        ++iterations;
    }
    Testing::expectEqual(accumulator.toString(), std::string("1000000000000003000"));

    Integer countdown(1000);
    while (countdown > -1000) {
        countdown -= 3;
    }
    Testing::expectEqual(countdown.toString(), std::string("-1001"));
}

namespace {

template <class NumberType>
void checkCountingWith()
{
    NumberType sum = 0;
    int steps = 0;
    for (NumberType index = 0; index < 1000; index++) {
        sum += index;
        ++steps;
    }
    Testing::expectEqual(steps, 1000);
    Testing::expectTrue(sum == 499500, "the sum of the first integers");

    NumberType value = 5;
    Testing::expectTrue(value++ == 5 && value == 6 && value-- == 6 && value == 5 && ++value == 6 && --value == 5, "++ and --");
    value += 2;
    value -= 10;
    value *= -3;
    Testing::expectTrue(value == 9 && value != -9 && value > 8 && value <= 9 && 9 >= value && 10 > value, "builtin operands");
    value -= -1;
    Testing::expectTrue(value == 10u && value > -1 && value < 11ull, "builtin operands of any sign");

    // The limits of the machine integers, and the first number that takes two limbs.
    constexpr std::int64_t lowest = std::numeric_limits<std::int64_t>::min();
    constexpr std::uint64_t highest = std::numeric_limits<std::uint64_t>::max();
    NumberType limit = lowest;
    Testing::expectTrue(limit == lowest && limit < 0 && limit < highest, "the lowest integer");
    --limit;
    Testing::expectTrue(limit == NumberType("-9223372036854775809") && limit < lowest, "below the lowest integer");
    limit += highest;
    Testing::expectTrue(limit == 9223372036854775806, "back between the limits");
    limit = highest;
    Testing::expectTrue(limit == highest && ++limit > highest && limit == NumberType("18446744073709551616"), "above the highest integer");
    limit *= lowest;
    Testing::expectTrue(limit == NumberType("-170141183460469231731687303715884105728"), "a product of extremes");
    NumberType twoLimbs = 999'999'999'999'999'999;
    Testing::expectTrue(++twoLimbs == NumberType("10^18") && twoLimbs > 999'999'999'999'999'999 && --twoLimbs == 999'999'999'999'999'999, "around 10^18");

    if constexpr (!std::is_same_v<NumberType, Integer>) {
        NumberType half = NumberType(9) / 2;
        Testing::expectTrue(half != 4 && half > 4 && half < 5 && half++ > 4 && half == NumberType("5.5"), "a fraction and builtin integers");
        half += 2;
        half -= 10;
        half *= -4;
        Testing::expectTrue(half == 10 && half == NumberType("10.0"), "a fraction that becomes an integer");
        half = NumberType("-0.5");
        Testing::expectTrue(half < 0 && half > -1 && ++half == NumberType("0.5") && half > 0 && half < 1 && --half == NumberType("-0.5"), "through zero");
    }
}

}

TEST_CASE(everyTypeCountsAndMeetsBuiltinIntegers)
{
    checkCountingWith<Integer>();
    checkCountingWith<Decimal>();
    checkCountingWith<Rational>();
    checkCountingWith<Number>();
    checkCountingWith<Real>();

    // Above what is stored: the same operators on a sum of powers of ten and on an irrational number.
    Number giant("10^10^20");
    giant += 2;
    Testing::expectTrue(giant > 7 && giant != 2 && giant == Number("10^10^20 + 2") && --giant == Number("10^10^20 + 1"), "a giant and builtin integers");
    giant *= 3;
    giant -= 3;
    Testing::expectTrue(giant == Number("3 * 10^10^20") && giant++ != giant, "a giant that counts");
    Number root("sqrt(2)");
    root += 1;
    root *= 2;
    root -= 2;
    Testing::expectTrue(root > 2 && root < 3 && root == Number("sqrt(8)") && ++root == Number("1 + sqrt(8)"), "an irrational number and builtin integers");
}

TEST_CASE(rangesAreStandardRanges)
{
    static_assert(std::ranges::input_range<NumberRange<Integer>>);
    static_assert(std::ranges::input_range<NumberRange<Rational>>);
    static_assert(std::ranges::viewable_range<NumberRange<Number>>);
    std::string visited;
    for (const Number& value : range(Number(0), Number("10^19"), Number("1/3")) | std::views::filter([](const Number& number) { return number.rational().isInteger(); }) | std::views::take(4)) {
        visited += value.toString() + " ";
    }
    Testing::expectEqual(visited, std::string("0 1 2 3 "));
}

TEST_CASE(rangesVisitExactlyTheirNumbers)
{
    std::string visited;
    for (const Integer& index : range(Integer(5))) {
        visited += index.toString();
    }
    Testing::expectEqual(visited, std::string("01234"));

    visited.clear();
    for (const Integer& index : range(Integer(-2), Integer(3))) {
        visited += index.toString() + " ";
    }
    Testing::expectEqual(visited, std::string("-2 -1 0 1 2 "));

    visited.clear();
    for (const Integer& index : range(Integer(10), Integer(0), Integer(-3))) {
        visited += index.toString() + " ";
    }
    Testing::expectEqual(visited, std::string("10 7 4 1 "));

    // Ten exact steps of 0.1: the binary floating point of the machine would stop at 0.9999999999999999.
    visited.clear();
    int steps = 0;
    for (const Decimal& value : range(Decimal(0), Decimal(1), Decimal("0.1"))) {
        visited = value.toString();
        ++steps;
    }
    Testing::expectEqual(steps, 10);
    Testing::expectEqual(visited, std::string("0.9"));

    steps = 0;
    for (const Rational& value : range(Rational(0), Rational(1), Rational("1/3"))) {
        (void)value;
        ++steps;
    }
    Testing::expectEqual(steps, 3);

    steps = 0;
    for (const Integer& index : range(Integer(3), Integer(3))) {
        (void)index;
        ++steps;
    }
    for (const Integer& index : range(Integer(3), Integer(0))) {
        (void)index;
        ++steps;
    }
    Testing::expectEqual(steps, 0);

    const Integer start("10^19");
    Integer last;
    for (const Integer& index : range(start, start + 5)) {
        last = index;
    }
    Testing::expectEqual(last.toString(), std::string("10000000000000000004"));

    Testing::expectThrows<std::invalid_argument>([] { (void)range(Integer(0), Integer(1), Integer(0)); }, "a zero step");
}

TEST_CASE(numberTextsAcceptPowers)
{
    Testing::expectEqual(Integer("10^19").toString(), std::string("10000000000000000000"));
    Testing::expectEqual(Integer("2^64").toString(), std::string("18446744073709551616"));
    Testing::expectEqual(Integer("2**10").toString(), std::string("1024"));
    Testing::expectEqual(Integer(" -3 ^ 3 ").toString(), std::string("-27"));
    Testing::expectEqual(Integer("-3^4").toString(), std::string("-81"));
    Testing::expectEqual(Integer("+3^4").toString(), std::string("81"));
    Testing::expectEqual(Integer("7^0").toString(), std::string("1"));
    Testing::expectEqual(Integer("0^0").toString(), std::string("1"));
    Testing::expectEqual(Integer("0^5").toString(), std::string("0"));
    Testing::expectEqual(Decimal("10^-3").toString(), std::string("0.001"));
    Testing::expectEqual(Decimal("2^-3").toString(), std::string("0.125"));
    Testing::expectEqual(Decimal("0.5^-3").toString(), std::string("8"));
    Testing::expectEqual(Decimal("1.5^2").toString(), std::string("2.25"));
    Testing::expectEqual(Decimal("0.2^-2").toString(), std::string("25"));
    Testing::expectEqual(Decimal("25e-1^-2").toString(), std::string("0.16"));
    Testing::expectEqual(Decimal("12e3^2").toString(), std::string("144000000"));
    Testing::expectEqual(Decimal("10^1000000000").toString(true), std::string("1e1000000000"));
    Testing::expectEqual(Decimal("10^-1000000000").toString(true), std::string("1e-1000000000"));
    Testing::expectEqual(Decimal("1^99999999999999999999999999").toString(), std::string("1"));
    Testing::expectEqual(Decimal("-1^99999999999999999999999999").toString(), std::string("-1"));
    Testing::expectEqual(Decimal("-1^99999999999999999999999998").toString(), std::string("-1"));
    Testing::expectEqual(Decimal("0^99999999999999999999999999").toString(), std::string("0"));
    Testing::expectEqual(Decimal("-0^0").toString(), std::string("-1"));
    Testing::expectEqual(Integer("2^-1").toString(), std::string("0"));
    Testing::expectEqual(Integer("3^200").toString(), Math::power(Integer(3), 200).toString());
    Testing::expectEqual(Math::power(Integer(3), 5).toString(), std::string("243"));
    Testing::expectEqual(Math::power(Decimal("-0.5"), -3).toString(), std::string("-8"));

    Testing::expectEqual(Rational("10^19/3").toString(), std::string("10000000000000000000/3"));
    Testing::expectEqual(Rational("3^-2").toString(), std::string("1/9"));
    Testing::expectEqual(Rational("2^10/2^12").toString(), std::string("1/4"));
    Testing::expectEqual(Rational("0.(3)^2").toString(), std::string("1/9"));
    Testing::expectEqual(Rational("-1^99999999999999999999999999").toString(), std::string("-1"));
    Testing::expectEqual(Rational("-1^99999999999999999999999998").toString(), std::string("-1"));
    Testing::expectEqual(Rational("-2^2/-3^3").toString(), std::string("4/27"));

    Testing::expectThrows<std::invalid_argument>([] { (void)Decimal("3^-1"); }, "1/3 is not a finite decimal");
    Testing::expectThrows<std::invalid_argument>([] { (void)Decimal("2^"); }, "a missing exponent");
    Testing::expectThrows<std::invalid_argument>([] { (void)Decimal("2^1.5"); }, "a fractional exponent");
    Testing::expectThrows<std::invalid_argument>([] { (void)Decimal("2^3^2"); }, "two exponents");
    Testing::expectThrows<std::invalid_argument>([] { (void)Decimal("^3"); }, "a missing base");
    Testing::expectThrows<std::invalid_argument>([] { (void)Decimal("--2^3"); }, "two signs");
    Testing::expectThrows<std::invalid_argument>([] { (void)Decimal("2^--3"); }, "two signs in the exponent");
    Testing::expectThrows<std::domain_error>([] { (void)Decimal("0^-1"); }, "zero to a negative power");
    Testing::expectThrows<std::out_of_range>([] { (void)Decimal("2^99999999999999999999999999"); }, "an exponent that cannot be read");
    Testing::expectThrows<std::length_error>([] { (void)Decimal("3^9999999999999"); }, "a power too long to be stored");
    Testing::expectThrows<std::length_error>([] { (void)Rational("3^-9999999999999"); }, "a fraction too long to be stored");
    Testing::expectThrows<std::out_of_range>([] { (void)Decimal("10^99999999999999999"); }, "a power of ten out of range");
    Testing::expectThrows<std::overflow_error>([] { (void)Math::power(Decimal(10), 99999999999999999); }, "a power of ten out of range");
}

TEST_CASE(smallFractionsMatchLargeArithmetic)
{
    std::mt19937_64 random(777);
    const auto randomFraction = [&](std::uint64_t bound) {
        const std::int64_t numerator = static_cast<std::int64_t>(random() % bound) - static_cast<std::int64_t>(bound / 2);
        const std::uint64_t denominator = random() % bound + 1;
        return Rational(Integer(numerator), Integer(denominator));
    };
    for (const std::uint64_t bound : {std::uint64_t{12}, std::uint64_t{1'000'000}, std::uint64_t{999'999'999'999'999'999}}) {
        for (int round = 0; round < 3000; ++round) {
            const Rational left = randomFraction(bound);
            const Rational right = randomFraction(bound);
            const Rational sum = left + right;
            const Rational product = left * right;
            // The schoolbook formulas on integers, reduced by the general gcd.
            const Integer crossLeft = left.numerator() * right.denominator();
            const Integer crossRight = right.numerator() * left.denominator();
            const Integer commonDenominator = left.denominator() * right.denominator();
            Testing::expectEqual(sum, Rational(crossLeft + crossRight, commonDenominator));
            Testing::expectEqual(left - right, Rational(crossLeft - crossRight, commonDenominator));
            Testing::expectEqual(product, Rational(left.numerator() * right.numerator(), commonDenominator));
            Testing::expectEqual(left.compare(right), (crossLeft - crossRight).signum());
            Testing::expectEqual(sum - right, left);
            if (!right.isZero()) {
                Testing::expectEqual(product / right, left);
            }
            // Reduced: the numerator and the denominator share no factor.
            Testing::expectEqual(Rational(sum.numerator(), sum.denominator()).denominator(), sum.denominator());
        }
    }
}
