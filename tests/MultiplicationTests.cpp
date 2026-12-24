#include "NewType/MemoryBudget.hpp"
#include "NewType/Multiplication.hpp"
#include "NewType/NumberTheoreticTransform.hpp"
#include "NewType/ThreadPool.hpp"

#include "tools/LimbText.hpp"
#include "tools/TestData.hpp"
#include "tools/Testing.hpp"

#include <algorithm>
#include <format>
#include <functional>
#include <memory>
#include <random>

using namespace NewType::Internal;

namespace {

using Multiplier = std::function<void(std::span<Limb>, std::span<const Limb>, std::span<const Limb>)>;

struct NamedMultiplier {
    const char* name;
    Multiplier multiply;
};

const NamedMultiplier multipliers[] = {
    {"multiplyLimbs", [](std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right) { multiplyLimbs(product, left, right); }},
    {"multiplySchoolbook", multiplySchoolbook},
    {"multiplyKaratsuba", multiplyKaratsuba},
    {"multiplyByTransform", multiplyByTransform},
};

using Squarer = std::function<void(std::span<Limb>, std::span<const Limb>)>;

struct NamedSquarer {
    const char* name;
    Squarer square;
};

const NamedSquarer squarers[] = {
    {"squareLimbs", [](std::span<Limb> square, std::span<const Limb> value) { squareLimbs(square, value); }},
    {"squareSchoolbook", squareSchoolbook},
    {"squareKaratsuba", squareKaratsuba},
    {"squareByTransform", squareByTransform},
};

Limbs productBy(const Multiplier& multiply, std::span<const Limb> left, std::span<const Limb> right)
{
    Limbs product(left.size() + right.size(), 7);
    multiply(product, left, right);
    return product;
}

Limbs squareBy(const Squarer& square, std::span<const Limb> value)
{
    Limbs result(2 * value.size(), 7);
    square(result, value);
    return result;
}

constexpr std::uint64_t fingerprintPrimes[] = {2305843009213693951u, 18446744073709551557u};

std::uint64_t multiplyModulo(std::uint64_t left, std::uint64_t right, std::uint64_t modulus)
{
    return static_cast<std::uint64_t>(static_cast<Uint128>(left) * right % modulus);
}

}

TEST_CASE(multiplicationMatchesPythonForEveryAlgorithm)
{
    Testing::MismatchReport report;
    for (const Testing::DataLine& line : Testing::readTestData("LimbOperations.txt")) {
        if (line.fields[0] == "MUL") {
            const Limbs left = Testing::limbsFromText(line.fields[1]);
            const Limbs right = Testing::limbsFromText(line.fields[2]);
            for (const NamedMultiplier& multiplier : multipliers) {
                const std::string actual = Testing::textFromLimbs(productBy(multiplier.multiply, left, right));
                if (actual != line.fields[3]) {
                    report.record(line, std::string(multiplier.name) + " " + actual, line.fields[3]);
                }
            }
        } else if (line.fields[0] == "SQR") {
            const Limbs value = Testing::limbsFromText(line.fields[1]);
            for (const NamedSquarer& squarer : squarers) {
                const std::string actual = Testing::textFromLimbs(squareBy(squarer.square, value));
                if (actual != line.fields[2]) {
                    report.record(line, std::string(squarer.name) + " " + actual, line.fields[2]);
                }
            }
        }
    }
    report.expectNone();
}

TEST_CASE(multiplicationAlgorithmsAgreeOnAllShapes)
{
    std::mt19937_64 generator(11);
    const std::size_t lengths[] = {1, 2, 3, 5, 8, 13, 23, 24, 25, 31, 47, 48, 49, 64, 100, 127, 128, 129, 200, 257, 400, 599, 600, 601, 1000, 1500};
    for (std::size_t leftLength : lengths) {
        for (std::size_t rightLength : lengths) {
            if (rightLength > leftLength) {
                continue;
            }
            const auto pattern = Testing::allLimbPatterns[generator() % std::size(Testing::allLimbPatterns)];
            const Limbs left = Testing::patternedLimbs(generator, pattern, leftLength);
            const Limbs right = Testing::patternedLimbs(generator, Testing::LimbPattern::Random, rightLength);
            const Limbs expected = productBy(multiplySchoolbook, left, right);
            for (const NamedMultiplier& multiplier : multipliers) {
                const Limbs actual = productBy(multiplier.multiply, left, right);
                if (actual != expected) {
                    Testing::fail(std::format("{} differs from the schoolbook product for {} x {} limbs", multiplier.name, leftLength, rightLength));
                }
                if (productBy(multiplier.multiply, right, left) != expected) {
                    Testing::fail(std::format("{} is not symmetric for {} x {} limbs", multiplier.name, leftLength, rightLength));
                }
            }
        }
    }
}

TEST_CASE(squaringAlgorithmsAgreeWithMultiplication)
{
    std::mt19937_64 generator(12);
    for (std::size_t length : {1u, 2u, 7u, 23u, 24u, 25u, 60u, 127u, 128u, 129u, 300u, 599u, 600u, 601u, 1200u}) {
        for (Testing::LimbPattern pattern : Testing::allLimbPatterns) {
            const Limbs value = Testing::patternedLimbs(generator, pattern, length);
            const Limbs copy = value;
            const Limbs expected = productBy(multiplySchoolbook, value, copy);
            for (const NamedSquarer& squarer : squarers) {
                if (squareBy(squarer.square, value) != expected) {
                    Testing::fail(std::format("{} differs from the product for {} limbs", squarer.name, length));
                }
            }
            if (productBy(multipliers[0].multiply, value, value) != expected) {
                Testing::fail(std::format("multiplyLimbs with the same operand twice differs for {} limbs", length));
            }
        }
    }
}

// The upper limbs of a product miss what the columns left out would carry, and nothing else.
TEST_CASE(highProductsAreJustBelowTheWholeOnes)
{
    std::mt19937_64 generator(41);
    const auto roughLimb = [&] { return generator() % 3 == 0 ? limbBase - 1 - generator() % 2 : generator() % limbBase; };
    for (std::size_t length = 3; length <= longestColumn; length += length < 40 ? 1 : 27) {
        for (int round = 0; round < 40; ++round) {
            Limbs left(length);
            Limbs right(length);
            std::ranges::generate(left, roughLimb);
            std::ranges::generate(right, roughLimb);
            const auto check = [&](const Limbs& high, const Limbs& whole, const char* name) {
                // Without the lowest limb of the high part, which only gives its carry.
                const std::span<const Limb> computed = std::span<const Limb>(high).subspan(1);
                const std::span<const Limb> expected = std::span<const Limb>(whole).subspan(length - 1);
                Limbs missing(expected.begin(), expected.end());
                const Limb borrow = subtractLimbs(missing, missing, computed);
                if (computed.size() != expected.size() || borrow != 0 || significantLength(missing) > 1 || missing[0] > length) {
                    Testing::fail(std::format("the upper limbs of a {} of {} limbs are wrong", name, length));
                }
            };
            Limbs high(length + 2);
            Limbs whole(2 * length);
            multiplyHigh(high.data(), left.data(), right.data(), length);
            multiplySchoolbook(whole, left, right);
            check(high, whole, "product");
            squareHigh(high.data(), left.data(), length);
            squareSchoolbook(whole, left);
            check(high, whole, "square");
        }
    }
}

TEST_CASE(multiplicationKeepsLeadingZerosInPlace)
{
    const Limbs left = {5, 0, 0};
    const Limbs right = {3, 0};
    Limbs product(5, 9);
    multiplyLimbs(product, left, right);
    Testing::expectEqual(product, (Limbs{15, 0, 0, 0, 0}));
    Testing::expectEqual(multiplyLimbs(left, right), (Limbs{15}));
    Testing::expectTrue(multiplyLimbs(Limbs{0, 0}, right).empty(), "zero times a number is empty");
}

TEST_CASE(largeProductsKeepTheirFingerprints)
{
    std::mt19937_64 generator(13);
    const std::pair<std::size_t, std::size_t> shapes[] = {{5000, 5000}, {30000, 4000}, {100000, 100000}, {250000, 3}, {400000, 120000}};
    for (const auto& [leftLength, rightLength] : shapes) {
        const Limbs left = Testing::randomLimbs(generator, leftLength);
        const Limbs right = Testing::patternedLimbs(generator, Testing::LimbPattern::AllNines, rightLength);
        const Limbs product = productBy(multipliers[0].multiply, left, right);
        for (std::uint64_t prime : fingerprintPrimes) {
            const std::uint64_t expected = multiplyModulo(remainderByWord(left, prime), remainderByWord(right, prime), prime);
            Testing::expectEqual(remainderByWord(product, prime), expected);
        }
        const Limbs square = squareBy(squarers[0].square, left);
        for (std::uint64_t prime : fingerprintPrimes) {
            const std::uint64_t leftFingerprint = remainderByWord(left, prime);
            Testing::expectEqual(remainderByWord(square, prime), multiplyModulo(leftFingerprint, leftFingerprint, prime));
        }
    }
}

TEST_CASE(transformHandlesTheLargestCoefficients)
{
    // Limbs of 10^18 - 1 make every convolution coefficient as large as it can be.
    for (std::size_t length : {1u, 2u, 3u, 100u, 4096u, 70000u}) {
        const Limbs nines(length, limbBase - 1);
        Limbs square(2 * length);
        squareByTransform(square, nines);
        // (10^(18 n) - 1)^2 = 10^(36 n) - 2 10^(18 n) + 1: 0...01, then 99...98, as limbs.
        Limbs expected(2 * length, 0);
        expected[0] = 1;
        for (std::size_t index = length; index < 2 * length; ++index) {
            expected[index] = limbBase - 1;
        }
        expected[length] = limbBase - 2;
        Testing::expectEqual(square, expected);
    }
}

namespace {

class CountingBackend final : public LargeMultiplicationBackend {
public:
    CountingBackend(std::size_t minimumLength, bool accepts)
        : minimumLength(minimumLength)
        , accepts(accepts)
    {
    }

    std::size_t minimumShorterOperandLength() const noexcept override { return minimumLength; }

    bool tryMultiply(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right) noexcept override
    {
        ++requests;
        if (!accepts) {
            return false;
        }
        multiplySchoolbook(product, left, right);
        ++acceptances;
        return true;
    }

    int requests = 0;
    int acceptances = 0;

private:
    std::size_t minimumLength;
    bool accepts;
};

struct BackendRemoval {
    ~BackendRemoval() { setLargeMultiplicationBackend(nullptr); }
};

}

TEST_CASE(externalEngineGetsOnlyLargeProductsAndTheProcessorTakesOverWhenItDeclines)
{
    const BackendRemoval removal;
    std::mt19937_64 generator(15);
    const Limbs shortLeft = Testing::randomLimbs(generator, 700), shortRight = Testing::randomLimbs(generator, 650);
    const Limbs longLeft = Testing::randomLimbs(generator, 1500), longRight = Testing::randomLimbs(generator, 1200);
    const Limbs expectedShort = productBy(multiplySchoolbook, shortLeft, shortRight);
    const Limbs expectedLong = productBy(multiplySchoolbook, longLeft, longRight);
    const Limbs expectedSquare = squareBy(squareSchoolbook, longLeft);

    const auto accepting = std::make_shared<CountingBackend>(1000, true);
    setLargeMultiplicationBackend(accepting);
    Testing::expectEqual(productBy(multipliers[0].multiply, shortLeft, shortRight), expectedShort);
    Testing::expectEqual(accepting->requests, 0);
    Testing::expectEqual(productBy(multipliers[0].multiply, longLeft, longRight), expectedLong);
    Testing::expectEqual(squareBy(squarers[0].square, longLeft), expectedSquare);
    Testing::expectEqual(accepting->acceptances, 2);

    const auto declining = std::make_shared<CountingBackend>(1000, false);
    setLargeMultiplicationBackend(declining);
    Testing::expectEqual(productBy(multipliers[0].multiply, longLeft, longRight), expectedLong);
    Testing::expectEqual(declining->requests, 1);

    setLargeMultiplicationBackend(nullptr);
    Testing::expectEqual(productBy(multipliers[0].multiply, longLeft, longRight), expectedLong);
    Testing::expectEqual(declining->requests, 1);
}

TEST_CASE(transformGivesTheSameProductOnOneThread)
{
    std::mt19937_64 generator(16);
    const Limbs left = Testing::randomLimbs(generator, 40000), right = Testing::randomLimbs(generator, 30000);
    const Limbs inParallel = productBy(multiplyByTransform, left, right);
    limitParallelism(1);
    const Limbs onOneThread = productBy(multiplyByTransform, left, right);
    limitParallelism(0);
    Testing::expectEqual(onOneThread, inParallel);
}

TEST_CASE(transformsGiveTheSameProductsOnAnyRegisters)
{
    std::mt19937_64 generator(17);
    for (const auto& [leftLength, rightLength] : {std::pair{1u, 1u}, std::pair{2u, 1u}, std::pair{2u, 2u}, std::pair{3u, 2u}, std::pair{4u, 4u}, std::pair{7u, 5u}, std::pair{8u, 8u}, std::pair{100u, 61u}, std::pair{1000u, 999u}, std::pair{4097u, 3000u}, std::pair{50000u, 41000u}}) {
        const Limbs left = Testing::patternedLimbs(generator, Testing::allLimbPatterns[generator() % std::size(Testing::allLimbPatterns)], leftLength);
        const Limbs right = Testing::randomLimbs(generator, rightLength);
        const Limbs product = productBy(multiplyByTransform, left, right);
        const Limbs square = squareBy(squareByTransform, left);
        for (const VectorRegisters registers : {VectorRegisters::None, VectorRegisters::Bits128}) {
            limitVectorRegisters(registers);
            const Limbs otherProduct = productBy(multiplyByTransform, left, right);
            const Limbs otherSquare = squareBy(squareByTransform, left);
            limitVectorRegisters(VectorRegisters::Bits256);
            Testing::expectEqual(otherProduct, product);
            Testing::expectEqual(otherSquare, square);
        }
        if (leftLength <= 1000) {
            Testing::expectEqual(product, productBy(multiplySchoolbook, left, right));
        }
    }
}

TEST_CASE(productsTakeTheRoomThatTheyNeed)
{
    const MultiplicationThresholds measured = multiplicationThresholds();
    const std::uint64_t previousBudget = NewType::memoryBudget();
    std::mt19937_64 generator(77);
    // Without the transforms, whose buffers do not depend on the thresholds. In halves that are cut again and again, down to
    // a few limbs or not.
    for (const AlgorithmThresholds& thresholds : {AlgorithmThresholds{2, 1u << 30}, AlgorithmThresholds{40, 1u << 30}}) {
        setMultiplicationThresholds({thresholds, thresholds});
        for (const auto& [leftLength, rightLength] : {std::pair<std::size_t, std::size_t>{3000, 3000}, {3000, 2100}, {3000, 1400}, {30'000, 300}, {30'000, 3}}) {
            const Limbs left = Testing::randomLimbs(generator, leftLength);
            const Limbs right = Testing::randomLimbs(generator, rightLength);
            Limbs product(leftLength + rightLength);
            Limbs square(2 * rightLength);
            // Nothing that depends on the longer operand when the other one is far shorter; the sizes of the blocks are
            // rounded up by an eighth at most.
            const std::size_t mostLimbs = (2 * rightLength <= leftLength ? 6 * rightLength : 4 * leftLength) + 300;
            NewType::setMemoryBudget(NewType::memoryInUse() + mostLimbs * sizeof(Limb) * 9 / 8);
            try {
                multiplyLimbs(product, left, right);
                squareLimbs(square, right);
            } catch (const NewType::MemoryBudgetExceeded& error) {
                setMultiplicationThresholds(measured);
                NewType::setMemoryBudget(previousBudget);
                Testing::fail(std::format("{} x {} limbs: {}", leftLength, rightLength, error.what()));
            }
            NewType::setMemoryBudget(previousBudget);
            Testing::expectTrue(product == productBy(multiplySchoolbook, left, right), "the product");
            Testing::expectTrue(square == productBy(multiplySchoolbook, right, Limbs(right)), "the square");
        }
    }
    setMultiplicationThresholds(measured);
}

TEST_CASE(multiplicationAlgorithmsAgreeWithAnyThresholds)
{
    const MultiplicationThresholds measured = multiplicationThresholds();
    const AlgorithmThresholds variants[] = {{2, 1u << 30}, {5, 1u << 30}, {1u << 30, 1u << 30}, {1u << 30, 2}, {8, 50}};
    std::mt19937_64 generator(14);
    for (const AlgorithmThresholds& thresholds : variants) {
        setMultiplicationThresholds({thresholds, thresholds});
        for (std::size_t leftLength : {2u, 3u, 9u, 40u, 77u, 300u, 1000u}) {
            for (std::size_t rightLength : {2u, 3u, 5u, 39u, 40u, 160u, 701u, 1000u}) {
                if (rightLength > leftLength) {
                    continue;
                }
                const Limbs left = Testing::patternedLimbs(generator, Testing::allLimbPatterns[generator() % std::size(Testing::allLimbPatterns)], leftLength);
                const Limbs right = Testing::randomLimbs(generator, rightLength);
                const Limbs expected = productBy(multiplySchoolbook, left, right);
                for (const NamedMultiplier& multiplier : multipliers) {
                    if (productBy(multiplier.multiply, left, right) != expected) {
                        setMultiplicationThresholds(measured);
                        Testing::fail(std::format("{} differs for {} x {} limbs with thresholds {} {}", multiplier.name, leftLength, rightLength, thresholds.karatsuba, thresholds.transform));
                    }
                }
                const Limbs squareExpected = productBy(multiplySchoolbook, left, Limbs(left));
                for (const NamedSquarer& squarer : squarers) {
                    if (squareBy(squarer.square, left) != squareExpected) {
                        setMultiplicationThresholds(measured);
                        Testing::fail(std::format("{} differs for {} limbs with thresholds {} {}", squarer.name, leftLength, thresholds.karatsuba, thresholds.transform));
                    }
                }
            }
        }
    }
    setMultiplicationThresholds(measured);
}
