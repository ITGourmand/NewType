#include "NewType/GreatestCommonDivisor.hpp"

#include "NewType/Division.hpp"
#include "NewType/Multiplication.hpp"
#include "NewType/ThreadPool.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cassert>
#include <optional>
#include <utility>

namespace NewType::Internal {

namespace {

std::atomic<std::size_t> halfReductionThreshold{GreatestCommonDivisorThresholds{}.halfReduction};
std::atomic<std::size_t> recursiveHalfReductionThreshold{GreatestCommonDivisorThresholds{}.recursiveHalfReduction};

// A value of at most two limbs.
Uint128 wideValue(std::span<const Limb> limbs) noexcept
{
    Uint128 value = 0;
    for (std::size_t index = limbs.size(); index-- > 0;) {
        value = value * limbBase + limbs[index];
    }
    return value;
}

Limbs limbsOf(Uint128 value)
{
    Limbs limbs;
    while (value != 0) {
        const WideDivision split = divideAnyByLimbBase(value);
        limbs.push_back(split.remainder);
        value = split.quotient;
    }
    return limbs;
}

int bitLength(Uint128 value) noexcept
{
    const auto high = static_cast<std::uint64_t>(value >> 64);
    return high != 0 ? 64 + std::bit_width(high) : std::bit_width(static_cast<std::uint64_t>(value));
}

// Some steps of Euclid's algorithm on first >= second: the new pair is (a first - b second, d second - c first) after an even
// number of them, and (a second - b first, d first - c second) after an odd one.
struct LehmerMatrix {
    std::uint64_t a = 1;
    std::uint64_t b = 0;
    std::uint64_t c = 0;
    std::uint64_t d = 1;
    std::size_t steps = 0;
    std::uint64_t lastQuotient = 0;

    // The new pair, exactly, though the products are cut to 128 bits.
    void applyTo(Uint128& first, Uint128& second) const noexcept
    {
        if (steps % 2 != 0) {
            std::swap(first, second);
        }
        const Uint128 nextFirst = first * a - second * b;
        second = second * d - first * c;
        first = nextFirst;
    }

    // These steps after those of another matrix.
    [[nodiscard]] LehmerMatrix after(LehmerMatrix before) const noexcept
    {
        if (steps % 2 != 0) {
            std::swap(before.a, before.d);
            std::swap(before.b, before.c);
        }
        return {a * before.a + b * before.c, a * before.b + b * before.d, d * before.c + c * before.a, d * before.d + c * before.b, before.steps + steps, lastQuotient};
    }

    [[nodiscard]] LehmerMatrix withoutLastStep() const noexcept { return {d - lastQuotient * b, c - lastQuotient * a, b, a, steps - 1, 0}; }
};

// The steps of Euclid's algorithm on the numbers whose leading parts are x >= y, below 2^63, while these parts tell them:
// the numbers are between x and x + 1, y and y + 1 in some unit, so that the new ones differ from the new parts x' and y' by
// less than b and a, c and d. The steps are right when the last pair is one of Euclid's algorithm, 0 <= second < first:
// y' >= c and x' - y' >= b + d, which keeps the coefficients below 2^32. They also stop before the second number goes below
// smallest.
LehmerMatrix stepsOfLeadingParts(std::int64_t x, std::int64_t y, std::uint64_t smallest) noexcept
{
    LehmerMatrix matrix;
    // A quotient above 2^32 would leave a remainder below nextC.
    while (y > (x >> 32)) {
        std::int64_t quotient = 1;
        std::int64_t remainder = x - y;
        // Two quotients out of three are below 4.
        while (remainder >= y && quotient < 3) {
            remainder -= y;
            ++quotient;
        }
        if (remainder >= y) {
            // Right to a unit.
            const auto more = static_cast<std::int64_t>(static_cast<double>(remainder) / static_cast<double>(y));
            remainder -= more * y;
            quotient += more;
            if (remainder < 0) [[unlikely]] {
                remainder += y;
                --quotient;
            } else if (remainder >= y) [[unlikely]] {
                remainder -= y;
                ++quotient;
            }
        }
        const auto factor = static_cast<std::uint64_t>(quotient);
        const std::uint64_t nextC = matrix.b + factor * matrix.d;
        const std::uint64_t nextD = matrix.a + factor * matrix.c;
        if (static_cast<std::uint64_t>(remainder) < nextC + smallest || static_cast<std::uint64_t>(y - remainder) < matrix.c + nextD) {
            break;
        }
        x = y;
        y = remainder;
        matrix = {matrix.d, matrix.c, nextC, nextD, matrix.steps + 1, factor};
    }
    return matrix;
}

struct ThreeWords {
    std::uint64_t high;
    std::uint64_t middle;
    std::uint64_t low;
};

// limbs[top] B^2 + limbs[top - 1] B + limbs[top - 2], missing limbs read as zero; top >= 2.
ThreeWords topThreeLimbs(std::span<const Limb> limbs, std::size_t top) noexcept
{
    const auto limbAt = [&](std::size_t index) -> Limb { return index < limbs.size() ? limbs[index] : 0; };
    const Uint128 topTwo = static_cast<Uint128>(limbAt(top)) * limbBase + limbAt(top - 1);
    const Uint128 lowProduct = static_cast<Uint128>(static_cast<std::uint64_t>(topTwo)) * limbBase + limbAt(top - 2);
    const Uint128 highProduct = static_cast<Uint128>(static_cast<std::uint64_t>(topTwo >> 64)) * limbBase + static_cast<std::uint64_t>(lowProduct >> 64);
    return {static_cast<std::uint64_t>(highProduct >> 64), static_cast<std::uint64_t>(highProduct), static_cast<std::uint64_t>(lowProduct)};
}

int bitLength(const ThreeWords& value) noexcept
{
    if (value.high != 0) {
        return 128 + std::bit_width(value.high);
    }
    if (value.middle != 0) {
        return 64 + std::bit_width(value.middle);
    }
    return std::bit_width(value.low);
}

// value >> shift, which fits in 128 bits.
Uint128 shiftedRight(const ThreeWords& value, int shift) noexcept
{
    const Uint128 top = (static_cast<Uint128>(value.high) << 64) | value.middle;
    if (shift == 0) {
        return (top << 64) | value.low;
    }
    if (shift < 64) {
        return (top << (64 - shift)) | (value.low >> shift);
    }
    return top >> (shift - 64);
}

// The leading parts are 124 bits at most, and the new ones 62 bits at least: the coefficients are then below 2^62.
constexpr int leadingPartBits = 124;
constexpr Uint128 smallestNewPart = Uint128{1} << 62;

// The steps told by leading parts x >= y of 124 bits, whose second value stays at least `floor` for the numbers themselves:
// a half of the steps from the 63 leading bits, then the others from those of what remains.
LehmerMatrix lehmerMatrix(Uint128 x, Uint128 y, Uint128 floor) noexcept
{
    constexpr int wordBits = 63;
    const Uint128 smallest = floor + smallestNewPart;
    const auto stepsFromTheTop = [&]() -> LehmerMatrix {
        const int shift = bitLength(x) - wordBits;
        if (shift <= 0 || y < smallest) {
            return {};
        }
        const LehmerMatrix matrix = stepsOfLeadingParts(static_cast<std::int64_t>(x >> shift), static_cast<std::int64_t>(y >> shift), static_cast<std::uint64_t>(smallest >> shift) + 1);
        matrix.applyTo(x, y);
        return matrix;
    };
    const LehmerMatrix firstHalf = stepsFromTheTop();
    if (firstHalf.steps == 0) {
        return firstHalf;
    }
    const LehmerMatrix secondHalf = stepsFromTheTop();
    const LehmerMatrix matrix = secondHalf.steps == 0 ? firstHalf : secondHalf.after(firstHalf);
    // The same condition as for the halves, on the parts of 124 bits.
    return x - y >= static_cast<Uint128>(matrix.b) + matrix.d ? matrix : matrix.withoutLastStep();
}

// The Lehmer matrix of the leading parts of first >= second, second.size() + 1 >= first.size() >= 3. The leading
// parts are the values in units U = base^(top - 2) 2^shift; with floorLength, the second value of the reduced pair
// stays at least base^floorLength.
LehmerMatrix leadingMatrix(std::span<const Limb> first, std::span<const Limb> second, std::optional<std::size_t> floorLength) noexcept
{
    const std::size_t top = first.size() - 1;
    const ThreeWords firstTop = topThreeLimbs(first, top);
    const ThreeWords secondTop = topThreeLimbs(second, top);
    const int shift = std::max(0, bitLength(firstTop) - leadingPartBits);
    Uint128 floor = 0;
    if (floorLength) {
        // base^floorLength / U rounded up.
        const auto exponent = static_cast<std::ptrdiff_t>(*floorLength) - static_cast<std::ptrdiff_t>(top - 2);
        const Uint128 roundUp = (Uint128{1} << shift) - 1;
        if (exponent <= 0) {
            floor = 1;
        } else if (exponent == 1) {
            floor = (Uint128{limbBase} + roundUp) >> shift;
        } else if (exponent == 2) {
            floor = (static_cast<Uint128>(limbBase) * limbBase + roundUp) >> shift;
        } else {
            return {};
        }
    }
    return lehmerMatrix(shiftedRight(firstTop, shift), shiftedRight(secondTop, shift), floor);
}

// Sums below 2^123 made of the products of one limb after the other, turned into limbs. The quotient of a sum by the base is
// estimated from its 64 leading bits and floor(2^123 / base), which is at most a unit too low: the remainder is below twice
// the base, and the unit goes to the next limb as a carry, apart from the quotient, which the next sum waits for.
class LimbsOfSums {
public:
    explicit LimbsOfSums(std::uint64_t firstQuotient) noexcept
        : quotient(firstQuotient)
    {
    }

    Limb nextLimb(Uint128 products) noexcept
    {
        constexpr auto reciprocal = static_cast<std::uint64_t>((Uint128{1} << 123) / limbBase);
        const Uint128 sum = products + quotient;
        quotient = static_cast<std::uint64_t>((static_cast<Uint128>(static_cast<std::uint64_t>(sum >> 59)) * reciprocal) >> 64);
        const Limb limb = static_cast<std::uint64_t>(sum) - quotient * limbBase + carry;
        carry = static_cast<Limb>(limb >= limbBase);
        return limb - (limbBase & (0 - carry));
    }

    // What goes to the limb after the last one.
    [[nodiscard]] std::uint64_t rest() const noexcept { return quotient + carry; }

private:
    std::uint64_t quotient;
    Limb carry = 0;
};

// Added to the differences of two products of a limb by a number below 2^62, this multiple of the base keeps them positive;
// it is taken back from the limb above.
constexpr std::uint64_t raiseInLimbs = std::uint64_t{1} << 62;
constexpr Uint128 raise = static_cast<Uint128>(raiseInLimbs) * (limbBase - 1);

// first = a u - b v and second = d v - c u, both known to be non-negative, u and v of the same length.
void combineLinearly(std::span<Limb> first, std::span<Limb> second, std::span<const Limb> u, std::span<const Limb> v, const LehmerMatrix& matrix) noexcept
{
    LimbsOfSums firstLimbs(raiseInLimbs);
    LimbsOfSums secondLimbs(raiseInLimbs);
    for (std::size_t index = 0; index < u.size(); ++index) {
        const Uint128 uLimb = u[index];
        const Uint128 vLimb = v[index];
        first[index] = firstLimbs.nextLimb(uLimb * matrix.a - vLimb * matrix.b + raise);
        second[index] = secondLimbs.nextLimb(vLimb * matrix.d - uLimb * matrix.c + raise);
    }
    assert(firstLimbs.rest() == raiseInLimbs && secondLimbs.rest() == raiseInLimbs);
}

// first = first mod second, then the two are swapped: the step of Euclid's algorithm.
void stepOfEuclid(Limbs& first, Limbs& second)
{
    Limbs quotient;
    Limbs remainder;
    divideLimbs(quotient, remainder, first, second);
    first = std::move(second);
    second = std::move(remainder);
}

// The steps of the matrix applied to first >= second; the buffers receive the old values.
void applyLehmerMatrix(Limbs& first, Limbs& second, Limbs& nextFirst, Limbs& nextSecond, const LehmerMatrix& matrix)
{
    nextFirst.resize(first.size());
    nextSecond.resize(first.size());
    second.resize(first.size(), 0);
    if (matrix.steps % 2 == 0) {
        combineLinearly(nextFirst, nextSecond, first, second, matrix);
    } else {
        combineLinearly(nextFirst, nextSecond, second, first, matrix);
    }
    removeLeadingZeros(nextFirst);
    removeLeadingZeros(nextSecond);
    std::swap(first, nextFirst);
    std::swap(second, nextSecond);
    assert(compareLimbs(first, second) >= 0);
}

Limbs finishByLehmer(Limbs first, Limbs second)
{
    if (compareLimbs(first, second) < 0) {
        std::swap(first, second);
    }
    Limbs nextFirst;
    Limbs nextSecond;
    while (first.size() > 2) {
        if (second.empty()) {
            return first;
        }
        if (second.size() + 1 < first.size()) {
            stepOfEuclid(first, second);
            continue;
        }
        const LehmerMatrix matrix = leadingMatrix(first, second, std::nullopt);
        if (matrix.steps == 0) {
            stepOfEuclid(first, second);
            continue;
        }
        applyLehmerMatrix(first, second, nextFirst, nextSecond, matrix);
    }
    return limbsOf(wideGreatestCommonDivisor(wideValue(first), wideValue(second)));
}

// Products this long are worth a thread of their own.
constexpr std::size_t parallelProductLength = 2000;

// products[index] = factors[index].first * factors[index].second, in parallel when they are long.
template <std::size_t count>
void multiplyAll(std::array<Limbs, count>& products, const std::array<std::pair<std::span<const Limb>, std::span<const Limb>>, count>& factors)
{
    const auto multiply = [&](std::size_t index) { products[index] = multiplyLimbs(factors[index].first, factors[index].second); };
    const bool allLong = std::all_of(factors.begin(), factors.end(), [](const auto& pair) { return std::min(pair.first.size(), pair.second.size()) >= parallelProductLength; });
    if (allLong) {
        runInParallel(count, multiply);
        return;
    }
    for (std::size_t index = 0; index < count; ++index) {
        multiply(index);
    }
}

// u x + v y for coefficients below 2^62.
Limbs sumOfProducts(std::span<const Limb> u, std::uint64_t x, std::span<const Limb> v, std::uint64_t y)
{
    const std::size_t length = std::max(u.size(), v.size());
    Limbs sum(length + 2, 0);
    LimbsOfSums limbs(0);
    for (std::size_t index = 0; index < length; ++index) {
        const Uint128 uLimb = index < u.size() ? u[index] : 0;
        const Uint128 vLimb = index < v.size() ? v[index] : 0;
        sum[index] = limbs.nextLimb(uLimb * x + vLimb * y);
    }
    sum[length] = limbs.rest() % limbBase;
    sum[length + 1] = limbs.rest() / limbBase;
    removeLeadingZeros(sum);
    return sum;
}

// The steps of a reduction: (first second) before = entries (first second) after, with non-negative entries and a
// determinant of 1 or -1.
class ReductionMatrix {
public:
    ReductionMatrix()
    {
        entries[0][0] = {1};
        entries[1][1] = {1};
    }

    void swapColumns() noexcept
    {
        std::swap(entries[0][0], entries[0][1]);
        std::swap(entries[1][0], entries[1][1]);
        hasNegativeDeterminant = !hasNegativeDeterminant;
    }

    // Times (quotient 1, 1 0): first = quotient second + remainder.
    void appendQuotient(std::span<const Limb> quotient)
    {
        for (Limbs* row : {entries[0], entries[1]}) {
            Limbs next = multiplyLimbs(row[0], quotient);
            addInPlace(next, row[1]);
            row[1] = std::move(row[0]);
            row[0] = std::move(next);
        }
        hasNegativeDeterminant = !hasNegativeDeterminant;
    }

    // Times (D B, C A) after an even number of steps, (C A, D B) after an odd one.
    void appendLehmerMatrix(const LehmerMatrix& matrix)
    {
        const bool odd = matrix.steps % 2 == 1;
        const std::uint64_t topLeft = odd ? matrix.c : matrix.d;
        const std::uint64_t topRight = odd ? matrix.a : matrix.b;
        const std::uint64_t bottomLeft = odd ? matrix.d : matrix.c;
        const std::uint64_t bottomRight = odd ? matrix.b : matrix.a;
        for (Limbs* row : {entries[0], entries[1]}) {
            Limbs left = sumOfProducts(row[0], topLeft, row[1], bottomLeft);
            row[1] = sumOfProducts(row[0], topRight, row[1], bottomRight);
            row[0] = std::move(left);
        }
        hasNegativeDeterminant = hasNegativeDeterminant != odd;
    }

    // Entry (row, column) of the product is the sum over k of entries[row][k] next.entries[k][column].
    void append(const ReductionMatrix& next)
    {
        std::array<Limbs, 8> products;
        std::array<std::pair<std::span<const Limb>, std::span<const Limb>>, 8> factors;
        for (std::size_t index = 0; index < 8; ++index) {
            const std::size_t row = index / 4;
            const std::size_t column = index / 2 % 2;
            const std::size_t inner = index % 2;
            factors[index] = {entries[row][inner], next.entries[inner][column]};
        }
        multiplyAll(products, factors);
        for (std::size_t index = 0; index < 8; index += 2) {
            addInPlace(products[index], products[index + 1]);
            entries[index / 4][index / 2 % 2] = std::move(products[index]);
        }
        hasNegativeDeterminant = hasNegativeDeterminant != next.hasNegativeDeterminant;
    }

    Limbs entries[2][2];
    bool hasNegativeDeterminant = false;
};

// One step that keeps the smaller value at least base^floorLength: a Lehmer matrix of the leading parts, else a
// division. Returns false when no step does.
bool reduceOneStep(Limbs& first, Limbs& second, std::size_t floorLength, ReductionMatrix& steps, Limbs& nextFirst, Limbs& nextSecond)
{
    if (compareLimbs(first, second) < 0) {
        std::swap(first, second);
        steps.swapColumns();
    }
    if (second.size() <= floorLength) {
        return false;
    }
    if (first.size() >= 3 && second.size() + 1 >= first.size()) {
        const LehmerMatrix matrix = leadingMatrix(first, second, floorLength);
        if (matrix.steps > 0) {
            applyLehmerMatrix(first, second, nextFirst, nextSecond, matrix);
            steps.appendLehmerMatrix(matrix);
            return true;
        }
    }
    Limbs quotient;
    Limbs remainder;
    divideLimbs(quotient, remainder, first, second);
    if (remainder.size() <= floorLength) {
        return false;
    }
    steps.appendQuotient(quotient);
    first = std::move(second);
    second = std::move(remainder);
    return true;
}

bool reduceByHalf(Limbs& first, Limbs& second, ReductionMatrix& steps);

// top base^cut + positive - negative, the two swapped for a negative determinant; never negative.
Limbs addLowCombination(std::span<const Limb> top, std::size_t cut, Limbs positive, Limbs negative, bool swapped)
{
    if (swapped) {
        std::swap(positive, negative);
    }
    Limbs result(cut, 0);
    result.insert(result.end(), top.begin(), top.end());
    addInPlace(result, positive);
    subtractInPlace(result, negative);
    return result;
}

// Reduces the limbs from position cut on, then applies the same steps to the whole numbers. When the reduced top
// values stay at least base^t, t more than half their length, the entries of the steps stay below base^(t-1) and the
// low limbs move the values by less than base^(cut+t-1): the steps hold for the whole numbers (Möller).
bool reduceTopLimbs(Limbs& first, Limbs& second, std::size_t cut, ReductionMatrix* steps)
{
    if (first.size() <= cut || second.size() <= cut) {
        return false;
    }
    Limbs topFirst(first.begin() + static_cast<std::ptrdiff_t>(cut), first.end());
    Limbs topSecond(second.begin() + static_cast<std::ptrdiff_t>(cut), second.end());
    ReductionMatrix topSteps;
    if (!reduceByHalf(topFirst, topSecond, topSteps)) {
        return false;
    }
    const std::span<const Limb> firstLow = std::span<const Limb>(first).first(cut);
    const std::span<const Limb> secondLow = std::span<const Limb>(second).first(cut);
    std::array<Limbs, 4> products;
    multiplyAll(products, {{{topSteps.entries[1][1], firstLow}, {topSteps.entries[0][1], secondLow}, {topSteps.entries[0][0], secondLow}, {topSteps.entries[1][0], firstLow}}});
    Limbs nextFirst = addLowCombination(topFirst, cut, std::move(products[0]), std::move(products[1]), topSteps.hasNegativeDeterminant);
    Limbs nextSecond = addLowCombination(topSecond, cut, std::move(products[2]), std::move(products[3]), topSteps.hasNegativeDeterminant);
    first = std::move(nextFirst);
    second = std::move(nextSecond);
    if (steps != nullptr) {
        steps->append(topSteps);
    }
    return true;
}

// Steps of Euclid's algorithm on first and second, of n limbs at most, while both stay at least base^s with
// s = n / 2 + 1: Möller's half-gcd, which halves the top limbs twice by recursion. Returns whether it made a step.
bool reduceByHalf(Limbs& first, Limbs& second, ReductionMatrix& steps)
{
    const std::size_t length = std::max(first.size(), second.size());
    const std::size_t floorLength = length / 2 + 1;
    if (std::min(first.size(), second.size()) <= floorLength) {
        return false;
    }
    Limbs nextFirst;
    Limbs nextSecond;
    bool reduced = false;
    if (length >= std::max<std::size_t>(recursiveHalfReductionThreshold.load(std::memory_order_relaxed), 8)) {
        reduced = reduceTopLimbs(first, second, length / 2, &steps);
        while (std::max(first.size(), second.size()) > 3 * length / 4 + 1) {
            if (!reduceOneStep(first, second, floorLength, steps, nextFirst, nextSecond)) {
                return reduced;
            }
            reduced = true;
        }
        const std::size_t reducedLength = std::max(first.size(), second.size());
        if (reducedLength > floorLength + 2 && reduceTopLimbs(first, second, 2 * floorLength - reducedLength + 1, &steps)) {
            reduced = true;
        }
    }
    while (reduceOneStep(first, second, floorLength, steps, nextFirst, nextSecond)) {
        reduced = true;
    }
    return reduced;
}

Limbs trimmedCopy(std::span<const Limb> limbs) { return Limbs(limbs.begin(), limbs.begin() + static_cast<std::ptrdiff_t>(significantLength(limbs))); }

}

std::uint64_t wordGreatestCommonDivisor(std::uint64_t first, std::uint64_t second) noexcept
{
    // One division brings a large number down to a small one faster than the steps below.
    constexpr int bitsWorthADivision = 12;
    const std::uint64_t larger = std::max(first, second);
    const std::uint64_t smaller = std::min(first, second);
    if (larger >> bitsWorthADivision > smaller) {
        first = smaller;
        second = smaller == 0 ? larger : larger % smaller;
    }
    if (first == 0 || second == 0) {
        return first | second;
    }
    // Stein's binary algorithm, without a branch on the numbers.
    const int commonShift = std::countr_zero(first | second);
    first >>= std::countr_zero(first);
    second >>= std::countr_zero(second);
    while (first != second) {
        const std::uint64_t difference = first - second;
        const std::uint64_t isBelow = 0 - static_cast<std::uint64_t>(first < second);
        second += difference & isBelow;
        first = ((difference ^ isBelow) - isBelow) >> std::countr_zero(difference);
    }
    return first << commonShift;
}

Uint128 wideGreatestCommonDivisor(Uint128 first, Uint128 second) noexcept
{
    constexpr int wordBits = 63;
    if (first < second) {
        std::swap(first, second);
    }
    while (second != 0 && (first >> wordBits) != 0) {
        const int shift = bitLength(first) - wordBits;
        const LehmerMatrix matrix = stepsOfLeadingParts(static_cast<std::int64_t>(first >> shift), static_cast<std::int64_t>(second >> shift), 0);
        if (matrix.steps == 0) {
            first = std::exchange(second, first % second);
        } else {
            matrix.applyTo(first, second);
        }
    }
    return second == 0 ? first : wordGreatestCommonDivisor(static_cast<std::uint64_t>(first), static_cast<std::uint64_t>(second));
}

GreatestCommonDivisorThresholds greatestCommonDivisorThresholds() noexcept
{
    return {halfReductionThreshold.load(std::memory_order_relaxed), recursiveHalfReductionThreshold.load(std::memory_order_relaxed)};
}

void setGreatestCommonDivisorThresholds(GreatestCommonDivisorThresholds thresholds) noexcept
{
    halfReductionThreshold.store(thresholds.halfReduction, std::memory_order_relaxed);
    recursiveHalfReductionThreshold.store(thresholds.recursiveHalfReduction, std::memory_order_relaxed);
}

Limbs greatestCommonDivisor(std::span<const Limb> firstOperand, std::span<const Limb> secondOperand)
{
    Limbs first = trimmedCopy(firstOperand);
    Limbs second = trimmedCopy(secondOperand);
    if (compareLimbs(first, second) < 0) {
        std::swap(first, second);
    }
    const std::size_t threshold = std::max<std::size_t>(halfReductionThreshold.load(std::memory_order_relaxed), 8);
    while (second.size() >= threshold) {
        if (second.size() + 1 < first.size() || !reduceTopLimbs(first, second, 2 * first.size() / 3, nullptr)) {
            stepOfEuclid(first, second);
        } else if (compareLimbs(first, second) < 0) {
            std::swap(first, second);
        }
    }
    return finishByLehmer(std::move(first), std::move(second));
}

Limbs greatestCommonDivisorByLehmer(std::span<const Limb> firstOperand, std::span<const Limb> secondOperand) { return finishByLehmer(trimmedCopy(firstOperand), trimmedCopy(secondOperand)); }

Limbs greatestCommonDivisorByEuclid(std::span<const Limb> firstOperand, std::span<const Limb> secondOperand)
{
    Limbs first = trimmedCopy(firstOperand);
    Limbs second = trimmedCopy(secondOperand);
    while (!second.empty()) {
        if (first.size() <= 2 && second.size() <= 2) {
            return limbsOf(wideGreatestCommonDivisor(wideValue(first), wideValue(second)));
        }
        stepOfEuclid(first, second);
    }
    return first;
}

}
