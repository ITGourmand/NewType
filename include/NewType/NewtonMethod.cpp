#include "NewType/NewtonMethod.hpp"

#include "NewType/ColumnDivision.hpp"
#include "NewType/Multiplication.hpp"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>

namespace NewType::Internal {

namespace {

std::atomic<std::size_t> divisionThreshold{measuredNewtonThresholds(vectorRegisters()).division};
std::atomic<std::size_t> quotientThreshold{measuredNewtonThresholds(vectorRegisters()).quotient};
std::atomic<std::size_t> squareRootThreshold{measuredNewtonThresholds(vectorRegisters()).squareRoot};
std::atomic<std::size_t> reciprocalThreshold{measuredNewtonThresholds(vectorRegisters()).reciprocal};

constexpr Limb oneLimb[1] = {1};

Limbs powerOfBase(std::size_t exponent)
{
    Limbs power(exponent + 1, 0);
    power.back() = 1;
    return power;
}

// The factor that brings the top limb to at least half the base without anything going out.
Limb normalizationFactor(Limb top) noexcept { return limbBase / (top + 1); }

bool startsByColumns(std::size_t length) noexcept
{
    constexpr std::size_t shortestStep = 5;
    return length < std::max(reciprocalThreshold.load(std::memory_order_relaxed), shortestStep);
}

// The length of the approximation that a step improves to `length` limbs.
std::size_t lengthBeforeStep(std::size_t length) noexcept { return (length + 1) / 2 + 1; }

// What a number lacks to its target, or has in excess: some limbs of the distance, those above being zero.
struct Distance {
    bool isExcess;
    Limbs limbs;
};

// The limbs [first, last) of the distance from a product to base^unity, or a unit less.
Distance distanceToPowerOfBase(std::span<const Limb> product, std::size_t unity, std::size_t first, std::size_t last)
{
    Distance distance{!isZero(product.subspan(unity)), Limbs(product.begin() + static_cast<std::ptrdiff_t>(first), product.begin() + static_cast<std::ptrdiff_t>(last))};
    if (!distance.isExcess) {
        for (Limb& limb : distance.limbs) {
            limb = limbBase - 1 - limb;
        }
    }
    return distance;
}

// approximation base^shift + inverse distance / (divisor base^(inverse.size())), the distance counted negatively when it is
// an excess.
Limbs improved(std::span<const Limb> approximation, std::size_t shift, std::span<const Limb> inverse, const Distance& distance, std::uint64_t divisor)
{
    Limbs product(inverse.size() + distance.limbs.size());
    multiplyLimbs(product, inverse, distance.limbs);
    const std::span<Limb> step = std::span<Limb>(product).subspan(inverse.size());
    if (divisor != 1) {
        (void)divideByWord(step, step, divisor);
    }
    Limbs result(shift, 0);
    result.insert(result.end(), approximation.begin(), approximation.end());
    [[maybe_unused]] const Limb overflow = distance.isExcess ? subtractLimbs(result, result, step) : addLimbs(result, result, step);
    assert(overflow == 0);
    return result;
}

// |x - base^(2n) / divisor| <= 2, of n + 1 limbs, for the n limbs of a divisor whose top one is at least half the base. The
// reciprocal xh of its h top limbs, 2h >= n + 2, is within 6 units of base^(n + h) / divisor: Newton's step
//   x = xh base^(n - h) + xh e / base^(2h) with e = base^(n + h) - divisor xh, |e| <= 6 base^n,
// squares the relative error, which leaves that of the roundings.
Limbs approximateReciprocal(std::span<const Limb> divisor)
{
    const std::size_t length = divisor.size();
    if (startsByColumns(length)) {
        Limbs reciprocal(length + 1);
        nearbyQuotientByColumns(reciprocal, powerOfBase(2 * length), divisor);
        return reciprocal;
    }
    const std::size_t highLength = lengthBeforeStep(length);
    const Limbs high = approximateReciprocal(divisor.subspan(length - highLength));
    Limbs product(length + high.size());
    multiplyLimbs(product, divisor, high);
    return improved(high, length - highLength, high, distanceToPowerOfBase(product, length + highLength, highLength - 1, length + 1), 1);
}

// quotient * divisor brought within [0, divisor) of the dividend, the quotient a few units off at most.
void correctQuotient(Limbs& quotient, Limbs& remainder, std::span<const Limb> dividend, std::span<const Limb> divisor)
{
    Limbs product = multiplyLimbs(quotient, divisor);
    while (compareLimbs(product, dividend) > 0) {
        subtractInPlace(quotient, oneLimb);
        subtractInPlace(product, divisor);
    }
    remainder.assign(dividend.begin(), dividend.end());
    subtractInPlace(remainder, product);
    while (compareLimbs(remainder, divisor) >= 0) {
        subtractInPlace(remainder, divisor);
        addInPlace(quotient, oneLimb);
    }
}

// The quotients by a divisor of n limbs, the top one at least half the base, of partial dividends below divisor base^m, of
// n + m limbs.
class ReciprocalOfDivisor {
public:
    // For m <= longestBlock.
    ReciprocalOfDivisor(std::span<const Limb> divisor, std::size_t longestBlock)
        : length(longestBlock + 2)
    {
        if (length <= divisor.size()) {
            limbs = approximateReciprocal(divisor.subspan(divisor.size() - length));
        } else {
            Limbs padded(length - divisor.size(), 0);
            padded.insert(padded.end(), divisor.begin(), divisor.end());
            limbs = approximateReciprocal(padded);
        }
    }

    // Within one unit, and a tiny part of another, of base^guard partial / divisor, guard being 0 or 1, without leading zeros:
    // the 6 units by which the reciprocal is wrong count for 6 / base in the quotient.
    Limbs quotientOf(std::span<const Limb> partial, std::size_t blockLength, std::size_t guard) const
    {
        const std::size_t kept = std::min(blockLength + guard + 1, partial.size());
        const Limbs product = multiplyLimbs(partial.subspan(partial.size() - kept), std::span<const Limb>(limbs).subspan(length - kept));
        if (product.size() <= kept + 1) {
            return {};
        }
        return Limbs(product.begin() + static_cast<std::ptrdiff_t>(kept + 1), product.end());
    }

private:
    std::size_t length;
    Limbs limbs;
};

// A result with one limb more, wrong by less than `doubt` units of this limb, tells the integer part of the exact value
// unless this limb is too close to 0 or to the base.
bool tellsIntegerPart(Limb guardLimb, Limb doubt) noexcept { return guardLimb >= doubt && guardLimb < limbBase - doubt; }

// floor(sqrt(square)) for a square from 1 to base^2 - 1: the double is right to 50 bits, one step makes it right to a unit.
Limb squareRootOfTwoLimbs(Limb high, Limb low) noexcept
{
    const Uint128 square = static_cast<Uint128>(high) * limbBase + low;
    auto root = std::max<Limb>(static_cast<Limb>(std::sqrt(static_cast<double>(square))), 1);
    root = static_cast<Limb>((root + square / root) / 2);
    while (static_cast<Uint128>(root) * root > square) {
        --root;
    }
    while (static_cast<Uint128>(root + 1) * (root + 1) <= square) {
        ++root;
    }
    return root;
}

// |y - base^length / sqrt(D)| <= 2, of length + 1 limbs, for D = number / base^(number.size()) in [1/4, 1); the number has
// 2 length + 2 limbs or more. From yh of h limbs, 2h >= length + 1, Newton's step y = yh + yh (1 - D yh^2) / 2 leaves three
// halves of the square of the relative error.
Limbs approximateInverseRoot(std::span<const Limb> number, std::size_t length)
{
    if (startsByColumns(length)) {
        // base^(2 length + 1) / s, where s = base^(length + 1) sqrt(D).
        Limbs root(length + 1);
        nearbySquareRootByColumns(root, number.last(2 * root.size()));
        Limbs inverse(length + 1);
        nearbyQuotientByColumns(inverse, powerOfBase(2 * length + 1), root);
        return inverse;
    }
    const std::size_t highLength = lengthBeforeStep(length);
    const Limbs high = approximateInverseRoot(number, highLength);
    Limbs square(2 * high.size());
    squareLimbs(square, high);
    const std::span<const Limb> leading = number.last(length + 1);
    Limbs product(leading.size() + square.size());
    multiplyLimbs(product, square, leading);
    return improved(high, length - highLength, high, distanceToPowerOfBase(product, leading.size() + 2 * highLength, 2 * highLength, length + highLength + 2), 2);
}

// The integer part of the square root of `square`, from an estimate a few units off at most. Returns whether nothing remains.
bool correctSquareRoot(Limbs& root, std::span<const Limb> square)
{
    // (r - 1)^2 = r^2 - (2 r - 1) and (r + 1)^2 = r^2 + (2 r + 1).
    const auto twiceRootAnd = [&](bool isMore) {
        Limbs twice = root;
        addInPlace(twice, root);
        isMore ? addInPlace(twice, oneLimb) : subtractInPlace(twice, oneLimb);
        return twice;
    };
    Limbs rootSquared = multiplyLimbs(root, root);
    while (compareLimbs(rootSquared, square) > 0) {
        subtractInPlace(rootSquared, twiceRootAnd(false));
        subtractInPlace(root, oneLimb);
    }
    Limbs remainder(square.begin(), square.end());
    removeLeadingZeros(remainder);
    subtractInPlace(remainder, rootSquared);
    for (Limbs step = twiceRootAnd(true); compareLimbs(remainder, step) >= 0; step = twiceRootAnd(true)) {
        subtractInPlace(remainder, step);
        addInPlace(root, oneLimb);
    }
    return remainder.empty();
}

}

NewtonThresholds measuredNewtonThresholds(VectorRegisters registers) noexcept
{
    switch (registers) {
    case VectorRegisters::Bits256:
        return {450, 800, 2100, 400};
    case VectorRegisters::Bits128:
        return {780, 1600, 3100, 500};
    case VectorRegisters::None:
        break;
    }
    return {1600, 3000, 6000, 800};
}

NewtonThresholds newtonThresholds() noexcept
{
    return {divisionThreshold.load(std::memory_order_relaxed), quotientThreshold.load(std::memory_order_relaxed), squareRootThreshold.load(std::memory_order_relaxed), reciprocalThreshold.load(std::memory_order_relaxed)};
}

void setNewtonThresholds(NewtonThresholds thresholds) noexcept
{
    divisionThreshold.store(thresholds.division, std::memory_order_relaxed);
    quotientThreshold.store(thresholds.quotient, std::memory_order_relaxed);
    squareRootThreshold.store(thresholds.squareRoot, std::memory_order_relaxed);
    reciprocalThreshold.store(thresholds.reciprocal, std::memory_order_relaxed);
}

// The quotient by blocks of half its length, or of the length of the divisor when it is shorter than the quotient, each
// one from a product by the reciprocal of the top limbs of the divisor. The last block needs its own remainder only when
// a limb more does not tell its integer part.
bool divideByNewton(std::span<Limb> quotient, Limbs& remainder, std::span<const Limb> dividend, std::span<const Limb> divisor, Wanted wanted)
{
    const std::size_t quotientLength = quotient.size();
    assert(divisor.size() >= 2 && divisor.back() != 0 && quotientLength == dividend.size() - divisor.size() + 1);
    const bool isLongDivisor = divisor.size() > quotientLength + 2;
    if (isLongDivisor && wanted == Wanted::QuotientAndRemainder) {
        const bool isExact = divideByNewton(quotient, remainder, dividend, divisor, Wanted::Quotient);
        remainder.assign(isExact ? dividend.end() : dividend.begin(), dividend.end());
        if (!isExact) {
            subtractInPlace(remainder, multiplyLimbs(quotient, divisor));
        }
        return isExact;
    }
    // The lower limbs of a long divisor change the quotient by a tiny part of a unit.
    const std::size_t cut = isLongDivisor ? divisor.size() - (quotientLength + 2) : 0;
    const std::size_t divisorLength = divisor.size() - cut;
    const Limb factor = normalizationFactor(divisor.back());
    Limbs normalized(divisorLength);
    [[maybe_unused]] const Limb divisorHigh = multiplyByLimb(normalized, divisor.subspan(cut), factor);
    assert(divisorHigh == 0);
    Limbs scaled(dividend.size() - cut + 1);
    scaled.back() = multiplyByLimb(std::span<Limb>(scaled).first(scaled.size() - 1), dividend.subspan(cut), factor);

    const std::size_t blockCount = quotientLength == 1 ? 1 : std::max<std::size_t>(2, (quotientLength + divisorLength - 1) / divisorLength);
    const std::size_t blockLength = (quotientLength + blockCount - 1) / blockCount;
    const ReciprocalOfDivisor reciprocal(normalized, blockLength);

    // What remains above the current block, below the divisor.
    Limbs running(scaled.begin() + static_cast<std::ptrdiff_t>(quotientLength), scaled.end());
    Limbs partial;
    const auto preparePartial = [&](std::size_t bottom, std::size_t top) {
        running.resize(divisorLength, 0);
        partial.assign(scaled.begin() + static_cast<std::ptrdiff_t>(bottom), scaled.begin() + static_cast<std::ptrdiff_t>(top));
        partial.insert(partial.end(), running.begin(), running.end());
    };
    const std::size_t lastBottom = wanted == Wanted::QuotientAndRemainder ? 0 : std::min(blockLength, quotientLength);
    std::fill(quotient.begin(), quotient.end(), 0);
    std::size_t top = quotientLength;
    while (top > lastBottom) {
        const std::size_t bottom = (top - 1) / blockLength * blockLength;
        preparePartial(bottom, top);
        Limbs blockQuotient = reciprocal.quotientOf(partial, top - bottom, 0);
        correctQuotient(blockQuotient, running, partial, normalized);
        std::copy(blockQuotient.begin(), blockQuotient.end(), quotient.begin() + static_cast<std::ptrdiff_t>(bottom));
        top = bottom;
    }
    if (wanted == Wanted::QuotientAndRemainder) {
        [[maybe_unused]] const std::uint64_t scaleRemainder = divideByWord(running, running, factor);
        assert(scaleRemainder == 0);
        removeLeadingZeros(running);
        remainder = std::move(running);
        return remainder.empty();
    }

    preparePartial(0, top);
    Limbs lastBlock = reciprocal.quotientOf(partial, top, 1);
    lastBlock.resize(std::max(lastBlock.size(), top + 1), 0);
    const Limb guardLimb = lastBlock.front();
    lastBlock.erase(lastBlock.begin());
    removeLeadingZeros(lastBlock);
    const auto addLastBlock = [&] {
        [[maybe_unused]] const Limb overflow = addLimbs(quotient, quotient, lastBlock);
        assert(overflow == 0);
    };
    if (wanted == Wanted::ExactQuotient) {
        if (guardLimb >= limbBase / 2) {
            addInPlace(lastBlock, oneLimb);
        }
        addLastBlock();
        return true;
    }
    if (tellsIntegerPart(guardLimb, 2)) {
        addLastBlock();
        return false;
    }
    if (cut == 0) {
        correctQuotient(lastBlock, running, partial, normalized);
        addLastBlock();
        return running.empty();
    }
    addLastBlock();
    Limbs whole(quotient.begin(), quotient.end());
    removeLeadingZeros(whole);
    correctQuotient(whole, running, dividend, divisor);
    std::fill(std::copy(whole.begin(), whole.end(), quotient.begin()), quotient.end(), 0);
    return running.empty();
}

// With square factor^2 = D base^(2n), D in [1/4, 1), y close to 1 / sqrt(D) and s = D y close to sqrt(D), both to a few
// units of base^-h, 2h >= n + 3: s + y (D - s^2) / 2 gives the root to n + 1 limbs (Karp and Markstein).
bool squareRootByNewton(std::span<Limb> root, std::span<const Limb> square)
{
    const std::size_t length = root.size();
    assert(length >= 6 && square.size() == 2 * length);
    const Limb factor = normalizationFactor(squareRootOfTwoLimbs(square[2 * length - 1], square[2 * length - 2]));
    Limbs number(2 * length);
    [[maybe_unused]] Limb overflow = multiplyByLimb(number, square, factor);
    assert(overflow == 0);
    overflow = multiplyByLimb(number, number, factor);
    assert(overflow == 0);

    const std::size_t halfLength = (length + 4) / 2;
    const Limbs inverse = approximateInverseRoot(number, halfLength);
    Limbs product(2 * halfLength + 2);
    multiplyLimbs(product, std::span<const Limb>(number).last(halfLength + 1), inverse);
    const std::span<const Limb> half = std::span<const Limb>(product).subspan(halfLength + 1);

    Limbs larger = multiplyLimbs(half, half);
    Limbs smaller(number.end() - static_cast<std::ptrdiff_t>(2 * halfLength), number.end());
    const bool isExcess = compareLimbs(larger, smaller) > 0;
    if (!isExcess) {
        std::swap(larger, smaller);
    }
    subtractInPlace(larger, smaller);
    larger.resize(halfLength + 1, 0);
    const Distance distance{isExcess, Limbs(larger.begin() + static_cast<std::ptrdiff_t>(2 * halfLength - length - 2), larger.end())};
    Limbs estimate = improved(half, length + 1 - halfLength, inverse, distance, 2);
    (void)divideByWord(estimate, estimate, factor);

    // The limb below the units, wrong by two units at most.
    const Limb guardLimb = estimate.front();
    estimate.erase(estimate.begin());
    if (estimate.back() == 0 && tellsIntegerPart(guardLimb, 3)) {
        std::copy_n(estimate.begin(), length, root.begin());
        return false;
    }
    removeLeadingZeros(estimate);
    const bool isExact = correctSquareRoot(estimate, square);
    std::fill(std::copy(estimate.begin(), estimate.end(), root.begin()), root.end(), 0);
    return isExact;
}

}
