#include "NewType/ColumnDivision.hpp"
#include "NewType/Division.hpp"
#include "NewType/Multiplication.hpp"
#include "NewType/NewtonMethod.hpp"

#include "tools/LimbText.hpp"
#include "tools/TestData.hpp"
#include "tools/Testing.hpp"

#include <algorithm>
#include <format>
#include <random>

using namespace NewType::Internal;

namespace {

using Divider = void (*)(Limbs&, Limbs&, std::span<const Limb>, std::span<const Limb>);

struct NamedDivider {
    const char* name;
    Divider divide;
};

constexpr NamedDivider dividers[] = {
    {"divideLimbs", divideLimbs},
    {"divideSchoolbook", divideSchoolbook},
    {"divideByNewton", divideByNewton},
};

// dividend == quotient * divisor + remainder and remainder < divisor, checked with the multiplication.
bool isDivisionOf(const Limbs& quotient, const Limbs& remainder, std::span<const Limb> dividend, std::span<const Limb> divisor)
{
    if (compareLimbs(remainder, divisor) >= 0 || (!quotient.empty() && quotient.back() == 0) || (!remainder.empty() && remainder.back() == 0)) {
        return false;
    }
    Limbs rebuilt = multiplyLimbs(quotient, divisor);
    rebuilt.resize(std::max(rebuilt.size(), remainder.size()) + 1, 0);
    [[maybe_unused]] const Limb carry = addLimbs(rebuilt, rebuilt, remainder);
    return compareLimbs(rebuilt, dividend) == 0;
}

void expectEveryDividerWorks(std::span<const Limb> dividend, std::span<const Limb> divisor, std::string_view context)
{
    Limbs expectedQuotient;
    Limbs expectedRemainder;
    divideSchoolbook(expectedQuotient, expectedRemainder, dividend, divisor);
    if (!isDivisionOf(expectedQuotient, expectedRemainder, dividend, divisor)) {
        Testing::fail(std::format("divideSchoolbook is wrong for {}", context));
    }
    for (const NamedDivider& divider : dividers) {
        Limbs quotient;
        Limbs remainder;
        divider.divide(quotient, remainder, dividend, divisor);
        if (quotient != expectedQuotient || remainder != expectedRemainder) {
            Testing::fail(std::format("{} differs from the schoolbook division for {}", divider.name, context));
        }
    }
}

}

TEST_CASE(divisionMatchesPythonForEveryAlgorithm)
{
    Testing::MismatchReport report;
    for (const Testing::DataLine& line : Testing::readTestData("LimbOperations.txt")) {
        if (line.fields[0] != "DIV") {
            continue;
        }
        const Limbs dividend = Testing::limbsFromText(line.fields[1]);
        const Limbs divisor = Testing::limbsFromText(line.fields[2]);
        for (const NamedDivider& divider : dividers) {
            Limbs quotient;
            Limbs remainder;
            divider.divide(quotient, remainder, dividend, divisor);
            const std::string actual = Testing::textFromLimbs(quotient) + " " + Testing::textFromLimbs(remainder);
            const std::string expected = line.fields[3] + " " + line.fields[4];
            if (actual != expected) {
                report.record(line, std::string(divider.name) + " " + actual, expected);
            }
        }
    }
    report.expectNone();
}

TEST_CASE(divisionAlgorithmsAgreeOnAllShapes)
{
    std::mt19937_64 generator(21);
    const std::size_t divisorLengths[] = {1, 2, 3, 4, 7, 16, 31, 47, 48, 49, 64, 95, 96, 97, 150, 300, 513};
    for (std::size_t divisorLength : divisorLengths) {
        for (std::size_t quotientLength : {1u, 2u, 3u, 20u, 47u, 48u, 49u, 100u, 400u}) {
            const auto pattern = Testing::allLimbPatterns[generator() % std::size(Testing::allLimbPatterns)];
            const Limbs divisor = Testing::patternedLimbs(generator, pattern, divisorLength);
            Limbs dividend = Testing::patternedLimbs(generator, Testing::allLimbPatterns[generator() % std::size(Testing::allLimbPatterns)], divisorLength + quotientLength - 1);
            expectEveryDividerWorks(dividend, divisor, std::format("{} limbs / {} limbs", dividend.size(), divisor.size()));
        }
    }
}

TEST_CASE(divisionAlgorithmsAgreeWithAnyThresholds)
{
    const NewtonThresholds measured = newtonThresholds();
    const MultiplicationThresholds measuredProducts = multiplicationThresholds();
    std::mt19937_64 generator(22);
    for (const NewtonThresholds thresholds : {NewtonThresholds{2, 2, 2, 2}, NewtonThresholds{6, 9, 6, 6}, NewtonThresholds{20, 1u << 30, 20, 9}, NewtonThresholds{1u << 30, 4, 30, 17}}) {
        setNewtonThresholds(thresholds);
        setMultiplicationThresholds({{4, 30}, {4, 30}});
        for (std::size_t divisorLength : {2u, 3u, 5u, 8u, 13u, 40u, 77u, 160u}) {
            for (std::size_t quotientLength : {1u, 2u, 7u, 33u, 90u, 250u}) {
                const Limbs divisor = Testing::patternedLimbs(generator, Testing::allLimbPatterns[generator() % std::size(Testing::allLimbPatterns)], divisorLength);
                const Limbs dividend = Testing::randomLimbs(generator, divisorLength + quotientLength);
                Limbs quotient;
                Limbs remainder;
                for (const NamedDivider& divider : dividers) {
                    divider.divide(quotient, remainder, dividend, divisor);
                    if (!isDivisionOf(quotient, remainder, dividend, divisor)) {
                        setNewtonThresholds(measured);
                        setMultiplicationThresholds(measuredProducts);
                        Testing::fail(std::format("{} is wrong for {} / {} limbs with thresholds {} {}", divider.name, dividend.size(), divisor.size(), thresholds.division, thresholds.quotient));
                    }
                }
            }
        }
    }
    setNewtonThresholds(measured);
    setMultiplicationThresholds(measuredProducts);
}

TEST_CASE(divisionEstimatesSurviveAdversarialDivisors)
{
    std::mt19937_64 generator(23);
    // Divisors whose top limbs make the quotient estimates go wrong: just above half the base, all nines, a top
    // limb followed by zeros, and remainders just below the divisor.
    for (std::size_t divisorLength : {2u, 3u, 9u, 60u, 200u}) {
        for (int shape = 0; shape < 6; ++shape) {
            Limbs divisor(divisorLength, 0);
            switch (shape) {
            case 0:
                divisor.back() = limbBase / 2;
                break;
            case 1:
                std::fill(divisor.begin(), divisor.end(), limbBase - 1);
                break;
            case 2:
                divisor.back() = 1;
                break;
            case 3:
                divisor.back() = limbBase / 2 - 1;
                divisor[divisorLength - 2] = limbBase - 1;
                break;
            case 4:
                divisor = Testing::randomLimbs(generator, divisorLength);
                divisor.back() = 1;
                divisor[0] = 1;
                break;
            default:
                divisor = Testing::patternedLimbs(generator, Testing::LimbPattern::HalfBase, divisorLength);
                break;
            }
            for (std::size_t quotientLength : {1u, 2u, 50u, 130u}) {
                const Limbs quotient = Testing::patternedLimbs(generator, Testing::allLimbPatterns[generator() % std::size(Testing::allLimbPatterns)], quotientLength);
                Limbs dividend = multiplyLimbs(quotient, divisor);
                Limbs remainder = divisor;
                [[maybe_unused]] const Limb borrow = subtractLimb(remainder, remainder, 1);
                removeLeadingZeros(remainder);
                dividend.resize(std::max(dividend.size(), remainder.size()) + 1, 0);
                [[maybe_unused]] const Limb carry = addLimbs(dividend, dividend, remainder);
                removeLeadingZeros(dividend);
                expectEveryDividerWorks(dividend, divisor, std::format("shape {} with {} limbs and a quotient of {} limbs", shape, divisorLength, quotientLength));
            }
        }
    }
}

TEST_CASE(largeDivisionsRebuildTheirDividend)
{
    std::mt19937_64 generator(24);
    for (const auto& [dividendLength, divisorLength] : {std::pair{20000u, 9000u}, std::pair{60000u, 30000u}, std::pair{40000u, 700u}, std::pair{50000u, 45000u}, std::pair{30000u, 29990u}}) {
        const Limbs dividend = Testing::randomLimbs(generator, dividendLength);
        const Limbs divisor = Testing::randomLimbs(generator, divisorLength);
        for (const NamedDivider& divider : {dividers[0], dividers[2]}) {
            Limbs quotient;
            Limbs remainder;
            divider.divide(quotient, remainder, dividend, divisor);
            if (!isDivisionOf(quotient, remainder, dividend, divisor)) {
                Testing::fail(std::format("{} is wrong for {} / {} limbs", divider.name, dividendLength, divisorLength));
            }
        }
    }
}

TEST_CASE(shortDivisionsAgreeWithTheOthers)
{
    std::mt19937_64 generator(26);
    // Limbs on which the estimates of the quotient are wrong more often than on random ones.
    const auto roughLimb = [&] {
        const Limb limbs[] = {0, 1, limbBase / 2 - 1, limbBase / 2, limbBase - 2, limbBase - 1};
        return generator() % 3 == 0 ? limbs[generator() % std::size(limbs)] : generator() % limbBase;
    };
    for (int round = 0; round < 20'000; ++round) {
        Limbs divisor(1 + generator() % 32);
        std::ranges::generate(divisor, roughLimb);
        divisor.back() += divisor.back() == 0;
        Limbs dividend(divisor.size() + 1 + generator() % 12);
        std::ranges::generate(dividend, roughLimb);
        dividend.back() += dividend.back() == 0;
        Limbs expectedQuotient;
        Limbs expectedRemainder;
        divideByNewton(expectedQuotient, expectedRemainder, dividend, divisor);
        Limbs quotient(dividend.size() - divisor.size() + 1);
        const bool isExact = quotientOfLimbs(quotient, dividend, divisor);
        if (compareLimbs(quotient, expectedQuotient) != 0 || isExact != expectedRemainder.empty()) {
            Testing::fail(std::format("the quotient alone is wrong, {} / {} limbs", dividend.size(), divisor.size()));
        }
        divideShort(quotient, dividend, divisor);
        const std::span<const Limb> remainder = std::span<const Limb>(dividend).first(divisor.size());
        if (compareLimbs(quotient, expectedQuotient) != 0 || compareLimbs(remainder, expectedRemainder) != 0) {
            Testing::fail(std::format("a short division is wrong, {} / {} limbs", dividend.size(), divisor.size()));
        }
    }
}

// The quotient alone reads fewer digits when it is much shorter than the divisor, and the one next to it, which the functions
// use, is a unit off at most.
TEST_CASE(quotientsByColumnsHaveAnyShape)
{
    std::mt19937_64 generator(28);
    const auto roughLimb = [&] {
        const Limb limbs[] = {0, 1, limbBase / 2 - 1, limbBase / 2, limbBase - 2, limbBase - 1};
        return generator() % 4 == 0 ? limbs[generator() % std::size(limbs)] : generator() % limbBase;
    };
    const auto roughLimbs = [&](std::size_t length) {
        Limbs limbs(length);
        std::ranges::generate(limbs, roughLimb);
        if (generator() % 3 == 0) {
            limbs.back() = 1 + generator() % 5;
        }
        limbs.back() += limbs.back() == 0;
        return limbs;
    };
    for (int round = 0; round < 4'000; ++round) {
        const Limbs divisor = roughLimbs(2 + generator() % (generator() % 4 == 0 ? 200 : 40));
        const std::size_t quotientLength = 1 + generator() % (generator() % 4 == 0 ? 200 : 40);
        Limbs dividend = roughLimbs(divisor.size() + quotientLength - 1);
        const bool isMultiple = generator() % 4 == 0;
        if (isMultiple) {
            dividend = multiplyLimbs(divisor, roughLimbs(quotientLength));
            if (generator() % 2 == 0) {
                subtractInPlace(dividend, Limbs{1});
            }
        }
        Limbs expectedQuotient;
        Limbs expectedRemainder;
        divideByNewton(expectedQuotient, expectedRemainder, dividend, divisor);
        Limbs quotient(dividend.size() - divisor.size() + 1);
        const bool isExact = quotientByColumns(quotient, dividend, divisor);
        if (compareLimbs(quotient, expectedQuotient) != 0 || isExact != expectedRemainder.empty()) {
            Testing::fail(std::format("the quotient of {} / {} limbs is wrong", dividend.size(), divisor.size()));
        }
        nearbyQuotientByColumns(quotient, dividend, divisor);
        removeLeadingZeros(quotient);
        Limbs next = expectedQuotient;
        addInPlace(next, Limbs{1});
        if (quotient != expectedQuotient && (isExact || quotient != next)) {
            Testing::fail(std::format("the quotient next to {} / {} limbs is too far", dividend.size(), divisor.size()));
        }
        if (isExact) {
            exactQuotientOfLimbs(std::span<Limb>(quotient = Limbs(dividend.size() - divisor.size() + 1)), dividend, divisor);
            Testing::expectTrue(compareLimbs(quotient, expectedQuotient) == 0, "an exact quotient");
        }
    }
}

namespace {

// root^2 <= square < (root + 1)^2, and whether nothing remains.
bool isSquareRootOf(std::span<const Limb> root, bool isExact, std::span<const Limb> square)
{
    const Limbs below = multiplyLimbs(root, root);
    Limbs next(root.begin(), root.end());
    addInPlace(next, Limbs{1});
    return compareLimbs(below, square) <= 0 && compareLimbs(multiplyLimbs(next, next), square) > 0 && isExact == (compareLimbs(below, square) == 0);
}

}

TEST_CASE(squareRootsAreTheIntegersBelow)
{
    const NewtonThresholds measured = newtonThresholds();
    std::mt19937_64 generator(27);
    const auto expectRoots = [&](const Limbs& square, std::string_view context) {
        Limbs root(square.size() / 2);
        bool isExact = squareRootByColumns(root, square);
        bool isRight = isSquareRootOf(root, isExact, square);
        if (root.size() >= 6) {
            isExact = squareRootByNewton(root, square);
            isRight = isRight && isSquareRootOf(root, isExact, square);
        }
        if (!isRight) {
            setNewtonThresholds(measured);
            Testing::fail(std::format("the square root of {} limbs is wrong for {}", square.size(), context));
        }
    };
    for (const std::size_t reciprocal : {measured.reciprocal, std::size_t{2}, std::size_t{9}}) {
        setNewtonThresholds({measured.division, measured.quotient, measured.squareRoot, reciprocal});
        for (std::size_t length : {1u, 2u, 3u, 6u, 7u, 8u, 13u, 40u, 77u, 160u, 301u}) {
            for (Testing::LimbPattern pattern : Testing::allLimbPatterns) {
                Limbs square = Testing::patternedLimbs(generator, pattern, 2 * length);
                expectRoots(square, "any number");
                square.back() = 0;
                square[2 * length - 2] = 1 + generator() % 9;
                expectRoots(square, "a small top limb");
                // A perfect square, its neighbours, and the largest number with the same root.
                const Limbs root = Testing::patternedLimbs(generator, pattern, length);
                Limbs perfect = multiplyLimbs(root, root);
                Limbs largest = perfect;
                addInPlace(largest, root);
                addInPlace(largest, root);
                Limbs above = perfect;
                addInPlace(above, Limbs{1});
                Limbs below = perfect;
                subtractInPlace(below, Limbs{1});
                for (Limbs* number : {&perfect, &above, &largest, &below}) {
                    number->resize(2 * length, 0);
                    if ((*number)[2 * length - 1] != 0 || (*number)[2 * length - 2] != 0) {
                        expectRoots(*number, "a square or its neighbours");
                    }
                }
            }
        }
    }
    setNewtonThresholds(measured);
}

TEST_CASE(divisionResultsMayReplaceTheirOperands)
{
    const NewtonThresholds measured = newtonThresholds();
    std::mt19937_64 generator(25);
    for (const NewtonThresholds thresholds : {measured, NewtonThresholds{8, 8, 8, 5}}) {
        setNewtonThresholds(thresholds);
        for (const auto& [dividendLength, divisorLength] : {std::pair{9u, 3u}, std::pair{60u, 30u}, std::pair{300u, 290u}, std::pair{400u, 100u}}) {
            const Limbs dividend = Testing::randomLimbs(generator, dividendLength);
            const Limbs divisor = Testing::randomLimbs(generator, divisorLength);
            for (const NamedDivider& divider : dividers) {
                Limbs expectedQuotient;
                Limbs expectedRemainder;
                divider.divide(expectedQuotient, expectedRemainder, dividend, divisor);
                Limbs quotient = dividend;
                Limbs remainder = divisor;
                divider.divide(quotient, remainder, quotient, remainder);
                if (quotient != expectedQuotient || remainder != expectedRemainder) {
                    setNewtonThresholds(measured);
                    Testing::fail(std::format("{} fails when its results replace its operands, {} / {} limbs", divider.name, dividendLength, divisorLength));
                }
            }
        }
    }
    setNewtonThresholds(measured);
}
