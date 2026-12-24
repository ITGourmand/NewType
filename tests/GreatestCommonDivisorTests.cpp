#include "NewType/Division.hpp"
#include "NewType/GreatestCommonDivisor.hpp"
#include "NewType/Multiplication.hpp"

#include "tools/LimbText.hpp"
#include "tools/TestData.hpp"
#include "tools/Testing.hpp"

#include <algorithm>
#include <format>
#include <numeric>
#include <random>
#include <tuple>
#include <utility>

using namespace NewType::Internal;

namespace {

bool divides(std::span<const Limb> divisor, std::span<const Limb> dividend)
{
    if (isZero(divisor)) {
        return isZero(dividend);
    }
    Limbs quotient;
    Limbs remainder;
    divideLimbs(quotient, remainder, dividend, divisor);
    return remainder.empty();
}

void expectGreatestCommonDivisor(std::span<const Limb> first, std::span<const Limb> second, std::string_view context)
{
    const Limbs expected = greatestCommonDivisorByEuclid(first, second);
    const Limbs actual = greatestCommonDivisor(first, second);
    if (actual != expected) {
        Testing::fail(std::format("the gcd differs from Euclid's for {}", context));
    }
    if (greatestCommonDivisorByLehmer(first, second) != expected) {
        Testing::fail(std::format("Lehmer differs from Euclid for {}", context));
    }
    if (!divides(actual, first) || !divides(actual, second)) {
        Testing::fail(std::format("the gcd does not divide both operands for {}", context));
    }
    if (greatestCommonDivisor(second, first) != expected) {
        Testing::fail(std::format("the gcd is not symmetric for {}", context));
    }
}

}

TEST_CASE(greatestCommonDivisorMatchesPython)
{
    Testing::MismatchReport report;
    for (const Testing::DataLine& line : Testing::readTestData("LimbOperations.txt")) {
        if (line.fields[0] != "GCD") {
            continue;
        }
        const Limbs first = Testing::limbsFromText(line.fields[1]);
        const Limbs second = Testing::limbsFromText(line.fields[2]);
        const std::string dispatched = Testing::textFromLimbs(greatestCommonDivisor(first, second));
        const std::string lehmer = Testing::textFromLimbs(greatestCommonDivisorByLehmer(first, second));
        const std::string euclid = Testing::textFromLimbs(greatestCommonDivisorByEuclid(first, second));
        if (dispatched != line.fields[3]) {
            report.record(line, "gcd " + dispatched, line.fields[3]);
        }
        if (lehmer != line.fields[3]) {
            report.record(line, "Lehmer " + lehmer, line.fields[3]);
        }
        if (euclid != line.fields[3]) {
            report.record(line, "Euclid " + euclid, line.fields[3]);
        }
    }
    report.expectNone();
}

TEST_CASE(greatestCommonDivisorFindsCommonFactors)
{
    std::mt19937_64 generator(31);
    for (std::size_t commonLength : {0u, 1u, 2u, 3u, 20u, 150u}) {
        for (std::size_t firstLength : {1u, 2u, 3u, 4u, 9u, 40u, 300u}) {
            for (std::size_t secondLength : {1u, 3u, 8u, 41u, 299u}) {
                const auto pattern = Testing::allLimbPatterns[generator() % std::size(Testing::allLimbPatterns)];
                const Limbs common = commonLength == 0 ? Limbs{1} : Testing::patternedLimbs(generator, pattern, commonLength);
                const Limbs first = multiplyLimbs(common, Testing::patternedLimbs(generator, Testing::allLimbPatterns[generator() % std::size(Testing::allLimbPatterns)], firstLength));
                const Limbs second = multiplyLimbs(common, Testing::randomLimbs(generator, secondLength));
                expectGreatestCommonDivisor(first, second, std::format("{} and {} limbs sharing {} limbs", first.size(), second.size(), commonLength));
            }
        }
    }
}

TEST_CASE(greatestCommonDivisorOfConsecutiveFibonacciNumbers)
{
    // The longest run of quotients equal to 1: every Lehmer step stops on its bound.
    Limbs previous = {1};
    Limbs current = {1};
    for (int index = 0; index < 20000; ++index) {
        Limbs next(current.size() + 1, 0);
        std::copy(current.begin(), current.end(), next.begin());
        [[maybe_unused]] const Limb carry = addLimbs(next, next, previous);
        removeLeadingZeros(next);
        previous = std::move(current);
        current = std::move(next);
    }
    Testing::expectEqual(greatestCommonDivisor(current, previous), (Limbs{1}));
    Limbs doubled(current.size() + 1, 0);
    doubled.back() = multiplyByLimb(std::span<Limb>(doubled).first(current.size()), current, 6);
    Limbs doubledPrevious(previous.size() + 1, 0);
    doubledPrevious.back() = multiplyByLimb(std::span<Limb>(doubledPrevious).first(previous.size()), previous, 6);
    removeLeadingZeros(doubled);
    removeLeadingZeros(doubledPrevious);
    Testing::expectEqual(greatestCommonDivisor(doubled, doubledPrevious), (Limbs{6}));
}

// Numbers made backwards from their quotients: ones, large ones, and those next to a power of two, where the steps on the
// leading digits stop; and numbers that nearly begin with the same digits.
TEST_CASE(greatestCommonDivisorTakesAnyQuotients)
{
    std::mt19937_64 generator(34);
    const auto randomQuotient = [&]() -> Limb {
        switch (generator() % 5) {
        case 0:
            return 1;
        case 1:
            return 1 + generator() % 9;
        case 2:
            return (Limb{1} << (20 + generator() % 39)) + generator() % 3 - 1;
        case 3:
            return limbBase - 1 - generator() % 3;
        default:
            return 1 + generator() % (limbBase >> (generator() % 59));
        }
    };
    for (int round = 0; round < 1'500; ++round) {
        Limbs second = Testing::randomLimbs(generator, 1 + generator() % 3);
        Limbs first = second;
        const std::size_t length = 2 + generator() % 24;
        while (first.size() < length) {
            // first = quotient * first + second, then the two change places.
            Limbs next(first.size() + 1, 0);
            next.back() = multiplyByLimb(std::span<Limb>(next).first(first.size()), first, std::min(randomQuotient(), limbBase - 1));
            addInPlace(next, second);
            removeLeadingZeros(next);
            second = std::exchange(first, std::move(next));
        }
        expectGreatestCommonDivisor(first, second, std::format("{} limbs made from quotients", first.size()));
        Limbs close = first;
        addInPlace(close, Testing::randomLimbs(generator, 1 + generator() % first.size()));
        expectGreatestCommonDivisor(first, close, std::format("two numbers of {} limbs with the same first digits", first.size()));
    }
}

TEST_CASE(greatestCommonDivisorOfWords)
{
    std::mt19937_64 generator(35);
    for (int round = 0; round < 200'000; ++round) {
        const std::uint64_t common = generator() >> (generator() % 64);
        std::uint64_t first = generator() >> (generator() % 64);
        std::uint64_t second = generator() >> (generator() % 64);
        if (generator() % 2 == 0) {
            first *= common;
            second *= common;
        }
        if (wordGreatestCommonDivisor(first, second) != std::gcd(first, second)) {
            Testing::fail(std::format("gcd({}, {})", first, second));
        }
    }
    for (const std::uint64_t word : {std::uint64_t{0}, std::uint64_t{1}, std::uint64_t{1} << 63, ~std::uint64_t{0}}) {
        Testing::expectEqual(wordGreatestCommonDivisor(word, 0), word);
        Testing::expectEqual(wordGreatestCommonDivisor(0, word), word);
        Testing::expectEqual(wordGreatestCommonDivisor(word, word), word);
    }
}

TEST_CASE(greatestCommonDivisorEdgeCases)
{
    Testing::expectTrue(greatestCommonDivisor(Limbs{}, Limbs{}).empty(), "gcd(0, 0) = 0");
    Testing::expectEqual(greatestCommonDivisor(Limbs{}, Limbs{5, 7, 9}), (Limbs{5, 7, 9}));
    Testing::expectEqual(greatestCommonDivisor(Limbs{5, 7, 9, 0}, Limbs{}), (Limbs{5, 7, 9}));
    Testing::expectEqual(greatestCommonDivisor(Limbs{0, 0, 0, 1}, Limbs{0, 0, 1}), (Limbs{0, 0, 1}));
    const Limbs nines(30, limbBase - 1);
    const Limbs ninesShort(10, limbBase - 1);
    Testing::expectEqual(greatestCommonDivisor(nines, ninesShort), ninesShort);
}

TEST_CASE(halfGreatestCommonDivisorAgreesWithAnyThresholds)
{
    const GreatestCommonDivisorThresholds measured = greatestCommonDivisorThresholds();
    std::mt19937_64 generator(32);
    for (const GreatestCommonDivisorThresholds thresholds : {GreatestCommonDivisorThresholds{8, 8}, GreatestCommonDivisorThresholds{8, 1u << 30}, GreatestCommonDivisorThresholds{20, 12}, GreatestCommonDivisorThresholds{50, 9}}) {
        setGreatestCommonDivisorThresholds(thresholds);
        for (std::size_t commonLength : {0u, 1u, 7u, 60u}) {
            for (std::size_t firstLength : {9u, 16u, 33u, 100u, 257u, 600u}) {
                for (std::size_t secondLength : {8u, 15u, 32u, 99u, 255u, 590u}) {
                    const Limbs common = commonLength == 0 ? Limbs{1} : Testing::randomLimbs(generator, commonLength);
                    const Limbs first = multiplyLimbs(common, Testing::patternedLimbs(generator, Testing::allLimbPatterns[generator() % std::size(Testing::allLimbPatterns)], firstLength));
                    const Limbs second = multiplyLimbs(common, Testing::patternedLimbs(generator, Testing::allLimbPatterns[generator() % std::size(Testing::allLimbPatterns)], secondLength));
                    const Limbs expected = greatestCommonDivisorByLehmer(first, second);
                    if (greatestCommonDivisor(first, second) != expected || greatestCommonDivisor(second, first) != expected) {
                        setGreatestCommonDivisorThresholds(measured);
                        Testing::fail(std::format("the half gcd is wrong for {} and {} limbs sharing {} with thresholds {} {}", first.size(), second.size(), commonLength, thresholds.halfReduction, thresholds.recursiveHalfReduction));
                    }
                }
            }
        }
    }
    setGreatestCommonDivisorThresholds(measured);
}

TEST_CASE(halfGreatestCommonDivisorOfLargeOperands)
{
    std::mt19937_64 generator(33);
    for (const auto& [firstLength, secondLength, commonLength] : {std::tuple{6000u, 6000u, 0u}, std::tuple{9000u, 8990u, 1500u}, std::tuple{4000u, 2500u, 3u}}) {
        const Limbs common = commonLength == 0 ? Limbs{1} : Testing::randomLimbs(generator, commonLength);
        const Limbs first = multiplyLimbs(common, Testing::randomLimbs(generator, firstLength));
        const Limbs second = multiplyLimbs(common, Testing::randomLimbs(generator, secondLength));
        const Limbs actual = greatestCommonDivisor(first, second);
        Testing::expectEqual(actual, greatestCommonDivisorByLehmer(first, second));
        if (!divides(common, actual)) {
            Testing::fail(std::format("the gcd of {} and {} limbs misses their common factor", first.size(), second.size()));
        }
    }
}
