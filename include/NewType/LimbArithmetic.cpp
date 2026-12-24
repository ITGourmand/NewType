#include "NewType/LimbArithmetic.hpp"

#include <algorithm>
#include <bit>
#include <cassert>

namespace NewType::Internal {

std::size_t significantLength(std::span<const Limb> limbs) noexcept
{
    std::size_t length = limbs.size();
    while (length > 0 && limbs[length - 1] == 0) {
        --length;
    }
    return length;
}

void removeLeadingZeros(Limbs& limbs) noexcept { limbs.resize(significantLength(limbs)); }

bool isZero(std::span<const Limb> limbs) noexcept { return significantLength(limbs) == 0; }

int compareLimbs(std::span<const Limb> left, std::span<const Limb> right) noexcept
{
    const std::size_t leftLength = significantLength(left);
    const std::size_t rightLength = significantLength(right);
    if (leftLength != rightLength) {
        return leftLength < rightLength ? -1 : 1;
    }
    for (std::size_t index = leftLength; index-- > 0;) {
        if (left[index] != right[index]) {
            return left[index] < right[index] ? -1 : 1;
        }
    }
    return 0;
}

Limb addLimbs(std::span<Limb> sum, std::span<const Limb> left, std::span<const Limb> right) noexcept
{
    Limb carry = 0;
    std::size_t index = 0;
    for (; index < right.size(); ++index) {
        sum[index] = addWithCarry(left[index], right[index], carry);
    }
    for (; carry != 0 && index < left.size(); ++index) {
        const Limb total = left[index] + 1;
        carry = total == limbBase;
        sum[index] = carry != 0 ? 0 : total;
    }
    if (sum.data() != left.data()) {
        std::copy(left.begin() + static_cast<std::ptrdiff_t>(index), left.end(), sum.begin() + static_cast<std::ptrdiff_t>(index));
    }
    return carry;
}

Limb subtractLimbs(std::span<Limb> difference, std::span<const Limb> left, std::span<const Limb> right) noexcept
{
    Limb borrow = 0;
    std::size_t index = 0;
    for (; index < right.size(); ++index) {
        difference[index] = subtractWithBorrow(left[index], right[index], borrow);
    }
    for (; borrow != 0 && index < left.size(); ++index) {
        borrow = left[index] == 0;
        difference[index] = borrow != 0 ? limbBase - 1 : left[index] - 1;
    }
    if (difference.data() != left.data()) {
        std::copy(left.begin() + static_cast<std::ptrdiff_t>(index), left.end(), difference.begin() + static_cast<std::ptrdiff_t>(index));
    }
    return borrow;
}

Limb addLimb(std::span<Limb> sum, std::span<const Limb> left, Limb addend) noexcept
{
    const Limb single[1] = {addend};
    if (left.empty()) {
        return addend;
    }
    return addLimbs(sum, left, single);
}

Limb subtractLimb(std::span<Limb> difference, std::span<const Limb> left, Limb subtrahend) noexcept
{
    const Limb single[1] = {subtrahend};
    if (left.empty()) {
        return subtrahend != 0;
    }
    return subtractLimbs(difference, left, single);
}

namespace {

// limb + carry, which is below 2 * 10^18, brought back to a limb. The next carry is `above`, and one more when the sum
// reaches 10^18.
[[gnu::always_inline]] inline Limb normalizedWithCarry(std::uint64_t limb, std::uint64_t above, std::uint64_t& carry) noexcept
{
    const auto excess = static_cast<std::int64_t>(limb + carry - limbBase);
    const std::int64_t isBelow = excess >> 63;
    carry = above + static_cast<std::uint64_t>(isBelow + 1);
    return static_cast<Limb>(excess + (static_cast<std::int64_t>(limbBase) & isBelow));
}

// The multipliers and the divisors below are the ones that programs write: their products with a limb over 10^18 or over
// them take one multiplication.
constexpr std::uint64_t largestSmallWord = std::uint64_t{1} << 30;

Limb multiplyBySmallWord(std::span<Limb> product, std::span<const Limb> factor, std::uint64_t multiplier) noexcept
{
    // floor(2^93 multiplier / 10^18): the quotient of a product is found exactly, or one unit below.
    const std::uint64_t scaledMultiplier = divideByLimbBase(static_cast<Uint128>(multiplier) << 93).quotient;
    std::uint64_t carry = 0;
    for (std::size_t index = 0; index < factor.size(); ++index) {
        const Limb limb = factor[index];
        const std::uint64_t quotient = static_cast<std::uint64_t>((static_cast<Uint128>(limb) * scaledMultiplier) >> 64) >> 29;
        product[index] = normalizedWithCarry(limb * multiplier - quotient * limbBase, quotient, carry);
    }
    return carry;
}

}

// The products are split by independent divisions, so that only an addition links one limb to the next.
Limb multiplyByLimb(std::span<Limb> product, std::span<const Limb> factor, Limb multiplier) noexcept
{
    if (multiplier < largestSmallWord) {
        return multiplyBySmallWord(product, factor, multiplier);
    }
    std::uint64_t carry = 0;
    for (std::size_t index = 0; index < factor.size(); ++index) {
        const WordDivision split = divideByLimbBase(static_cast<Uint128>(factor[index]) * multiplier);
        product[index] = normalizedWithCarry(split.remainder, split.quotient, carry);
    }
    return carry;
}

namespace {

// What 10^18 and its square leave when they are divided by a word.
struct RemaindersOfBase {
    std::uint64_t once;
    std::uint64_t squared;
};

// A divisor from 2 to 2^30: the numbers below 2^62 are divided by it with one multiplication.
class SmallWord {
public:
    explicit SmallWord(std::uint64_t divisor) noexcept
        : divisor_(divisor)
        , shift_(std::bit_width(divisor - 1) - 1)
    {
        // floor(2^(63 + shift) / divisor), first from its 53 upper bits.
        const double inverse = 1.0 / static_cast<double>(divisor);
        auto quotient = static_cast<std::int64_t>(inverse * 0x1p63 * static_cast<double>(std::uint64_t{1} << shift_));
        const std::uint64_t lowBitsOfPower = shift_ == 0 ? std::uint64_t{1} << 63 : 0;
        auto rest = static_cast<std::int64_t>(lowBitsOfPower - static_cast<std::uint64_t>(quotient) * divisor);
        const auto correction = static_cast<std::int64_t>(static_cast<double>(rest) * inverse);
        quotient += correction;
        rest -= correction * static_cast<std::int64_t>(divisor);
        quotient += static_cast<std::int64_t>(rest >= static_cast<std::int64_t>(divisor)) - static_cast<std::int64_t>(rest < 0);
        // Above 2^(64 + shift) / divisor by two units at most: less than what a quotient lacks to be the next one.
        reciprocal_ = 2 * static_cast<std::uint64_t>(quotient) + 2;
        base_ = divide(limbBase);
    }

    // remainder * 10^18 + limb.
    [[nodiscard]] WordDivision next(std::uint64_t remainder, Limb limb) const noexcept
    {
        const WordDivision division = divide(remainder * base_.remainder + limb);
        return {remainder * base_.quotient + division.quotient, division.remainder};
    }
    [[nodiscard]] RemaindersOfBase remaindersOfBase() const noexcept { return {base_.remainder, divide(base_.remainder * base_.remainder).remainder}; }
    // What two more limbs leave.
    [[nodiscard]] std::uint64_t remainderAfter(std::uint64_t remainder, Limb upper, Limb lower, const RemaindersOfBase& base) const noexcept
    {
        const std::uint64_t limbs = divide(upper).remainder * base.once + lower;
        return divide(remainder * base.squared + limbs).remainder;
    }

    static constexpr std::size_t shortestForPairs = 32;
    static constexpr std::size_t shortestRemainderByPairs = 8;

private:
    std::uint64_t divisor_;
    int shift_;
    std::uint64_t reciprocal_;
    // Of 10^18.
    WordDivision base_;

    [[nodiscard]] WordDivision divide(std::uint64_t value) const noexcept
    {
        const std::uint64_t quotient = static_cast<std::uint64_t>((static_cast<Uint128>(value) * reciprocal_) >> 64) >> shift_;
        return {quotient, value - quotient * divisor_};
    }
};

// Any divisor of 64 bits, but those above 2^64 - 10^18 when limbs are taken by pairs.
class AnyWord {
public:
    explicit AnyWord(std::uint64_t divisor) noexcept
        : divisor_(divisor)
    {
    }

    [[nodiscard]] WordDivision next(std::uint64_t remainder, Limb limb) const noexcept { return divideWide(static_cast<Uint128>(remainder) * limbBase + limb, divisor_); }
    [[nodiscard]] RemaindersOfBase remaindersOfBase() const noexcept
    {
        const std::uint64_t once = divideWide(limbBase, divisor_).remainder;
        return {once, divideWide(static_cast<Uint128>(once) * once, divisor_).remainder};
    }
    [[nodiscard]] std::uint64_t remainderAfter(std::uint64_t remainder, Limb upper, Limb lower, const RemaindersOfBase& base) const noexcept
    {
        const Uint128 limbs = static_cast<Uint128>(upper) * base.once + lower;
        return divideWide(static_cast<Uint128>(remainder) * base.squared + limbs, divisor_).remainder;
    }

    static constexpr std::size_t shortestForPairs = 20;
    static constexpr std::size_t shortestRemainderByPairs = 10;
    static constexpr std::uint64_t largestForPairs = ~std::uint64_t{0} - limbBase;

private:
    PreparedDivisor divisor_;
};

template <class Word>
std::uint64_t divideOneByOne(std::span<Limb> quotient, std::span<const Limb> dividend, const Word& divisor) noexcept
{
    std::uint64_t remainder = 0;
    for (std::size_t index = dividend.size(); index-- > 0;) {
        const WordDivision division = divisor.next(remainder, dividend[index]);
        quotient[index] = division.quotient;
        remainder = division.remainder;
    }
    return remainder;
}

// A limb of the quotient waits for the remainder that the limb above leaves. By pairs, the remainder after two limbs is
// found at once, and the next pair begins while the quotients of this one are computed.
template <class Word>
std::uint64_t divideByPairs(std::span<Limb> quotient, std::span<const Limb> dividend, const Word& divisor) noexcept
{
    const std::size_t paired = dividend.size() / 2 * 2;
    const RemaindersOfBase base = divisor.remaindersOfBase();
    std::uint64_t remainder = divideOneByOne(quotient.subspan(paired), dividend.subspan(paired), divisor);
    for (std::size_t index = paired; index != 0; index -= 2) {
        const Limb upper = dividend[index - 1];
        const Limb lower = dividend[index - 2];
        const WordDivision division = divisor.next(remainder, upper);
        quotient[index - 1] = division.quotient;
        quotient[index - 2] = divisor.next(division.remainder, lower).quotient;
        remainder = divisor.remainderAfter(remainder, upper, lower, base);
    }
    return remainder;
}

template <class Word>
std::uint64_t remainderOneByOne(std::span<const Limb> dividend, const Word& divisor) noexcept
{
    std::uint64_t remainder = 0;
    for (std::size_t index = dividend.size(); index-- > 0;) {
        remainder = divisor.next(remainder, dividend[index]).remainder;
    }
    return remainder;
}

template <class Word>
std::uint64_t remainderByPairs(std::span<const Limb> dividend, const Word& divisor) noexcept
{
    const std::size_t paired = dividend.size() / 2 * 2;
    const RemaindersOfBase base = divisor.remaindersOfBase();
    std::uint64_t remainder = remainderOneByOne(dividend.subspan(paired), divisor);
    for (std::size_t index = paired; index != 0; index -= 2) {
        remainder = divisor.remainderAfter(remainder, dividend[index - 1], dividend[index - 2], base);
    }
    return remainder;
}

template <class Word>
std::uint64_t divideByPreparedWord(std::span<Limb> quotient, std::span<const Limb> dividend, const Word& divisor, bool allowsPairs) noexcept
{
    return allowsPairs && dividend.size() >= Word::shortestForPairs ? divideByPairs(quotient, dividend, divisor) : divideOneByOne(quotient, dividend, divisor);
}

template <class Word>
std::uint64_t remainderByPreparedWord(std::span<const Limb> dividend, const Word& divisor, bool allowsPairs) noexcept
{
    return allowsPairs && dividend.size() >= Word::shortestRemainderByPairs ? remainderByPairs(dividend, divisor) : remainderOneByOne(dividend, divisor);
}

}

std::uint64_t divideByWord(std::span<Limb> quotient, std::span<const Limb> dividend, std::uint64_t divisor) noexcept
{
    if (dividend.size() == 1) {
        const Limb single = dividend[0];
        quotient[0] = single / divisor;
        return single % divisor;
    }
    if (divisor > 1 && divisor <= largestSmallWord) {
        return divideByPreparedWord(quotient, dividend, SmallWord(divisor), true);
    }
    return divideByPreparedWord(quotient, dividend, AnyWord(divisor), divisor <= AnyWord::largestForPairs);
}

void addInPlace(Limbs& accumulator, std::span<const Limb> addend)
{
    addend = addend.first(significantLength(addend));
    if (accumulator.size() < addend.size()) {
        accumulator.resize(addend.size(), 0);
    }
    const Limb carry = addLimbs(accumulator, accumulator, addend);
    if (carry != 0) {
        accumulator.push_back(carry);
    }
}

void subtractInPlace(Limbs& accumulator, std::span<const Limb> subtrahend) noexcept
{
    [[maybe_unused]] const Limb borrow = subtractLimbs(accumulator, accumulator, subtrahend.first(significantLength(subtrahend)));
    assert(borrow == 0);
    removeLeadingZeros(accumulator);
}

std::uint64_t remainderByWord(std::span<const Limb> dividend, std::uint64_t divisor) noexcept
{
    if (dividend.size() == 1) {
        return dividend[0] % divisor;
    }
    if (divisor > 1 && divisor <= largestSmallWord) {
        return remainderByPreparedWord(dividend, SmallWord(divisor), true);
    }
    return remainderByPreparedWord(dividend, AnyWord(divisor), divisor <= AnyWord::largestForPairs);
}

}
