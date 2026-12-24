#include "NewType/LimbArithmetic.hpp"

#include "tools/LimbText.hpp"
#include "tools/Testing.hpp"

#include <algorithm>
#include <format>
#include <random>

using namespace NewType::Internal;

namespace {

Limbs referenceMultiplyByLimb(std::span<const Limb> factor, Limb multiplier)
{
    Limbs product(factor.size() + 1);
    Uint128 carry = 0;
    for (std::size_t index = 0; index < factor.size(); ++index) {
        const Uint128 total = static_cast<Uint128>(factor[index]) * multiplier + carry;
        product[index] = static_cast<Limb>(total % limbBase);
        carry = total / limbBase;
    }
    product.back() = static_cast<Limb>(carry);
    return product;
}

Limbs referenceSum(std::span<const Limb> left, std::span<const Limb> right)
{
    Limbs sum(std::max(left.size(), right.size()) + 1);
    Limb carry = 0;
    for (std::size_t index = 0; index + 1 < sum.size(); ++index) {
        const Limb total = (index < left.size() ? left[index] : 0) + (index < right.size() ? right[index] : 0) + carry;
        sum[index] = total % limbBase;
        carry = total / limbBase;
    }
    sum.back() = carry;
    removeLeadingZeros(sum);
    return sum;
}

std::uint64_t referenceRemainder(std::span<const Limb> dividend, std::uint64_t divisor)
{
    Uint128 remainder = 0;
    for (std::size_t index = dividend.size(); index-- > 0;) {
        remainder = (remainder * limbBase + dividend[index]) % divisor;
    }
    return static_cast<std::uint64_t>(remainder);
}

}

TEST_CASE(limbDivisionByAPreparedDivisorMatchesTheHardware)
{
    std::mt19937_64 generator(1);
    const std::uint64_t divisors[] = {1, 2, 3, 7, 10, limbBase - 1, limbBase, limbBase + 1, std::uint64_t{1} << 63, (std::uint64_t{1} << 63) + 1, ~std::uint64_t{0}};
    for (std::uint64_t divisor : divisors) {
        const PreparedDivisor prepared(divisor);
        for (int trial = 0; trial < 2000; ++trial) {
            Uint128 dividend = (static_cast<Uint128>(generator()) << 64) | generator();
            dividend %= static_cast<Uint128>(divisor) << 64;
            if (trial == 0) {
                dividend = (static_cast<Uint128>(divisor) << 64) - 1;
            }
            if (trial == 1) {
                dividend = 0;
            }
            const WordDivision division = divideWide(dividend, prepared);
            Testing::expectTrue(division.quotient == static_cast<std::uint64_t>(dividend / divisor) && division.remainder == static_cast<std::uint64_t>(dividend % divisor), "divideWide agrees with the 128-bit division");
        }
    }
}

TEST_CASE(limbDivisionOfAnyValueByTheBase)
{
    std::mt19937_64 generator(2);
    for (int trial = 0; trial < 20000; ++trial) {
        Uint128 value = (static_cast<Uint128>(generator()) << 64) | generator();
        if (trial % 3 == 0) {
            value >>= generator() % 128;
        }
        if (trial == 0) {
            value = ~Uint128{0};
        }
        const WideDivision division = divideAnyByLimbBase(value);
        Testing::expectTrue(division.quotient == value / limbBase && division.remainder == value % limbBase, "divideAnyByLimbBase agrees with the 128-bit division");
    }
}

TEST_CASE(limbTextRoundTrip)
{
    Testing::expectEqual(Testing::textFromLimbs(Testing::limbsFromText("0")), std::string("0"));
    Testing::expectEqual(Testing::textFromLimbs(Testing::limbsFromText("000123")), std::string("123"));
    const std::string longText = "1234567890123456789012345678901234567890";
    const Limbs limbs = Testing::limbsFromText(longText);
    Testing::expectEqual(limbs.size(), std::size_t{3});
    Testing::expectEqual(limbs[0], Limb{345678901234567890});
    Testing::expectEqual(limbs[2], Limb{1234});
    Testing::expectEqual(Testing::textFromLimbs(limbs), longText);
}

TEST_CASE(limbComparisonIgnoresLeadingZeros)
{
    const Limbs one = {1};
    const Limbs oneWithZeros = {1, 0, 0};
    const Limbs base = {0, 1};
    Testing::expectEqual(compareLimbs(one, oneWithZeros), 0);
    Testing::expectEqual(compareLimbs(one, base), -1);
    Testing::expectEqual(compareLimbs(base, oneWithZeros), 1);
    Testing::expectEqual(compareLimbs(Limbs{}, Limbs{0, 0}), 0);
    Testing::expectTrue(isZero(Limbs{0, 0}) && !isZero(base), "isZero");
}

TEST_CASE(limbAdditionAndSubtractionPropagateCarries)
{
    std::mt19937_64 generator(3);
    for (std::size_t leftLength : {1u, 2u, 5u, 17u, 64u}) {
        for (std::size_t rightLength = 1; rightLength <= leftLength; rightLength += 3) {
            for (Testing::LimbPattern pattern : Testing::allLimbPatterns) {
                const Limbs left = Testing::patternedLimbs(generator, pattern, leftLength);
                const Limbs right = Testing::patternedLimbs(generator, Testing::LimbPattern::Random, rightLength);
                Limbs sum(leftLength);
                const Limb carry = addLimbs(sum, left, right);
                sum.push_back(carry);
                removeLeadingZeros(sum);
                Testing::expectEqual(Testing::textFromLimbs(sum), Testing::textFromLimbs(referenceSum(left, right)));

                Limbs difference(sum.size());
                Testing::expectEqual(subtractLimbs(difference, sum, right), Limb{0});
                Testing::expectEqual(compareLimbs(difference, left), 0);

                Limbs inPlace = left;
                inPlace.push_back(0);
                Testing::expectEqual(addLimbs(inPlace, inPlace, right), Limb{0});
                Testing::expectEqual(compareLimbs(inPlace, sum), 0);
            }
        }
    }
    Limbs nines(4, limbBase - 1);
    Testing::expectEqual(addLimb(nines, nines, 1), Limb{1});
    Testing::expectTrue(isZero(nines), "all nines plus one carries out");
    Testing::expectEqual(subtractLimb(nines, nines, 1), Limb{1});
    Testing::expectEqual(nines, Limbs(4, limbBase - 1));
}

TEST_CASE(limbProductsByOneLimbMatchTheReference)
{
    std::mt19937_64 generator(4);
    // The products by the words below 2^30 have a way of their own.
    const Limb multipliers[] = {0, 1, 2, 10, (Limb{1} << 30) - 1, Limb{1} << 30, limbBase / 2, limbBase - 1};
    for (std::size_t length : {1u, 2u, 3u, 8u, 33u, 200u}) {
        for (Testing::LimbPattern pattern : Testing::allLimbPatterns) {
            const Limbs factor = Testing::patternedLimbs(generator, pattern, length);
            for (Limb multiplier : multipliers) {
                const Limbs expected = referenceMultiplyByLimb(factor, multiplier);
                Limbs product(length);
                const Limb high = multiplyByLimb(product, factor, multiplier);
                product.push_back(high);
                Testing::expectEqual(product, expected);

                Limbs inPlace = factor;
                Testing::expectEqual(multiplyByLimb(inPlace, inPlace, multiplier), high);
                Testing::expectTrue(std::ranges::equal(inPlace, std::span(product).first(length)), "the same in place");
            }
        }
    }
}

// Words next to the ends of the ways of dividing, and limbs next to multiples of the word.
TEST_CASE(limbDivisionsByRandomWords)
{
    std::mt19937_64 generator(6);
    const auto randomWord = [&]() -> std::uint64_t {
        switch (generator() % 4) {
        case 0:
            return (std::uint64_t{1} << (generator() % 64)) + generator() % 5 - 2;
        case 1:
            return ~std::uint64_t{0} - limbBase + generator() % 9 - 4;
        case 2:
            return generator() >> 34;
        default:
            return generator() >> (generator() % 64);
        }
    };
    for (int round = 0; round < 60'000; ++round) {
        const std::uint64_t word = std::max<std::uint64_t>(1, randomWord());
        Limbs number(2 + generator() % (generator() % 4 == 0 ? 60 : 6));
        for (Limb& limb : number) {
            const std::uint64_t multiple = word >= limbBase ? 0 : generator() % (limbBase / word) * word;
            limb = generator() % 3 == 0 ? multiple + (multiple == 0 ? 0 : generator() % 2 - 1) : generator() % limbBase;
            limb = limb >= limbBase ? limbBase - 1 : limb;
        }
        Limbs expected(number.size());
        Uint128 remainder = 0;
        for (std::size_t index = number.size(); index-- > 0;) {
            const Uint128 dividend = remainder * limbBase + number[index];
            expected[index] = static_cast<Limb>(dividend / word);
            remainder = dividend % word;
        }
        Limbs quotient(number.size());
        const std::uint64_t left = divideByWord(quotient, number, word);
        if (quotient != expected || left != remainder || remainderByWord(number, word) != remainder) {
            Testing::fail(std::format("{} limbs by {}", number.size(), word));
        }
        const Limb multiplier = word % limbBase;
        Limbs product(number.size());
        const Limb high = multiplyByLimb(product, number, multiplier);
        product.push_back(high);
        if (product != referenceMultiplyByLimb(number, multiplier)) {
            Testing::fail(std::format("{} limbs times {}", number.size(), multiplier));
        }
    }
}

TEST_CASE(limbDivisionByOneWord)
{
    std::mt19937_64 generator(5);
    // The words up to 2^30 have a way of their own, and those above 2^64 - 10^18 are too large for pairs of limbs.
    constexpr std::uint64_t largest = ~std::uint64_t{0};
    const std::uint64_t divisors[] = {1, 2, 3, 4, 7, 9, 10, 65'535, 65'536, 65'537, (std::uint64_t{1} << 30) - 1, std::uint64_t{1} << 30, (std::uint64_t{1} << 30) + 1, 1'000'000'007 * std::uint64_t{3},
        limbBase - 1, limbBase, limbBase + 7, std::uint64_t{1} << 63, largest - limbBase, largest - limbBase + 1, largest};
    for (std::size_t length : {1u, 2u, 3u, 9u, 50u}) {
        for (Testing::LimbPattern pattern : Testing::allLimbPatterns) {
            const Limbs dividend = Testing::patternedLimbs(generator, pattern, length);
            for (std::uint64_t divisor : divisors) {
                Limbs quotient(length);
                const std::uint64_t remainder = divideByWord(quotient, dividend, divisor);
                Testing::expectEqual(remainder, referenceRemainder(dividend, divisor));
                Testing::expectEqual(remainderByWord(dividend, divisor), remainder);
                // dividend = quotient * divisor + remainder, checked limb by limb in 128 bits.
                Uint128 carry = remainder;
                bool matches = true;
                for (std::size_t index = 0; index < length; ++index) {
                    const Uint128 total = static_cast<Uint128>(quotient[index]) * divisor + carry;
                    matches = matches && static_cast<Limb>(total % limbBase) == dividend[index];
                    carry = total / limbBase;
                }
                Testing::expectTrue(matches && carry == 0, "quotient * divisor + remainder == dividend");

                Limbs inPlace = dividend;
                Testing::expectEqual(divideByWord(inPlace, inPlace, divisor), remainder);
                Testing::expectEqual(inPlace, quotient);
            }
        }
    }
}
