// The numbers too long to be stored. With small exponents every result is checked against exact fractions; with
// astronomical exponents, against what the algebra says.

#include "NewType/Giant.hpp"
#include "NewType/NewMath.hpp"

#include "tools/TestData.hpp"
#include "tools/Testing.hpp"

#include <array>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace NewType;

namespace {

Integer fortyToTheFortieth() { return Math::power(Integer(40), 40); }

std::string firstCharactersOf(const Giant& number, std::size_t count)
{
    const std::unique_ptr<TextStream> stream = number.openTextStream();
    return readTextStreamPrefix(*stream, count);
}

Rational tenToThe(std::int64_t exponent) { return Math::power(Rational(10), exponent); }

struct Sample {
    Giant giant;
    Rational exact;
};

// A sum of one to four terms with small exponents, close together or far apart.
Sample randomSample(std::mt19937_64& random)
{
    static constexpr std::array<int, 16> denominators{1, 1, 1, 1, 1, 2, 3, 5, 7, 8, 9, 11, 13, 21, 37, 101};
    Sample sample;
    std::int64_t exponent = static_cast<std::int64_t>(random() % 120) - 40;
    const int termCount = 1 + static_cast<int>(random() % 4);
    for (int index = 0; index < termCount; ++index) {
        std::int64_t numerator = static_cast<std::int64_t>(random() % 1999) - 999;
        if (numerator == 0) {
            numerator = 1;
        }
        const Rational coefficient{Integer(numerator), Integer(denominators[random() % denominators.size()])};
        sample.giant = sample.giant + Giant(coefficient, Integer(exponent));
        sample.exact += coefficient * tenToThe(exponent);
        exponent -= random() % 3 == 0 ? static_cast<std::int64_t>(random() % 12) : 20 + static_cast<std::int64_t>(random() % 60);
    }
    return sample;
}

Rational exactValueOf(const Giant& giant)
{
    const std::optional<Rational> value = giant.toRationalIfAtMostDigits(100'000);
    Testing::expectTrue(value.has_value(), "a small giant has an exact fraction");
    return *value;
}

// The `width` digits of |value| from the weight 10^lowPower up.
std::string digitsOf(const Rational& value, std::int64_t lowPower, std::int64_t width)
{
    const Integer whole(Math::floor(Math::abs(value) * tenToThe(-lowPower)));
    std::string text = (whole % Math::power(Integer(10), width)).toString();
    text.insert(0, static_cast<std::size_t>(width) - text.size(), '0');
    return text;
}

constexpr std::array<RoundingMode, 7> everyMode{RoundingMode::HalfEven, RoundingMode::HalfAwayFromZero, RoundingMode::HalfTowardZero, RoundingMode::TowardZero,
    RoundingMode::AwayFromZero, RoundingMode::Floor, RoundingMode::Ceiling};

// "cycle*repetitions,cycle*repetitions|..." of the reference file: the digits before the point, then after it.
Giant giantFromSpec(const std::string& spec)
{
    const bool negative = spec[0] == '-';
    const std::size_t bar = spec.find('|');
    struct Run {
        std::string cycle;
        Integer length;
    };
    const auto parseRuns = [](const std::string& text) {
        std::vector<Run> runs;
        std::stringstream parts(text);
        for (std::string part; std::getline(parts, part, ',');) {
            const std::size_t star = part.find('*');
            const std::string cycle = part.substr(0, star);
            runs.push_back({cycle, Integer(part.substr(star + 1)) * Integer(static_cast<std::uint64_t>(cycle.size()))});
        }
        return runs;
    };
    const std::vector<Run> integerRuns = parseRuns(spec.substr(1, bar - 1));
    const std::vector<Run> fractionRuns = parseRuns(spec.substr(bar + 1));
    // A cycle c of n digits repeated down to the weight 10^p over a run of r digits: c (10^r - 1) / (10^n - 1) * 10^p.
    Giant sum;
    const auto addRuns = [&](const std::vector<Run>& runs, Integer top) {
        for (const Run& run : runs) {
            top -= run.length;
            const Rational coefficient{Integer(run.cycle), Math::power(Integer(10), static_cast<std::int64_t>(run.cycle.size())) - Integer(1)};
            sum = sum + Giant(coefficient) * (Giant::powerOfTen(top + run.length) - Giant::powerOfTen(top));
        }
    };
    Integer integerLength;
    for (const Run& run : integerRuns) {
        integerLength += run.length;
    }
    addRuns(integerRuns, integerLength);
    addRuns(fractionRuns, Integer(0));
    return negative ? -sum : sum;
}

std::string actualResultOf(const std::vector<std::string>& fields)
{
    constexpr std::size_t textPrefixLength = 160;
    const std::string& operation = fields[0];
    if (operation == "ADD") {
        return (giantFromSpec(fields[1]) + giantFromSpec(fields[2])).toString();
    }
    if (operation == "SUB") {
        return (giantFromSpec(fields[1]) - giantFromSpec(fields[2])).toString();
    }
    if (operation == "CMP") {
        return std::to_string(Giant::compare(giantFromSpec(fields[1]), giantFromSpec(fields[2])));
    }
    if (operation == "SHIFT") {
        return (giantFromSpec(fields[1]) * Giant::powerOfTen(Integer(fields[2]))).toString();
    }
    if (operation == "MUL") {
        return (giantFromSpec(fields[1]) * Giant(Rational(Integer(fields[2])))).toString();
    }
    if (operation == "DIV") {
        return firstCharactersOf(giantFromSpec(fields[1]).dividedBy(Giant(Rational(Integer(fields[2])))), textPrefixLength);
    }
    if (operation == "INTPART") {
        return Math::trunc(giantFromSpec(fields[1])).toString();
    }
    if (operation == "LOWDIGITS") {
        return Math::abs(Math::trunc(giantFromSpec(fields[1]))).remainder(Giant::powerOfTen(Integer(fields[2]))).toString();
    }
    return "unknown operation " + operation;
}

}

TEST_CASE(giantDigitsMatchExactFractions)
{
    std::mt19937_64 random(20261213);
    for (int round = 0; round < 1500; ++round) {
        const Sample sample = randomSample(random);
        const Giant& giant = sample.giant;
        const Rational& exact = sample.exact;
        Testing::expectEqual(giant.signum(), exact.signum());
        Testing::expectEqual(exactValueOf(giant), exact);
        if (exact.isZero()) {
            Testing::expectTrue(giant.isZero(), "an exact zero has no term");
            continue;
        }
        for (int window = 0; window < 6; ++window) {
            const std::int64_t lowPower = static_cast<std::int64_t>(random() % 240) - 140;
            const std::int64_t width = 1 + static_cast<std::int64_t>(random() % 45);
            Testing::expectEqual(giant.digitsFrom(Integer(lowPower + width - 1), static_cast<std::size_t>(width)), digitsOf(exact, lowPower, width));
        }
        Testing::expectEqual(giant.isInteger(), exact.isInteger());
        Testing::expectEqual(giant.hasFiniteExpansion(), exact.hasFiniteDecimalExpansion());
        Testing::expectEqual(giant.leadingDigitPower().toInt64(), exact.toDecimal(Precision::significantDigits(1, RoundingMode::TowardZero)).leadingDigitExponent());
        for (const RoundingMode mode : everyMode) {
            Testing::expectEqual(exactValueOf(giant.rounded(mode)), Rational(exact.rounded(mode)));
        }
        if (const std::optional<Decimal> finite = exact.toExactDecimal()) {
            Testing::expectEqual(giant.toString(), finite->toString());
            Testing::expectEqual(giant.lowestDigitPower()->toInt64(), finite->leadingDigitExponent() - static_cast<std::int64_t>(finite->significantDigitCount()) + 1);
        } else {
            // 150 places, truncated: a prefix of the stream.
            const std::string expected = exact.toFixedPlaces(150);
            Testing::expectEqual(firstCharactersOf(giant, expected.size()), expected);
            Testing::expectThrows<std::length_error>([&] { (void)giant.toString(); }, "the text of an endless expansion");
        }
    }
}

TEST_CASE(giantArithmeticMatchesExactFractions)
{
    std::mt19937_64 random(77);
    for (int round = 0; round < 800; ++round) {
        const Sample left = randomSample(random);
        const Sample right = randomSample(random);
        Testing::expectEqual(exactValueOf(left.giant + right.giant), left.exact + right.exact);
        Testing::expectEqual(exactValueOf(left.giant - right.giant), left.exact - right.exact);
        Testing::expectEqual(exactValueOf(left.giant * right.giant), left.exact * right.exact);
        Testing::expectEqual(Giant::compare(left.giant, right.giant), left.exact.compare(right.exact));
        Testing::expectTrue(left.giant - left.giant == Giant(), "x - x is zero");
        Testing::expectEqual(exactValueOf(-left.giant), -left.exact);
        const auto power = static_cast<std::int64_t>(random() % 4);
        Testing::expectEqual(exactValueOf(Math::power(left.giant, power)), Math::power(left.exact, power));
        // A divisor of one term.
        const Rational divisorCoefficient{Integer(static_cast<std::int64_t>(random() % 99) + 1), Integer(static_cast<std::int64_t>(random() % 13) + 1)};
        const auto divisorExponent = static_cast<std::int64_t>(random() % 40) - 20;
        const Giant divisor(random() % 2 == 0 ? divisorCoefficient : -divisorCoefficient, Integer(divisorExponent));
        const Rational exactDivisor = exactValueOf(divisor);
        Testing::expectEqual(exactValueOf(left.giant.dividedBy(divisor)), left.exact / exactDivisor);
        Testing::expectEqual(exactValueOf(left.giant.remainder(divisor)), left.exact % exactDivisor);
        Testing::expectEqual(exactValueOf(Math::power(divisor, -3)), Math::power(exactDivisor, -3));
        // A divisor of several terms: the quotient is exact or refused, the remainder always there.
        if (!right.exact.isZero()) {
            Testing::expectEqual(exactValueOf((left.giant * right.giant).dividedBy(right.giant)), left.exact);
            Testing::expectEqual(exactValueOf(left.giant.remainder(right.giant)), left.exact % right.exact);
            try {
                Testing::expectEqual(exactValueOf(left.giant.dividedBy(right.giant)), left.exact / right.exact);
            } catch (const std::invalid_argument&) {
            }
        }
    }
}

TEST_CASE(giantsDivideBySums)
{
    const Integer n = fortyToTheFortieth();
    const Giant one(Rational(1));
    const Giant power = Giant::powerOfTen(n);
    const Giant sum = power + one;
    const Giant difference = power - one;
    Testing::expectEqual((Giant::powerOfTen(2 * n) - one).dividedBy(difference), sum);
    Testing::expectEqual((sum * sum * sum).dividedBy(sum), sum * sum);
    Testing::expectEqual((sum * Giant(Rational("-3/7"))).dividedBy(sum), Giant(Rational("-3/7")));
    Testing::expectEqual((Giant::powerOfTen(7 * n) - one).dividedBy(difference).terms().size(), std::size_t{7});
    Testing::expectEqual(Giant().dividedBy(sum), Giant());
    Testing::expectThrows<std::invalid_argument>([&] { (void)one.dividedBy(difference); }, "1 / (10^n - 1) has no end");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(sum * sum + one).dividedBy(sum); }, "a remainder of 1");
    Testing::expectThrows<std::invalid_argument>([&] { (void)(Giant::powerOfTen(n * n) - one).dividedBy(difference); }, "a quotient of 40^40 terms");
    Testing::expectThrows<std::domain_error>([&] { (void)sum.dividedBy(Giant()); }, "a division by zero");

    Testing::expectEqual(sum.remainder(difference), Giant(Rational(2)));
    Testing::expectEqual((-sum).remainder(difference), Giant(Rational(-2)));
    Testing::expectEqual(sum.remainder(-difference), Giant(Rational(2)));
    Testing::expectEqual(difference.remainder(sum), difference);
    Testing::expectEqual(sum.remainder(sum), Giant());
    Testing::expectEqual(Giant(Rational("5/3")).remainder(sum), Giant(Rational("5/3")));
    // 10^(3n) = (10^n - 1) (10^(2n) + 10^n + 1) + 1
    Testing::expectEqual(Giant::powerOfTen(3 * n).remainder(difference), one);
    Testing::expectEqual((Giant::powerOfTen(3 * n) + Giant(Rational("1/2"))).remainder(difference), Giant(Rational("3/2")));
    Testing::expectThrows<std::length_error>([&] { (void)Giant::powerOfTen(n * n).remainder(difference); }, "a quotient of 40^40 terms");
    Testing::expectThrows<std::domain_error>([&] { (void)sum.remainder(Giant()); }, "a remainder by zero");
}

TEST_CASE(giantsWithManyCloseTermsStayQuick)
{
    // 200 terms that all become one when the last two come close.
    Giant ladder;
    Rational exact;
    for (std::int64_t step = 0; step < 200; ++step) {
        ladder = ladder + Giant(Rational(1), Integer(25 * step));
        exact += tenToThe(25 * step);
    }
    Testing::expectEqual(exactValueOf(ladder), exact);
    Testing::expectEqual(exactValueOf(ladder * ladder), exact * exact);
    Testing::expectEqual(exactValueOf((ladder * ladder).dividedBy(ladder)), exact);
    Testing::expectEqual(exactValueOf(ladder.remainder(Giant(Rational(1), Integer(70)) + Giant(Rational(3)))), exact % (tenToThe(70) + Rational(3)));
}

TEST_CASE(giantTenToTheFortyToTheFortiethMinusOneIsARunOfNines)
{
    const Integer exponent = fortyToTheFortieth();
    const Giant nines = Giant::powerOfTen(exponent) - Giant(Rational(1));
    Testing::expectTrue(nines.integerDigitCount() == exponent, "40^40 digits");
    Testing::expectTrue(nines.isInteger() && nines.signum() == 1, "a positive integer");
    Testing::expectEqual(nines.digitAtPower(Integer(0)), 9);
    Testing::expectEqual(nines.digitAtPower(exponent - Integer(1)), 9);
    Testing::expectEqual(nines.digitAtPower(exponent), 0);
    Testing::expectEqual(nines.digitAtPower(Integer(-1)), 0);
    Testing::expectEqual(nines.digitAtPower(Integer("123456789012345678901234567890")), 9);
    Testing::expectEqual(firstCharactersOf(nines, 50), std::string(50, '9'));
    Testing::expectEqual(nines.preview(), std::string(20, '9') + "..." + std::string(20, '9') + " (" + exponent.toString() + " digits)");
    Testing::expectTrue(!nines.toRationalIfAtMostDigits(1'000'000).has_value(), "too long for a fraction");
    Testing::expectThrows<std::length_error>([&] { (void)nines.toString(); }, "the text of 40^40 digits");

    // Back to 10^(40^40), then to zero.
    const Giant power = nines + Giant(Rational(1));
    Testing::expectTrue(power.exponentIfPowerOfTen().has_value() && *power.exponentIfPowerOfTen() == exponent, "nines + 1 is the power of ten");
    Testing::expectTrue((power - Giant::powerOfTen(exponent)).isZero(), "10^N - 10^N");
    Testing::expectEqual(firstCharactersOf(power, 8), std::string("10000000"));
    Testing::expectTrue(power.integerDigitCount() == exponent + Integer(1), "one more digit");

    // Seven times the nines: 6999...9993.
    const Giant sevenTimes = nines * Giant(Rational(7));
    Testing::expectEqual(sevenTimes.preview(5), std::string("69999...99993 (") + (exponent + Integer(1)).toString() + " digits)");
    // A ninth: only ones. A seventh: the block 142857, 40^40 being a multiple of 6.
    const Giant ones = nines.dividedBy(Giant(Rational(9)));
    Testing::expectTrue(ones.isInteger() && ones.integerDigitCount() == exponent, "the ones");
    Testing::expectEqual(ones.digitsFrom(Integer("999999999999999999999999999999"), 30), std::string(30, '1'));
    const Giant seventh = nines.dividedBy(Giant(Rational(7)));
    Testing::expectTrue((exponent % Integer(6)).isZero() == seventh.isInteger(), "a seventh of 10^N - 1 is an integer when 6 divides N");
    Testing::expectEqual(firstCharactersOf(seventh, 18), std::string("142857142857142857"));
    // 40^40 is 4 modulo 6: the last digit before the point is the fourth of a block.
    Testing::expectEqual(seventh.digitsFrom(Integer(11), 12), std::string("571428571428"));
    Testing::expectEqual(seventh.digitsFrom(Integer(-1), 6), std::string("428571"));
    // 10^N / 3 goes on forever after the point.
    const Giant third = power.dividedBy(Giant(Rational(3)));
    Testing::expectTrue(!third.isInteger() && !third.hasFiniteExpansion(), "a third of 10^N");
    Testing::expectEqual(third.digitsFrom(Integer(4), 10), std::string(10, '3'));
    Testing::expectEqual(third.preview(4), std::string("3333...3333.3333... (") + exponent.toString() + " digits before the point)");
    Testing::expectTrue(Math::floor(third) == (power - Giant(Rational(1))).dividedBy(Giant(Rational(3))), "floor(10^N / 3) is (10^N - 1) / 3");
    Testing::expectTrue(Math::ceil(third) == (power + Giant(Rational(2))).dividedBy(Giant(Rational(3))), "ceil(10^N / 3) is (10^N + 2) / 3");
    Testing::expectTrue(Math::ceil(third).isInteger() && Math::ceil(third).digitAtPower(Integer(0)) == 4, "... which ends with a 4");
    Testing::expectTrue((third * Giant(Rational(3))) == power, "three thirds");
}

TEST_CASE(giantProductsAndPowersOfSums)
{
    const Integer exponent = fortyToTheFortieth();
    const Giant power = Giant::powerOfTen(exponent);
    const Giant one(Rational(1));
    // (10^N - 1)^2 = 10^(2N) - 2 * 10^N + 1 = 99...9800...01.
    const Giant square = Math::power(power - one, 2);
    Testing::expectTrue(square == Giant::powerOfTen(exponent * Integer(2)) - power * Giant(Rational(2)) + one, "the square of the nines");
    Testing::expectEqual(square.digitsFrom(exponent + Integer(2), 6), std::string("998000"));
    Testing::expectEqual(square.digitsFrom(Integer(3), 4), std::string("0001"));
    Testing::expectTrue(square.integerDigitCount() == exponent * Integer(2), "twice the digits");
    // (10^N - 1) (10^N + 1) = 10^(2N) - 1.
    Testing::expectTrue((power - one) * (power + one) == Giant::powerOfTen(exponent * Integer(2)) - one, "a difference of squares");
    // (10^N + 1)^5 has the binomial coefficients 1 5 10 10 5 1.
    const Giant fifth = Math::power(power + one, 5);
    Testing::expectEqual(fifth.terms().size(), std::size_t{6});
    Testing::expectEqual(fifth.digitsFrom(exponent * Integer(3) + Integer(1), 2), std::string("10"));
    Testing::expectEqual(fifth.digitAtPower(exponent), 5);
    // Powers of one term, with any exponent.
    const Giant huge = Giant(Rational("-3/2"), exponent);
    Testing::expectTrue(Math::power(huge, -2) == Giant(Rational("4/9"), -(exponent * Integer(2))), "(-3/2 * 10^N)^-2");
    Testing::expectTrue(Math::power(Giant::powerOfTen(1), exponent) == power, "10^(40^40) from 10");
    Testing::expectTrue(Math::power(Giant(-1, exponent), exponent + 1).isNegative(), "an odd power of a negative number");
    Testing::expectTrue(Math::power(power, 0) == one, "x^0");
    Testing::expectThrows<std::invalid_argument>([&] { (void)one.dividedBy(power - one); }, "a division by a sum");
    Testing::expectThrows<std::invalid_argument>([&] { (void)Math::power(power - one, -1); }, "a negative power of a sum");
    Testing::expectThrows<std::domain_error>([&] { (void)power.dividedBy(Giant()); }, "a division by zero");
    Testing::expectThrows<std::domain_error>([&] { (void)Math::power(Giant(0), -1); }, "zero to a negative power");
    Testing::expectThrows<std::length_error>([&] { (void)Math::power(power - one, 5000); }, "a power with too many terms");
    Testing::expectThrows<std::length_error>([&] { (void)Math::power(Giant(3, exponent), exponent); }, "a coefficient too long to be stored");
}

TEST_CASE(giantComparisonsAndRoundingsFarFromThePoint)
{
    const Integer exponent = fortyToTheFortieth();
    const Giant power = Giant::powerOfTen(exponent);
    const Giant tiny = Giant::powerOfTen(-exponent);
    const Giant one(Rational(1));
    Testing::expectTrue(power > power - one && power - one > power - Giant(Rational(2)), "the order of neighbours");
    Testing::expectTrue(tiny > Giant() && -tiny < Giant() && tiny < Giant(Rational("1e-1000")), "the order of tiny numbers");
    Testing::expectTrue(power + tiny > power && power - tiny < power, "a tiny difference is seen");
    // A tiny number rounds like its sign.
    Testing::expectTrue(Math::floor(tiny).isZero() && Math::ceil(tiny) == one && Math::floor(-tiny) == -one && Math::ceil(-tiny).isZero(), "the roundings of tiny numbers");
    Testing::expectTrue(tiny.rounded(RoundingMode::HalfEven).isZero() && tiny.rounded(RoundingMode::AwayFromZero) == one, "half even and away from zero");
    // Just above or below a half, and just below an integer.
    const Giant half(Rational("1/2"));
    Testing::expectTrue((half + tiny).rounded(RoundingMode::HalfEven) == one && (half - tiny).rounded(RoundingMode::HalfEven).isZero(), "around a half");
    Testing::expectTrue(half.rounded(RoundingMode::HalfEven).isZero() && (half + one).rounded(RoundingMode::HalfEven) == Giant(Rational(2)), "ties go to the even integer");
    Testing::expectTrue(Math::floor(Giant(Rational(5)) - tiny) == Giant(Rational(4)) && (Giant(Rational(5)) - tiny).rounded(RoundingMode::HalfEven) == Giant(Rational(5)), "just below 5");
    Testing::expectTrue(Math::trunc(Giant(Rational(-5)) + tiny) == Giant(Rational(-4)) && Math::floor(Giant(Rational(-5)) + tiny) == Giant(Rational(-5)), "just above -5");
    Testing::expectTrue((power + half).rounded(RoundingMode::HalfEven) == power && (power + one + half).rounded(RoundingMode::HalfEven) == power + Giant(Rational(2)), "ties on a giant");
    Testing::expectTrue((power + half + tiny).rounded(RoundingMode::HalfTowardZero) == power + one, "past the tie");
    Testing::expectEqual((power - one + tiny).digitsFrom(Integer(1), 4), std::string("9900"));
    Testing::expectEqual((power - tiny).digitsFrom(Integer(1), 4), std::string("9999"));
    // The remainder by a power of ten keeps the last digits.
    const Giant nines = power - one;
    Testing::expectTrue(nines.remainder(Giant::powerOfTen(Integer(5))) == Giant(Rational(99999)), "the last five digits");
    Testing::expectTrue((nines * Giant(Rational(7))).remainder(Giant(Rational(1000))) == Giant(Rational(993)), "the last three digits of seven times the nines");
    Testing::expectTrue(power.remainder(Giant(Rational(7))) == Giant(Math::power(10, 4) % 7), "10^(40^40) modulo 7: the exponent is 4 modulo 6");
}

TEST_CASE(giantLiteralsAndTexts)
{
    Testing::expectEqual(Giant::fromDecimalLiteral("12.5e3").toString(), std::string("12500"));
    Testing::expectEqual(Giant::fromDecimalLiteral("-0.004").toString(), std::string("-0.004"));
    Testing::expectEqual(Giant().toString(), std::string("0"));
    Testing::expectEqual(firstCharactersOf(Giant(), 10), std::string("0"));
    Testing::expectEqual(Giant(Rational("1/8")).toString(), std::string("0.125"));
    Testing::expectEqual(Giant(Rational(-1200)).toString(), std::string("-1200"));
    Testing::expectEqual(firstCharactersOf(Giant(Rational("-1/3")), 8), std::string("-0.33333"));
    const Giant literal = Giant::fromDecimalLiteral("-12.5e+999999999999999999999");
    Testing::expectTrue(literal.isNegative() && literal.integerDigitCount() == Integer("1000000000000000000001"), "a literal with a long exponent");
    Testing::expectEqual(firstCharactersOf(literal, 6), std::string("-12500"));
    const Giant small = Giant::fromDecimalLiteral("7e-999999999999999999999");
    Testing::expectEqual(firstCharactersOf(small, 6), std::string("0.0000"));
    Testing::expectEqual(small.digitAtPower(Integer("-999999999999999999999")), 7);
    Testing::expectTrue(*small.lowestDigitPower() == Integer("-999999999999999999999") && small.leadingDigitPower() == Integer("-999999999999999999999"), "the only digit");
    Testing::expectEqual(small.preview(3), std::string("7e-999999999999999999999"));
    Testing::expectEqual((Giant(Rational("-1/7")) * small).preview(5), std::string("-1e-999999999999999999999"));
    Testing::expectEqual((Giant(Rational("1/3")) * small).preview(5), std::string("2.3333...e-999999999999999999999"));
    Testing::expectEqual(Giant(Rational("123456789/1000")).preview(3), std::string("123456.789"));
    Testing::expectEqual(Giant(Rational(Integer("123456789012345678901234567890"))).preview(4), std::string("1234...7890 (30 digits)"));
    Testing::expectThrows<std::invalid_argument>([] { (void)Giant::fromDecimalLiteral("1e"); }, "an incomplete exponent");
    Testing::expectThrows<std::invalid_argument>([] { (void)Giant::fromDecimalLiteral("1e1.5"); }, "a fractional exponent");
    Testing::expectThrows<std::invalid_argument>([] { (void)Giant::fromDecimalLiteral("abc"); }, "no number");
    // A long text is read in several steps and stays the same.
    const Giant long1 = Giant::powerOfTen(Integer(10000)) - Giant(Rational(1));
    Testing::expectEqual(long1.toString(), std::string(10000, '9'));
    const Giant long2 = (Giant::powerOfTen(Integer(9000)) - Giant(Rational(1))).dividedBy(Giant(Rational(7)));
    const std::string text = long2.toString();
    Testing::expectEqual(text.size(), std::size_t{9000});
    for (std::size_t index = 0; index < text.size(); index += 997) {
        Testing::expectEqual(text[index], "142857"[index % 6]);
    }
}

// tests/data/PatternNumbers.txt comes from Python's fractions.Fraction (tests/tools/GeneratePatternNumbers.py):
// numbers given as runs of repeated digits, which are sums of powers of ten with fractions for coefficients.
TEST_CASE(giantRunsOfDigitsMatchPythonFractions)
{
    const std::vector<Testing::DataLine> lines = Testing::readTestData("PatternNumbers.txt");
    Testing::MismatchReport mismatches;
    for (const Testing::DataLine& line : lines) {
        const std::string& expected = line.fields[line.fields[0] == "INTPART" ? 2 : 3];
        std::string actual;
        try {
            actual = actualResultOf(line.fields);
        } catch (const std::exception& error) {
            actual = std::string("exception: ") + error.what();
        }
        if (actual != expected) {
            mismatches.record(line, actual, expected);
        }
    }
    Testing::expectTrue(lines.size() > 4000, "the whole reference file was read");
    mismatches.expectNone();
}
