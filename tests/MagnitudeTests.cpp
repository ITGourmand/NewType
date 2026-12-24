#include "NewType/Magnitude.hpp"

#include "tools/Testing.hpp"

#include <algorithm>
#include <format>
#include <numeric>
#include <random>
#include <vector>

using namespace NewType::Internal;

namespace {

using DenseLimbs = std::vector<Limb>;

constexpr Limb nines = limbBase - 1;

// The invariants every magnitude keeps.
bool isCanonical(const Magnitude& magnitude)
{
    if (magnitude.isZero()) {
        return magnitude.segments().empty() && magnitude.inlineLimbs().empty();
    }
    const std::int64_t span = magnitude.highestPosition() - magnitude.lowestPosition() + 1;
    if (magnitude.limbAt(magnitude.lowestPosition()) == 0 || magnitude.limbAt(magnitude.highestPosition()) == 0) {
        return false;
    }
    if (magnitude.isInline()) {
        return span <= static_cast<std::int64_t>(Magnitude::inlineCapacity) && static_cast<std::int64_t>(magnitude.inlineLimbs().size()) == span;
    }
    if (span <= static_cast<std::int64_t>(Magnitude::inlineCapacity)) {
        return false;
    }
    std::int64_t end = magnitude.lowestPosition();
    for (const Segment& segment : magnitude.segments()) {
        if (segment.length == 0 || segment.position < end || (segment.shape == SegmentShape::Repeated && segment.repeatedLimb == 0)) {
            return false;
        }
        if (segment.shape != SegmentShape::Repeated && !segment.limbs) {
            return false;
        }
        end = segment.end();
    }
    return true;
}

// A magnitude built from random pieces of every shape, with its limbs on [lowest, lowest + dense.size()).
struct Sample {
    Magnitude magnitude;
    std::int64_t lowest = 0;
    DenseLimbs dense;
};

Sample randomSample(std::mt19937_64& generator, std::int64_t lowest, std::size_t window)
{
    Sample sample{{}, lowest, DenseLimbs(window, 0)};
    const Limb palette[] = {1, nines, nines, limbBase / 2, 7, nines, 0};
    const auto randomLimb = [&] { return generator() % 4 == 0 ? generator() % limbBase : palette[generator() % std::size(palette)]; };
    Magnitude::Builder builder;
    std::size_t position = generator() % 6;
    while (position < window) {
        const std::size_t kind = generator() % 10;
        const std::size_t length = std::min<std::size_t>(window - position, kind < 4 ? 1 + generator() % 3 : (kind < 8 ? 1 + generator() % 40 : 1 + generator() % 400));
        const std::int64_t at = lowest + static_cast<std::int64_t>(position);
        switch (generator() % 4) {
        case 0: {
            DenseLimbs limbs(length);
            for (Limb& limb : limbs) {
                limb = randomLimb();
            }
            builder.appendLimbs(at, limbs);
            std::copy(limbs.begin(), limbs.end(), sample.dense.begin() + static_cast<std::ptrdiff_t>(position));
            break;
        }
        case 1: {
            const Limb limb = randomLimb();
            builder.appendRepeated(at, length, limb);
            std::fill_n(sample.dense.begin() + static_cast<std::ptrdiff_t>(position), length, limb);
            break;
        }
        case 2: {
            const std::size_t period = 1 + generator() % 5;
            LimbBlock* const block = LimbBlock::create(period);
            block->resize(period);
            for (std::size_t index = 0; index < period; ++index) {
                block->data()[index] = randomLimb();
            }
            const std::uint64_t phase = generator() % period;
            for (std::size_t index = 0; index < length; ++index) {
                sample.dense[position + index] = block->data()[(phase + index) % period];
            }
            builder.appendPeriodic(at, length, SharedLimbs(block), phase);
            break;
        }
        default: {
            // A range shared with another magnitude.
            const std::size_t sourceLength = length + generator() % 20;
            DenseLimbs limbs(sourceLength);
            for (Limb& limb : limbs) {
                limb = randomLimb();
            }
            limbs.front() = limbs.back() = 3;
            Magnitude::Builder sourceBuilder;
            sourceBuilder.appendLimbs(0, limbs);
            const Magnitude source = sourceBuilder.finish();
            if (source.isInline()) {
                builder.appendLimbs(at, std::span<const Limb>(limbs).first(length));
                std::copy_n(limbs.begin(), length, sample.dense.begin() + static_cast<std::ptrdiff_t>(position));
            } else {
                const std::size_t offset = generator() % (sourceLength - length + 1);
                const Segment& segment = source.segments().front();
                Segment moved = segment;
                moved.position = at - static_cast<std::int64_t>(offset);
                builder.appendFrom(moved, at, length);
                std::copy_n(limbs.begin() + static_cast<std::ptrdiff_t>(offset), length, sample.dense.begin() + static_cast<std::ptrdiff_t>(position));
            }
            break;
        }
        }
        position += length + (generator() % 3 == 0 ? generator() % (generator() % 4 == 0 ? 300 : 6) : 0);
    }
    sample.magnitude = builder.finish();
    if (sample.magnitude.isZero()) {
        sample.dense.front() = 1;
        sample.magnitude = Magnitude::fromFewLimbs(lowest, std::span<const Limb>(sample.dense).first(1));
    }
    return sample;
}

// The limbs of a magnitude on [lowest, lowest + count).
DenseLimbs denseOf(const Magnitude& magnitude, std::int64_t lowest, std::size_t count)
{
    DenseLimbs limbs(count);
    for (std::size_t index = 0; index < count; ++index) {
        limbs[index] = magnitude.limbAt(lowest + static_cast<std::int64_t>(index));
    }
    return limbs;
}

DenseLimbs trimmed(DenseLimbs limbs)
{
    while (!limbs.empty() && limbs.back() == 0) {
        limbs.pop_back();
    }
    return limbs;
}

// Oracles in base 10^18, independent of the kernels; operands trimmed.

int compareDense(const DenseLimbs& left, const DenseLimbs& right)
{
    if (left.size() != right.size()) {
        return left.size() < right.size() ? -1 : 1;
    }
    for (std::size_t index = left.size(); index-- > 0;) {
        if (left[index] != right[index]) {
            return left[index] < right[index] ? -1 : 1;
        }
    }
    return 0;
}

DenseLimbs addDense(const DenseLimbs& left, const DenseLimbs& right)
{
    DenseLimbs sum(std::max(left.size(), right.size()) + 1, 0);
    Limb carry = 0;
    for (std::size_t index = 0; index < sum.size(); ++index) {
        const Limb total = (index < left.size() ? left[index] : 0) + (index < right.size() ? right[index] : 0) + carry;
        carry = total >= limbBase;
        sum[index] = total - (carry != 0 ? limbBase : 0);
    }
    return trimmed(std::move(sum));
}

DenseLimbs subtractDense(const DenseLimbs& larger, const DenseLimbs& smaller)
{
    DenseLimbs difference(larger.size(), 0);
    Limb borrow = 0;
    for (std::size_t index = 0; index < larger.size(); ++index) {
        const Limb subtrahend = (index < smaller.size() ? smaller[index] : 0) + borrow;
        borrow = larger[index] < subtrahend;
        difference[index] = larger[index] + (borrow != 0 ? limbBase : 0) - subtrahend;
    }
    return trimmed(std::move(difference));
}

DenseLimbs multiplyDense(const DenseLimbs& left, const DenseLimbs& right)
{
    DenseLimbs product(left.size() + right.size(), 0);
    for (std::size_t leftIndex = 0; leftIndex < left.size(); ++leftIndex) {
        Uint128 carry = 0;
        for (std::size_t rightIndex = 0; rightIndex < right.size(); ++rightIndex) {
            carry += static_cast<Uint128>(left[leftIndex]) * right[rightIndex] + product[leftIndex + rightIndex];
            product[leftIndex + rightIndex] = static_cast<Limb>(carry % limbBase);
            carry /= limbBase;
        }
        product[leftIndex + right.size()] = static_cast<Limb>(carry);
    }
    return trimmed(std::move(product));
}

bool shareBlock(const Magnitude& left, const Magnitude& right)
{
    for (const Segment& leftSegment : left.segments()) {
        for (const Segment& rightSegment : right.segments()) {
            if (leftSegment.limbs && leftSegment.limbs.get() == rightSegment.limbs.get()) {
                return true;
            }
        }
    }
    return false;
}

}

TEST_CASE(magnitudeSmallValuesStayInline)
{
    Testing::expectTrue(fromUnsigned(0).isZero(), "fromUnsigned(0) is zero");
    const Magnitude small = fromUnsigned(18446744073709551557ull);
    Testing::expectTrue(small.isInline() && isCanonical(small), "a 64-bit value is inline");
    const Magnitude value = fromUnsigned(1'234'567'890'123'456'789ull); // 1 | 234567890123456789
    Testing::expectEqual(value.limbAt(0), 234567890123456789u);
    Testing::expectEqual(value.limbAt(1), 1u);
    Testing::expectEqual(toLimbs(value, -1, 2), (Limbs{0, 234567890123456789u, 1, 0}));
    Testing::expectTrue(toLimbs(value, 1, 0).empty(), "an empty window");

    const Limb four[] = {1, 2, 3, 4};
    const Limb five[] = {1, 2, 3, 4, 5};
    Testing::expectTrue(fromLimbs(-2, four).isInline(), "four limbs are inline");
    Testing::expectTrue(!fromLimbs(-2, five).isInline() && isCanonical(fromLimbs(-2, five)), "five limbs are not");
    const Limb padded[] = {0, 0, 7, 0, 9, 0, 0};
    const Magnitude trimmedValue = fromLimbs(10, padded);
    Testing::expectTrue(trimmedValue.isInline() && trimmedValue.lowestPosition() == 12 && trimmedValue.highestPosition() == 14, "zeros at the ends are dropped");
    Testing::expectTrue(isCanonical(trimmedValue), "isCanonical(trimmedValue)");
}

TEST_CASE(magnitudePowerOfTen)
{
    Testing::expectEqual(powerOfTen(0).limbAt(0), 1u);
    Testing::expectEqual(powerOfTen(20).limbAt(1), 100u);
    Testing::expectEqual(powerOfTen(-1).limbAt(-1), 100000000000000000u);
    const Magnitude tiny = powerOfTen(-18);
    Testing::expectEqual(tiny.limbAt(-1), 1u);
    Testing::expectEqual(highestDigitPower(tiny), -18);
    Testing::expectEqual(lowestDigitPower(powerOfTen(11)), 11);
    Testing::expectTrue(powerOfTen(1'000'000'000'000).isInline(), "a huge power of ten is one limb");
}

TEST_CASE(magnitudeBuilderMergesAndShares)
{
    Magnitude::Builder builder;
    builder.appendRepeated(0, 1000, nines);
    builder.appendRepeated(1000, 5000, nines);
    const Magnitude run = builder.finish();
    Testing::expectEqual(run.segments().size(), 1u);
    Testing::expectEqual(run.segments().front().length, 6000u);

    DenseLimbs limbs(500);
    for (std::size_t index = 0; index < limbs.size(); ++index) {
        limbs[index] = index * 1'000'003 + 1;
    }
    const Magnitude dense = fromLimbs(0, limbs);
    Magnitude::Builder sharing;
    sharing.appendFrom(dense.segments().front(), 0, 200);
    sharing.appendFrom(dense.segments().front(), 200, 300);
    const Magnitude shared = sharing.finish();
    Testing::expectEqual(shared.segments().size(), 1u);
    Testing::expectTrue(shareBlock(shared, dense), "adjacent shared ranges of one block merge");
    Testing::expectTrue(shared == dense, "shared == dense");

    // A copy shares everything.
    const Magnitude copy = dense;
    Testing::expectTrue(copy.segments().data() == dense.segments().data(), "a copy shares the table");
}

TEST_CASE(magnitudeAddingOneSharesTheRest)
{
    DenseLimbs limbs(100000);
    std::mt19937_64 generator(1);
    for (Limb& limb : limbs) {
        limb = generator() % limbBase;
    }
    limbs.front() = 5;
    const Magnitude big = fromLimbs(0, limbs);
    const Magnitude next = addMagnitude(big, fromUnsigned(1));
    Testing::expectTrue(isCanonical(next), "isCanonical(next)");
    Testing::expectTrue(shareBlock(next, big), "big + 1 reuses the limbs of big");
    Testing::expectEqual(next.limbAt(0), 6u);
    Testing::expectEqual(next.limbAt(99999), limbs.back());
    Testing::expectTrue(subMagnitude(next, fromUnsigned(1)) == big, "(big + 1) - 1 == big");
}

TEST_CASE(magnitudeAddCarryChainThroughLongRun)
{
    Magnitude::Builder builder;
    builder.appendRepeated(0, 3000, nines);
    const Magnitude run = builder.finish();
    const Magnitude sum = addMagnitude(run, fromUnsigned(1));
    Testing::expectTrue(sum.isInline() && sum.lowestPosition() == 3000 && sum.limbAt(3000) == 1, "10^(18 * 3000) is one limb");
}

TEST_CASE(magnitudeAddAndSubOnAstronomicalRuns)
{
    const std::uint64_t length = 1'000'000'000'000ull;
    Magnitude::Builder builder;
    builder.appendRepeated(0, length, nines);
    const Magnitude run = builder.finish();
    const Magnitude sum = addMagnitude(run, fromUnsigned(1));
    Testing::expectTrue(sum.isInline() && sum.highestPosition() == static_cast<std::int64_t>(length), "the carry crosses the run in one step");
    const Magnitude back = subMagnitude(sum, fromUnsigned(1));
    Testing::expectTrue(back == run && isCanonical(back), "back == run");
    Testing::expectTrue(compareMagnitude(sum, run) > 0, "compareMagnitude(sum, run) > 0");
}

TEST_CASE(magnitudeSubBorrowChain)
{
    const Magnitude big = powerOfTen(18 * 5000);
    const Magnitude difference = subMagnitude(big, fromUnsigned(1));
    Testing::expectEqual(difference.lowestPosition(), 0);
    Testing::expectEqual(difference.highestPosition(), 4999);
    Testing::expectEqual(difference.limbAt(2500), nines);
    Testing::expectTrue(difference.segments().size() == 1 && difference.segments().front().shape == SegmentShape::Repeated, "10^N - 1 is one run");
    Testing::expectThrows<std::logic_error>([&] { (void)subMagnitude(fromUnsigned(1), big); }, "subMagnitude(1, big)");
    Testing::expectTrue(subMagnitude(big, big).isZero(), "big - big = 0");
}

TEST_CASE(magnitudeOperationsAgainstDenseOracle)
{
    std::mt19937_64 generator(0xADD5);
    // The sums and the products of a few limbs, of a few tens, and those that share what does not change.
    constexpr std::size_t windows[] = {12, 12, 45, 45, 1500};
    for (int round = 0; round < 1'500; ++round) {
        const std::int64_t lowest = static_cast<std::int64_t>(generator() % 2000) - 1000;
        const std::size_t window = 1 + generator() % windows[generator() % std::size(windows)];
        const Sample left = randomSample(generator, lowest, window);
        const Sample right = randomSample(generator, lowest + static_cast<std::int64_t>(generator() % 5), window);
        const std::int64_t base = std::min(left.lowest, right.lowest);
        const std::size_t size = window + 10;
        const DenseLimbs leftDense = trimmed(denseOf(left.magnitude, base, size));
        const DenseLimbs rightDense = trimmed(denseOf(right.magnitude, base, size));
        Testing::expectTrue(isCanonical(left.magnitude) && isCanonical(right.magnitude), "the samples are canonical");
        Testing::expectEqual(trimmed(denseOf(left.magnitude, left.lowest, window)), trimmed(DenseLimbs(left.dense)));

        const Magnitude sum = addMagnitude(left.magnitude, right.magnitude);
        if (!isCanonical(sum) || trimmed(denseOf(sum, base, size + 2)) != addDense(leftDense, rightDense)) {
            Testing::fail(std::format("the sum is wrong in round {}", round));
        }
        const int ordering = compareDense(leftDense, rightDense);
        Testing::expectEqual(compareMagnitude(left.magnitude, right.magnitude), ordering);
        Testing::expectEqual(compareMagnitude(right.magnitude, left.magnitude), -ordering);
        Testing::expectEqual(left.magnitude == right.magnitude, ordering == 0);

        const bool isLeftLarger = ordering >= 0;
        const Magnitude difference = isLeftLarger ? subMagnitude(left.magnitude, right.magnitude) : subMagnitude(right.magnitude, left.magnitude);
        const DenseLimbs differenceDense = isLeftLarger ? subtractDense(leftDense, rightDense) : subtractDense(rightDense, leftDense);
        if (!isCanonical(difference) || trimmed(denseOf(difference, base, size)) != differenceDense) {
            Testing::fail(std::format("the difference is wrong in round {}", round));
        }
        Testing::expectTrue(subMagnitude(sum, right.magnitude) == left.magnitude, "(a + b) - b == a");

        if (window <= 300) {
            const Magnitude product = mulMagnitude(left.magnitude, right.magnitude);
            const DenseLimbs expected = multiplyDense(trimmed(denseOf(left.magnitude, left.lowest, window)), trimmed(denseOf(right.magnitude, right.lowest, window)));
            if (!isCanonical(product) || trimmed(denseOf(product, left.lowest + right.lowest, expected.size() + 2)) != expected) {
                Testing::fail(std::format("the product is wrong in round {}", round));
            }
        }
    }
}

TEST_CASE(magnitudePeriodicPiecesStayPeriodic)
{
    // 0.(142857)... over a million limbs, plus another period: the sum keeps a period instead of a million limbs.
    LimbBlock* const sevenths = LimbBlock::create(1);
    sevenths->resize(1);
    sevenths->data()[0] = 142857142857142857u;
    LimbBlock* const pair = LimbBlock::create(2);
    pair->resize(2);
    pair->data()[0] = 123456789123456789u;
    pair->data()[1] = 987654321987654321u;
    const std::uint64_t length = 1'000'000;
    Magnitude::Builder leftBuilder;
    leftBuilder.appendPeriodic(-static_cast<std::int64_t>(length), length, SharedLimbs(sevenths), 0);
    Magnitude::Builder rightBuilder;
    rightBuilder.appendPeriodic(-static_cast<std::int64_t>(length), length, SharedLimbs(pair), 1);
    const Magnitude left = leftBuilder.finish();
    const Magnitude right = rightBuilder.finish();
    const Magnitude sum = addMagnitude(left, right);
    Testing::expectTrue(isCanonical(sum) && sum.segments().size() <= 4, "the sum keeps a period");
    for (std::int64_t position : {-1, -2, -3, -1000, -999999, -1000000}) {
        Testing::expectEqual(subMagnitude(sum, left).limbAt(position), right.limbAt(position));
    }
    Testing::expectTrue(subMagnitude(sum, right) == left, "(a + b) - b == a");
    Testing::expectEqual(compareMagnitude(sum, left), 1);
}

TEST_CASE(magnitudePeriodsAreTheShortest)
{
    // Ten million billion limbs, whose sums and differences go back to shorter periods.
    constexpr std::uint64_t length = 4'000'000'000'000'000;
    const auto repeated = [&](const DenseLimbs& limbs, std::uint64_t phase = 0) {
        LimbBlock* const block = LimbBlock::create(limbs.size());
        block->resize(limbs.size());
        std::copy(limbs.begin(), limbs.end(), block->data());
        Magnitude::Builder builder;
        builder.appendPeriodic(0, length, SharedLimbs(block), phase);
        return builder.finish();
    };
    const auto periodOf = [](const Magnitude& magnitude) { return magnitude.segments().front().limbs ? magnitude.segments().front().limbs.size() : 1; };
    Testing::expectEqual(periodOf(repeated({1, 2, 1, 2, 1, 2})), std::size_t{2});
    Testing::expectEqual(periodOf(repeated({1, 2, 1, 2, 1, 1})), std::size_t{6});
    Testing::expectEqual(periodOf(repeated({1, 2, 3, 1, 2, 3}, 4)), std::size_t{3});
    Testing::expectTrue(repeated({1, 2, 3, 1, 2, 3}, 4) == repeated({2, 3, 1}), "the phase");
    Testing::expectEqual(periodOf(repeated(DenseLimbs(12, 5))), std::size_t{1});
    Testing::expectTrue(repeated(DenseLimbs(12, 0)).isZero(), "zeros");

    const Magnitude sixths = repeated({10, 20, 30, 40, 50, 60});
    const Magnitude halves = repeated({3, 4});
    const Magnitude fifths = repeated({9, 9, 9, 9, 8});
    const Magnitude sum = addMagnitude(addMagnitude(sixths, fifths), halves);
    Testing::expectEqual(periodOf(sum), std::size_t{30});
    Testing::expectEqual(periodOf(subMagnitude(sum, fifths)), std::size_t{6});
    Testing::expectEqual(periodOf(subMagnitude(subMagnitude(sum, fifths), sixths)), std::size_t{2});
    Testing::expectTrue(subMagnitude(sum, addMagnitude(sixths, fifths)) == halves && sum != addMagnitude(sum, powerOfTen(0)), "(a + b) - b == a");

    // The complement to nines, plus one, is a power of ten: the carry goes through every limb.
    const Magnitude power = powerOfTen(static_cast<std::int64_t>(length) * digitsPerLimb);
    const Magnitude complement = subMagnitude(subMagnitude(power, fromUnsigned(1)), sum);
    const Magnitude allNines = addMagnitude(complement, sum);
    Testing::expectEqual(periodOf(allNines), std::size_t{1});
    Testing::expectTrue(addMagnitude(allNines, fromUnsigned(1)) == power, "99...9 + 1");
    Testing::expectTrue(subMagnitude(power, addMagnitude(allNines, fromUnsigned(1))).isZero(), "10^n - 10^n");
}

TEST_CASE(magnitudeMulSparseBlocksFarApart)
{
    const Magnitude left = addMagnitude(fromUnsigned(1), powerOfTen(18 * 1'000'000));
    const Magnitude right = addMagnitude(fromUnsigned(1), powerOfTen(18 * 2'000'000));
    const Magnitude product = mulMagnitude(left, right);
    for (std::int64_t position : {0, 1'000'000, 2'000'000, 3'000'000}) {
        Testing::expectEqual(product.limbAt(position), 1u);
    }
    Testing::expectEqual(product.limbAt(1), 0u);
    Testing::expectTrue(product.segments().size() <= 4 && isCanonical(product), "four far limbs");
}

TEST_CASE(magnitudeProductsKeepWhatRepeats)
{
    std::mt19937_64 generator(0x9A9);
    for (int round = 0; round < 600; ++round) {
        const std::int64_t lowest = static_cast<std::int64_t>(generator() % 2000) - 1000;
        const std::size_t window = 1 + generator() % (round % 5 == 0 ? 1500 : 200);
        const Sample number = randomSample(generator, lowest, window);
        // A few limbs, or a long run of nines between a few limbs.
        const std::size_t run = round % 2 == 0 ? 0 : 32 + generator() % 60;
        const std::int64_t position = static_cast<std::int64_t>(generator() % 200) - 100;
        const Sample below = randomSample(generator, position, 1 + generator() % 2);
        const Sample above = randomSample(generator, position + 2 + static_cast<std::int64_t>(run), 1 + generator() % 2);
        Magnitude::Builder builder;
        builder.appendLimbs(position, below.dense);
        builder.appendRepeated(position + 2, run, nines);
        builder.appendLimbs(position + 2 + static_cast<std::int64_t>(run), above.dense);
        const Magnitude factor = builder.finish();
        const DenseLimbs expected = multiplyDense(trimmed(DenseLimbs(number.dense)), trimmed(denseOf(factor, position, run + 4)));
        for (const Magnitude& product : {mulMagnitude(number.magnitude, factor), mulMagnitude(factor, number.magnitude)}) {
            if (!isCanonical(product) || trimmed(denseOf(product, lowest + position, expected.size() + 2)) != expected) {
                Testing::fail(std::format("the product is wrong in round {}", round));
            }
        }
    }

    // Ten million billion digits.
    constexpr std::int64_t far = 500'000'000'000'000;
    const Magnitude power = powerOfTen(far * digitsPerLimb);
    const Magnitude allNines = subMagnitude(power, fromUnsigned(1));
    const Magnitude sevenTimes = mulMagnitude(allNines, fromUnsigned(7));
    Testing::expectTrue(sevenTimes == subMagnitude(mulMagnitude(power, fromUnsigned(7)), fromUnsigned(7)), "7 (10^n - 1)");
    Testing::expectTrue(sevenTimes.segments().size() <= 3 && isCanonical(sevenTimes), "a few segments");
    const Magnitude square = mulMagnitude(allNines, allNines);
    Testing::expectTrue(square == addMagnitude(subMagnitude(mulMagnitude(power, power), mulMagnitude(power, fromUnsigned(2))), fromUnsigned(1)), "(10^n - 1)^2");
    Testing::expectTrue(divModMagnitude(square, fromUnsigned(999'999'999'999'999'999)).remainder.isZero(), "a multiple of 10^18 - 1");
    // A power of 10^18 only moves the limbs.
    const Magnitude dense = fromLimbs(3, DenseLimbs(100, 123));
    Testing::expectTrue(mulMagnitude(fromLimbs(0, Limbs{0, 0, 1}), subMagnitude(dense, fromUnsigned(1))) == subMagnitude(mulMagnitude(dense, powerOfTen(36)), powerOfTen(36)), "x 10^36");
    Testing::expectThrows<std::overflow_error>([&] { (void)mulMagnitude(dense, powerOfTen(maximumLimbPosition * digitsPerLimb)); }, "above the highest position");
}

TEST_CASE(magnitudeQuotientsByAWordKeepWhatRepeats)
{
    std::mt19937_64 generator(0x7D1);
    const std::uint64_t words[] = {2, 3, 7, 9, 11, 13, 64, 625, 999, 1'000'003, limbBase - 1, limbBase, 999'999'999, std::uint64_t{1} << 63, 7'450'580'596'923'828'125u, 18'446'744'073'709'551'557u};
    for (int round = 0; round < 400; ++round) {
        // Long pieces of every shape, between shorter ones.
        Magnitude::Builder builder;
        std::int64_t position = static_cast<std::int64_t>(generator() % 20);
        for (int piece = 0; piece < 3; ++piece) {
            const Sample sample = randomSample(generator, position, 1 + generator() % 30);
            builder.appendLimbs(position, sample.dense);
            position += static_cast<std::int64_t>(sample.dense.size());
            const std::uint64_t length = 1 + generator() % 1500;
            const std::uint64_t kind = generator() % 3;
            if (kind == 1) {
                builder.appendRepeated(position, length, generator() % 2 == 0 ? nines : generator() % limbBase);
            } else if (kind == 2) {
                const std::size_t period = 1 + generator() % 60;
                LimbBlock* const block = LimbBlock::create(period);
                block->resize(period);
                std::generate_n(block->data(), period, [&] { return generator() % limbBase; });
                builder.appendPeriodic(position, length, SharedLimbs(block), generator() % period);
            }
            position += static_cast<std::int64_t>(length);
        }
        builder.appendLimb(position, 1 + generator() % 1000);
        const Magnitude dividend = builder.finish();
        const std::uint64_t word = generator() % 4 == 0 ? std::max<std::uint64_t>(1, generator() >> (generator() % 64)) : words[generator() % std::size(words)];
        const std::int64_t divisorPosition = generator() % 3 == 0 ? static_cast<std::int64_t>(generator() % 40) : 0;
        const Magnitude divisor = mulMagnitude(fromUnsigned(word), powerOfTen(divisorPosition * digitsPerLimb));
        const DivMod division = divModMagnitude(dividend, divisor);

        const auto count = static_cast<std::size_t>(position - divisorPosition + 1);
        DenseLimbs quotient = denseOf(dividend, divisorPosition, count);
        const std::uint64_t remainder = divideByWord(quotient, quotient, word);
        if (!isCanonical(division.quotient) || denseOf(division.quotient, 0, count) != quotient) {
            Testing::fail(std::format("the quotient by {} is wrong in round {}", word, round));
        }
        Testing::expectTrue(division.remainder == addMagnitude(mulMagnitude(fromUnsigned(remainder), powerOfTen(divisorPosition * digitsPerLimb)), keepBelow(dividend, divisorPosition * digitsPerLimb)), "the remainder");

        // As many digits as asked for.
        const std::int64_t digits = 1 + static_cast<std::int64_t>(generator() % 60'000);
        const TruncatedQuotient truncated = divideMagnitudeTruncated(dividend, divisor, digits);
        const Magnitude unit = powerOfTen(highestDigitPower(truncated.quotient) - digits + 1);
        const int ordering = compareMagnitude(mulMagnitude(truncated.quotient, divisor), dividend);
        Testing::expectTrue(isCanonical(truncated.quotient) && lowestDigitPower(truncated.quotient) >= lowestDigitPower(unit), "at most `digits` digits");
        Testing::expectTrue(ordering <= 0 && truncated.isExact == (ordering == 0), "q b <= a");
        Testing::expectTrue(compareMagnitude(dividend, mulMagnitude(addMagnitude(truncated.quotient, unit), divisor)) < 0, "a < (q + unit) b");
    }

    // Ten million billion digits.
    const Magnitude power = powerOfTen(500'000'000'000'000 * digitsPerLimb);
    for (const std::uint64_t word : {std::uint64_t{7}, std::uint64_t{64}, std::uint64_t{1'000'003}, std::uint64_t{999'999'999'999'999'999}}) {
        const DivMod division = divModMagnitude(subMagnitude(power, fromUnsigned(1)), fromUnsigned(word));
        Testing::expectTrue(isCanonical(division.quotient) && division.quotient.segments().size() <= 4, "a few segments");
        Testing::expectTrue(addMagnitude(mulMagnitude(division.quotient, fromUnsigned(word)), addMagnitude(division.remainder, fromUnsigned(1))) == power, "q b + r == a");
    }
    Testing::expectThrows<std::length_error>([&] { (void)divModMagnitude(power, fromUnsigned(1'000'000'007)); }, "a repeating block of a billion digits");

    // Down to the last digit that a number can have, and no further.
    constexpr std::int64_t digits = 20'000;
    for (const std::int64_t shift : {0, 7, 1'000'000}) {
        const Magnitude dividend = powerOfTen(-maximumDecimalExponent + digits + shift);
        const Magnitude divisor = mulMagnitude(fromUnsigned(3), powerOfTen(shift));
        const TruncatedQuotient third = divideMagnitudeTruncated(dividend, divisor, digits);
        Testing::expectEqual(lowestDigitPower(third.quotient), -maximumDecimalExponent);
        Testing::expectTrue(addMagnitude(mulMagnitude(third.quotient, fromUnsigned(3)), powerOfTen(-maximumDecimalExponent)) == powerOfTen(-maximumDecimalExponent + digits), "three thirds");
        Testing::expectThrows<std::overflow_error>([&] { (void)divideMagnitudeTruncated(dividend, divisor, digits + 100); }, "digits below the smallest exponent");
    }
}

TEST_CASE(magnitudeMulZeroAndIdentity)
{
    const Magnitude value = fromUnsigned(987654321987654321ull);
    Testing::expectTrue(mulMagnitude(value, Magnitude()).isZero(), "x * 0");
    Testing::expectTrue(mulMagnitude(Magnitude(), value).isZero(), "0 * x");
    Testing::expectTrue(mulMagnitude(value, fromUnsigned(1)) == value, "x * 1");
}

TEST_CASE(magnitudeDivModRoundTrip)
{
    std::mt19937_64 generator(0xD1D);
    for (int round = 0; round < 1'000; ++round) {
        const std::int64_t lowest = static_cast<std::int64_t>(generator() % 40) - 20;
        const bool isShort = generator() % 4 != 0;
        const Sample dividend = randomSample(generator, lowest, 1 + generator() % (isShort ? 36 : 300));
        const bool isPowerOfTen = generator() % 5 == 0;
        const std::int64_t position = lowest + static_cast<std::int64_t>(generator() % (isPowerOfTen ? 60 : 6));
        const Magnitude divisor = isPowerOfTen ? powerOfTen(position * digitsPerLimb + static_cast<std::int64_t>(generator() % 18)) : randomSample(generator, position, 1 + generator() % (isShort ? 20 : 100)).magnitude;
        const DivMod division = divModMagnitude(dividend.magnitude, divisor);
        Testing::expectTrue(isCanonical(division.quotient) && isCanonical(division.remainder), "canonical results");
        Testing::expectTrue(compareMagnitude(division.remainder, divisor) < 0, "remainder < divisor");
        Testing::expectTrue(addMagnitude(mulMagnitude(division.quotient, divisor), division.remainder) == dividend.magnitude, "q b + r == a");
        Testing::expectTrue(division.quotient.isZero() || division.quotient.lowestPosition() >= 0, "the quotient is an integer");
        Testing::expectTrue(remainderMagnitude(dividend.magnitude, divisor) == division.remainder, "the remainder alone");
    }
}

TEST_CASE(magnitudeRemaindersByAWord)
{
    std::mt19937_64 generator(0x3E5);
    for (int round = 0; round < 1'500; ++round) {
        const std::int64_t lowest = round % 3 == 0 ? static_cast<std::int64_t>(generator() % 50) : 0;
        const Magnitude integer = randomSample(generator, lowest, 1 + generator() % (round % 4 == 0 ? 900 : 30)).magnitude;
        const std::uint64_t word = std::max<std::uint64_t>(1, generator() >> (generator() % 64));
        std::uint64_t remainder = 0;
        for (std::int64_t position = integer.highestPosition(); position >= 0; --position) {
            remainder = static_cast<std::uint64_t>((static_cast<Uint128>(remainder) * limbBase + integer.limbAt(position)) % word);
        }
        const Magnitude divisor = fromUnsigned(word);
        Testing::expectTrue(remainderMagnitude(integer, divisor) == fromUnsigned(remainder), "a % word");
        Testing::expectTrue(divModMagnitude(integer, divisor).remainder == fromUnsigned(remainder), "a % word with the quotient");
        Testing::expectTrue(greatestCommonDivisor(integer, divisor) == fromUnsigned(std::gcd(word, remainder)), "gcd(a, word)");
        Testing::expectTrue(greatestCommonDivisor(divisor, integer) == fromUnsigned(std::gcd(word, remainder)), "gcd(word, a)");
    }
}

TEST_CASE(magnitudeDivideSignificantTruncatesCorrectly)
{
    std::mt19937_64 generator(0x51C);
    for (int round = 0; round < 1'500; ++round) {
        const std::int64_t lowest = static_cast<std::int64_t>(generator() % 20) - 10;
        const bool isLong = round % 3 == 0;
        const Magnitude divisor = randomSample(generator, lowest + static_cast<std::int64_t>(generator() % 4), 1 + generator() % (isLong ? 200 : 25)).magnitude;
        Magnitude dividend = randomSample(generator, lowest, 1 + generator() % (isLong ? 300 : 70)).magnitude;
        if (round % 5 == 0) {
            // A short quotient, exact or a unit of the last limb away from it.
            dividend = mulMagnitude(divisor, fromUnsigned(1 + generator() % 100'000));
            const Magnitude lastUnit = powerOfTen(dividend.lowestPosition() * digitsPerLimb);
            const std::uint64_t change = generator() % 3;
            dividend = change == 0 ? dividend : change == 1 ? addMagnitude(dividend, lastUnit)
                                                            : subMagnitude(dividend, lastUnit);
        }
        const std::int64_t digits = 1 + static_cast<std::int64_t>(generator() % 120);
        const TruncatedQuotient truncated = divideMagnitudeTruncated(dividend, divisor, digits);
        const Magnitude& quotient = truncated.quotient;
        Testing::expectTrue(isCanonical(quotient) && !quotient.isZero(), "a canonical quotient");
        Testing::expectTrue(highestDigitPower(quotient) - lowestDigitPower(quotient) + 1 <= digits, "at most `digits` digits");
        const int ordering = compareMagnitude(mulMagnitude(quotient, divisor), dividend);
        Testing::expectTrue(ordering <= 0, "q b <= a");
        Testing::expectEqual(truncated.isExact, ordering == 0);
        const Magnitude unit = powerOfTen(highestDigitPower(quotient) - digits + 1);
        Testing::expectTrue(compareMagnitude(dividend, mulMagnitude(addMagnitude(quotient, unit), divisor)) < 0, "a < (q + unit) b");
    }
}

TEST_CASE(magnitudeDivideExactResultsAreExact)
{
    const Magnitude eighth = divideMagnitude(fromUnsigned(1), fromUnsigned(8), 50);
    Testing::expectTrue(eighth.isInline() && eighth.lowestPosition() == -1 && eighth.limbAt(-1) == 125000000000000000u, "1/8 = 0.125");
    const Magnitude power = divideMagnitude(powerOfTen(36), powerOfTen(9), 20);
    Testing::expectEqual(highestDigitPower(power), 27);
    Testing::expectEqual(lowestDigitPower(power), 27);
}

TEST_CASE(magnitudeGreatestCommonDivisorAndExactDivision)
{
    const Magnitude common = fromLimbs(0, Limbs{123456789, 42, 0, 0, 0, 17});
    const Magnitude first = mulMagnitude(common, fromUnsigned(1'000'000'007));
    const Magnitude second = mulMagnitude(common, fromUnsigned(998'244'353));
    Testing::expectTrue(greatestCommonDivisor(first, second) == common, "gcd(c p, c q) = c");
    Testing::expectTrue(divideExactly(first, common) == fromUnsigned(1'000'000'007), "c p / c = p");
    const FactorsOfTwoAndFive factors = splitOffFactorsOfTwoAndFive(mulMagnitude(powerOfSmallBase(2, 100), powerOfSmallBase(5, 7)));
    Testing::expectTrue(factors.twoCount == 100 && factors.fiveCount == 7 && factors.remainingFactor == fromUnsigned(1), "2^100 5^7");
}

TEST_CASE(magnitudeDigitHelpers)
{
    const Limb limbs[] = {120000000000000300u, 45}; // 45.120000000000000300
    const Magnitude value = fromLimbs(-1, limbs);
    Testing::expectEqual(highestDigitPower(value), 1);
    Testing::expectEqual(lowestDigitPower(value), -16);
    Testing::expectEqual(digitAt(value, 1), 4);
    Testing::expectEqual(digitAt(value, 0), 5);
    Testing::expectEqual(digitAt(value, -1), 1);
    Testing::expectEqual(digitAt(value, -2), 2);
    Testing::expectEqual(digitAt(value, -3), 0);
    Testing::expectEqual(digitAt(value, -16), 3);
    Testing::expectEqual(digitAt(value, -17), 0);
    Testing::expectEqual(digitAt(value, 50), 0);
}

TEST_CASE(magnitudeKeepAtOrAboveAndBelowMatchDigitOracle)
{
    std::mt19937_64 generator(0xD161);
    for (int round = 0; round < 200; ++round) {
        const std::int64_t lowest = static_cast<std::int64_t>(generator() % 30) - 15;
        const Sample sample = randomSample(generator, lowest, 3 + generator() % 100);
        const std::int64_t power = static_cast<std::int64_t>(generator() % 800) - 200 + lowest * digitsPerLimb;
        const Magnitude above = keepAtOrAbove(sample.magnitude, power);
        const Magnitude below = keepBelow(sample.magnitude, power);
        Testing::expectTrue(isCanonical(above) && isCanonical(below), "canonical parts");
        const std::int64_t from = lowest * digitsPerLimb - 20;
        const std::int64_t to = (lowest + static_cast<std::int64_t>(sample.dense.size())) * digitsPerLimb + 20;
        for (std::int64_t digitPower = from; digitPower <= to; ++digitPower) {
            const int digit = digitAt(sample.magnitude, digitPower);
            if (digitAt(above, digitPower) != (digitPower >= power ? digit : 0) || digitAt(below, digitPower) != (digitPower < power ? digit : 0)) {
                Testing::fail(std::format("wrong digit at power {} in round {}", digitPower, round));
            }
        }
        Testing::expectTrue(addMagnitude(above, below) == sample.magnitude, "above + below == the value");
    }
}
