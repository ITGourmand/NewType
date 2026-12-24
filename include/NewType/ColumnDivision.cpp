#include "NewType/ColumnDivision.hpp"

#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>

namespace NewType::Internal {

namespace {

using SignedDigit = std::int64_t;

constexpr auto signedLimbBase = static_cast<SignedDigit>(limbBase);
// The digits stay below 0.94 10^18 in size, but the first ones, below 10^18: this many products add up in 127 bits.
constexpr std::size_t productsInASum = 128;

const SignedDigit* digitsOf(std::span<const Limb> limbs) noexcept { return reinterpret_cast<const SignedDigit*>(limbs.data()); }

// The sum of rising[i] * falling[-i] for i below count, at most productsInASum.
[[gnu::always_inline]] inline Int128 sumOfProducts(const SignedDigit* rising, const SignedDigit* falling, std::size_t count) noexcept
{
    Int128 sum = 0;
    std::size_t left = count;
    for (; left >= 4; left -= 4) {
        sum += static_cast<Int128>(rising[0]) * falling[0];
        sum += static_cast<Int128>(rising[1]) * falling[-1];
        sum += static_cast<Int128>(rising[2]) * falling[-2];
        sum += static_cast<Int128>(rising[3]) * falling[-3];
        rising += 4;
        falling -= 4;
    }
    for (; left != 0; --left) {
        sum += static_cast<Int128>(*rising++) * *falling--;
    }
    return sum;
}

// value / 10^18 within 52 units.
[[gnu::always_inline]] inline Int128 nearlyOverLimbBase(Int128 value) noexcept
{
    constexpr auto factor = static_cast<std::int64_t>((Uint128{1} << 122) / limbBase);
    return (static_cast<Int128>(static_cast<std::int64_t>(value >> 64)) * factor) >> 58;
}

// Added to a number of 127 bits, this multiple of 10^18 makes it positive.
constexpr Uint128 raisedQuotient = (Uint128{1} << 127) / limbBase;
Uint128 raised(Int128 value) noexcept { return static_cast<Uint128>(value) + raisedQuotient * limbBase; }

struct FloorDivision {
    Int128 quotient;
    Limb remainder;
};

FloorDivision floorDivideByLimbBase(Int128 value) noexcept
{
    const WideDivision division = divideAnyByLimbBase(raised(value));
    return {static_cast<Int128>(division.quotient - raisedQuotient), division.remainder};
}

// floor(2^bits value / 10^18), for up to 59 bits.
template <int bits>
Int128 scaledOverLimbBase(Int128 value) noexcept
{
    return static_cast<Int128>(scaledByLimbBaseReciprocal(raised(value)) >> (59 - bits)) - static_cast<Int128>(raisedQuotient << bits);
}

// What is left to divide, read from the column of the next digit on: `high` holds this column and those above it, `middle`
// and `low` the two below, not reduced.
struct Rest {
    Int128 high = 0;
    Int128 middle = 0;
    Int128 low = 0;

    void subtractLeadingProducts(SignedDigit digit, SignedDigit first, SignedDigit second, SignedDigit third) noexcept
    {
        high -= static_cast<Int128>(digit) * first;
        middle -= static_cast<Int128>(digit) * second;
        low -= static_cast<Int128>(digit) * third;
    }
    // To the next column, `low` being left to compute. The high column wraps around, and is right once it is added up.
    void moveDown() noexcept
    {
        high = static_cast<Int128>(static_cast<Uint128>(high) * limbBase + static_cast<Uint128>(middle));
        middle = low;
        low = 0;
    }
};

// column -= the products of rising[i] * falling[-i] for i below count, the carries going to the column above.
[[gnu::always_inline]] inline void subtractProducts(Int128& column, Int128& above, const SignedDigit* rising, const SignedDigit* falling, std::size_t count) noexcept
{
    for (; count > productsInASum; count -= productsInASum) [[unlikely]] {
        column -= sumOfProducts(rising, falling, productsInASum);
        const Int128 carry = nearlyOverLimbBase(column);
        column -= carry * signedLimbBase;
        above += carry;
        rising += productsInASum;
        falling -= productsInASum;
    }
    column -= sumOfProducts(rising, falling, count);
}

// column -= the products digits[i] * digits[index - i] for i from first to index - first.
[[gnu::always_inline]] inline void subtractSquares(Int128& column, Int128& above, const SignedDigit* digits, std::size_t index, std::size_t first) noexcept
{
    constexpr std::size_t pairsInASum = productsInASum / 2;
    if (index < 2 * first) {
        return;
    }
    std::size_t pairs = (index + 1) / 2 - first;
    const SignedDigit* rising = digits + first;
    const SignedDigit* falling = digits + (index - first);
    for (; pairs > pairsInASum; pairs -= pairsInASum) [[unlikely]] {
        column -= 2 * sumOfProducts(rising, falling, pairsInASum);
        const Int128 carry = nearlyOverLimbBase(column);
        column -= carry * signedLimbBase;
        above += carry;
        rising += pairsInASum;
        falling -= pairsInASum;
    }
    column -= 2 * sumOfProducts(rising, falling, pairs);
    if (index % 2 == 0) {
        column -= static_cast<Int128>(digits[index / 2]) * digits[index / 2];
    }
}

// With as many units in the highest column of a divisor, the carry of the column below may be some tens of them off.
constexpr std::uint64_t fewestUnits = 4096;

// Divides what is left by first + second / B + third / B^2, where B = 10^18, to the nearest integer. The estimate is less
// than a unit off: half a unit for the rounding, a sixth for the bits left out of the dividend, a fifth for those left out
// of the reciprocal, a twentieth for the carries of the low columns.
class DigitEstimator {
public:
    // first >= 1, below 2^61, second and third below B.
    DigitEstimator(std::uint64_t first, std::uint64_t second, std::uint64_t third) noexcept
        : isFirstSmall_(first < fewestUnits)
    {
        // The 64 highest bits, or one or two units less: first 2^n + second 2^n / B + third 2^n / B^2.
        constexpr auto reciprocalOfLimbBase = static_cast<std::uint64_t>((Uint128{1} << 123) / limbBase);
        const int normalization = std::countl_zero(first);
        std::uint64_t divisor = (first << normalization) + (static_cast<std::uint64_t>((static_cast<Uint128>(16 * second) * reciprocalOfLimbBase) >> 64) >> (63 - normalization));
        if (isFirstSmall_) {
            divisor += (third >> 40) * 1361 >> (90 - normalization);
        }
        reciprocal_ = static_cast<std::int64_t>(((Uint128{1} << 126) - 1) / divisor);
        shift_ = 61 - normalization + (isFirstSmall_ ? fractionBits : 0);
    }

    [[nodiscard]] SignedDigit nearestDigit(const Rest& rest) const noexcept
    {
        constexpr Int128 rounding = static_cast<Int128>(19) << 60;
        const std::int64_t leading = isFirstSmall_ ? preciseLeadingBitsOf(rest) : static_cast<std::int64_t>((rest.high + nearlyOverLimbBase(rest.middle)) >> shift_);
        return static_cast<SignedDigit>((static_cast<Int128>(leading) * reciprocal_ + rounding) >> 65);
    }

private:
    static constexpr int fractionBits = 10;

    bool isFirstSmall_;
    int shift_;
    std::int64_t reciprocal_;

    [[nodiscard]] std::int64_t preciseLeadingBitsOf(const Rest& rest) const noexcept
    {
        const Int128 middle = scaledOverLimbBase<fractionBits>(rest.middle + nearlyOverLimbBase(rest.low));
        return static_cast<std::int64_t>((rest.high * (Int128{1} << fractionBits) + middle) >> shift_);
    }
};

// The digits with their signs, minus one when they make a number that is one too high, become limbs.
void settleDigits(std::span<Limb> digits, bool isOneTooHigh) noexcept
{
    SignedDigit carry = isOneTooHigh ? -1 : 0;
    for (Limb& digit : digits) {
        // Half of the digits are negative: no branch depends on it.
        const SignedDigit total = static_cast<SignedDigit>(digit) + carry;
        carry = (total >> 63) + static_cast<SignedDigit>(total >= signedLimbBase);
        digit = static_cast<Limb>(total - carry * signedLimbBase);
    }
    assert(carry >= 0);
    if (carry != 0) {
        // The next integer would take one limb more.
        std::fill(digits.begin(), digits.end(), limbBase - 1);
    }
}

struct WholeRest {
    bool isNegative;
    bool isZero;
};

// Computes all the columns of what is left, `subtractFrom` writing one of the low ones: low = subtractFrom(index, column,
// above). write(index, limb) receives the limbs, but the top one, which is returned as `top`.
template <class LowColumn, class Write>
WholeRest wholeRestOf(const Rest& rest, std::size_t length, LowColumn&& lowColumn, Write&& write, Int128& top) noexcept
{
    Int128 carry = 0;
    bool isZero = true;
    const auto settle = [&](std::size_t index, Int128 column, Int128 above) {
        const FloorDivision division = floorDivideByLimbBase(column + carry);
        carry = division.quotient + above;
        isZero = isZero && division.remainder == 0;
        write(index, division.remainder);
    };
    for (std::size_t index = 0; index + 3 < length; ++index) {
        Int128 column = 0;
        Int128 above = 0;
        lowColumn(index, column, above);
        settle(index, column, above);
    }
    if (length >= 3) {
        settle(length - 3, rest.low, 0);
    }
    settle(length - 2, rest.middle, 0);
    top = rest.high + carry;
    return {top < 0, isZero && top == 0};
}

// The sign of what is left is that of its three highest columns, unless these are nearly zero.
enum class Sign {
    Negative,
    Positive,
    Unknown,
};

Sign signFromTheTop(const Rest& rest, std::size_t productsInTheLowColumns) noexcept
{
    const Int128 size = static_cast<Int128>(static_cast<Uint128>(rest.high) * limbBase + static_cast<Uint128>(rest.middle)) + nearlyOverLimbBase(rest.low);
    const auto margin = static_cast<Int128>(2 * productsInTheLowColumns + 128);
    return size > margin ? Sign::Positive : (size < -margin ? Sign::Negative : Sign::Unknown);
}

class ColumnDivision {
public:
    ColumnDivision(std::span<Limb> quotient, std::span<const Limb> dividend, std::span<const Limb> divisor) noexcept
        : quotient_(quotient)
        , dividend_(dividend)
        , divisor_(divisor)
    {
        const std::size_t length = divisor.size();
        assert(length >= 2 && divisor.back() != 0 && !quotient.empty());
        assert(dividend.size() - length <= quotient.size() && quotient.size() <= dividend.size() - length + 1);
        const auto dividendLimb = [&](std::size_t indexFromTheTop) { return indexFromTheTop < dividend.size() ? dividend[dividend.size() - 1 - indexFromTheTop] : 0; };
        std::size_t read = 0;
        rest_.high = static_cast<Int128>(dividendLimb(read++));
        if (quotient.size() == dividend.size() - length) {
            rest_.high = rest_.high * signedLimbBase + static_cast<Int128>(dividendLimb(read++));
        }
        rest_.middle = static_cast<Int128>(dividendLimb(read));
        rest_.low = static_cast<Int128>(dividendLimb(read + 1));

        const Limb third = length >= 3 ? divisor[length - 3] : 0;
        const auto first = static_cast<SignedDigit>(divisor[length - 1]);
        const auto second = static_cast<SignedDigit>(divisor[length - 2]);
        const DigitEstimator estimator(divisor[length - 1], divisor[length - 2], third);
        auto* const digits = reinterpret_cast<SignedDigit*>(quotient.data());
        for (std::size_t index = quotient.size(); index-- > 0;) {
            const SignedDigit digit = estimator.nearestDigit(rest_);
            digits[index] = digit;
            rest_.subtractLeadingProducts(digit, first, second, static_cast<SignedDigit>(third));
            if (index == 0) {
                break;
            }
            rest_.moveDown();
            // The digits from `index` on meet the limbs of the divisor below its three top ones.
            if (const std::size_t column = index + length; column >= 4) {
                rest_.low = static_cast<Int128>(dividend[column - 4]);
                if (length >= 4) {
                    subtractProducts(rest_.low, rest_.middle, digits + index, digitsOf(divisor) + (length - 4), std::min(quotient.size() - index, length - 3));
                }
            }
        }
    }

    // The quotient is right within a unit before one of these functions is called.
    void settle() noexcept { settleDigits(quotient_, false); }

    [[nodiscard]] bool settleExactly() noexcept
    {
        const Sign sign = signFromTheTop(rest_, std::min(quotient_.size(), divisor_.size()));
        if (sign != Sign::Unknown) {
            settleDigits(quotient_, sign == Sign::Negative);
            return false;
        }
        Int128 top = 0;
        const WholeRest whole = computeWholeRest([](std::size_t, Limb) {}, top);
        settleDigits(quotient_, whole.isNegative);
        return whole.isZero;
    }

    void settleWithRemainder(std::span<Limb> remainder) noexcept
    {
        Int128 top = 0;
        const WholeRest whole = computeWholeRest([&](std::size_t index, Limb limb) { remainder[index] = limb; }, top);
        settleDigits(quotient_, whole.isNegative);
        const std::span<Limb> lowLimbs = remainder.first(remainder.size() - 1);
        if (whole.isNegative) {
            top += static_cast<Int128>(divisor_.back()) + static_cast<Int128>(addLimbs(lowLimbs, lowLimbs, divisor_.first(lowLimbs.size())));
        }
        assert(top >= 0 && top <= static_cast<Int128>(divisor_.back()));
        remainder.back() = static_cast<Limb>(top);
    }

private:
    std::span<Limb> quotient_;
    std::span<const Limb> dividend_;
    std::span<const Limb> divisor_;
    Rest rest_;

    template <class Write>
    [[nodiscard]] WholeRest computeWholeRest(Write&& write, Int128& top) const noexcept
    {
        const auto lowColumn = [&](std::size_t index, Int128& column, Int128& above) {
            column = static_cast<Int128>(dividend_[index]);
            subtractProducts(column, above, digitsOf(quotient_), digitsOf(divisor_) + index, std::min(index + 1, quotient_.size()));
        };
        return wholeRestOf(rest_, divisor_.size(), lowColumn, write, top);
    }
};

double toDouble(Uint128 value) noexcept { return static_cast<double>(static_cast<std::uint64_t>(value >> 64)) * 0x1p64 + static_cast<double>(static_cast<std::uint64_t>(value)); }
double toDouble(Int128 value) noexcept { return value < 0 ? -toDouble(static_cast<Uint128>(-value)) : toDouble(static_cast<Uint128>(value)); }

}

Limb squareRootOfTwoLimbs(Uint128 square) noexcept
{
    // A double is right to 53 bits: what is left gives the others.
    const double estimate = std::sqrt(toDouble(square));
    auto root = static_cast<std::int64_t>(estimate);
    const auto rest = static_cast<Int128>(square - static_cast<Uint128>(root) * static_cast<Uint128>(root));
    root += std::llround(static_cast<double>(static_cast<std::int64_t>(rest >> 16)) * 0x1p16 / (2 * estimate));
    while (static_cast<Uint128>(root) * static_cast<Uint128>(root) > square) {
        --root;
    }
    while (static_cast<Uint128>(root + 1) * static_cast<Uint128>(root + 1) <= square) {
        ++root;
    }
    return static_cast<Limb>(root);
}

namespace {

class ColumnSquareRoot {
public:
    ColumnSquareRoot(std::span<Limb> root, std::span<const Limb> square) noexcept
        : root_(root)
        , square_(square)
    {
        const std::size_t length = root.size();
        assert(length >= 1 && square.size() == 2 * length);
        auto* const digits = reinterpret_cast<SignedDigit*>(root.data());
        const Uint128 top = static_cast<Uint128>(square[2 * length - 1]) * limbBase + square[2 * length - 2];
        assert(top != 0);
        const Limb first = squareRootOfTwoLimbs(top);
        root[length - 1] = first;
        const Uint128 topRest = top - static_cast<Uint128>(first) * first;
        if (length == 1) {
            rest_.high = static_cast<Int128>(topRest);
            return;
        }
        rest_.high = static_cast<Int128>(topRest * limbBase + square[2 * length - 3]);
        rest_.middle = static_cast<Int128>(square[2 * length - 4]);
        rest_.low = length >= 3 ? static_cast<Int128>(square[2 * length - 5]) : 0;

        // The second digit y solves 2 first y + y^2 / B = rest: a double gives its first 50 bits, and what is left once they
        // are taken away gives the others.
        const auto twiceFirst = static_cast<SignedDigit>(2 * first);
        const double linear = toDouble(static_cast<Uint128>(rest_.high)) / static_cast<double>(twiceFirst);
        const auto estimate = std::min(signedLimbBase, static_cast<SignedDigit>(2 * linear / (1 + std::sqrt(1 + 2 * linear / (static_cast<double>(first) * 1e18)))));
        rest_.high -= static_cast<Int128>(estimate) * twiceFirst;
        rest_.middle -= static_cast<Int128>(estimate) * estimate;
        const double left = first >= fewestUnits ? toDouble(rest_.high + nearlyOverLimbBase(rest_.middle)) : toDouble(rest_.high * signedLimbBase + rest_.middle) * 1e-18;
        const std::int64_t correction = std::llround(left / (static_cast<double>(twiceFirst) + 2e-18 * static_cast<double>(estimate)));
        rest_.high -= static_cast<Int128>(correction) * twiceFirst;
        rest_.middle -= static_cast<Int128>(correction) * (2 * static_cast<Int128>(estimate) + correction);
        const SignedDigit second = estimate + correction;
        digits[length - 2] = second;
        if (length == 2) {
            return;
        }

        DigitEstimator estimator = estimatorFor(static_cast<SignedDigit>(first), second, 0);
        for (std::size_t index = length - 2; index-- > 0;) {
            // The digits above `index` make the columns down to the third one below.
            rest_.moveDown();
            if (const std::size_t column = index + length; column >= 3) {
                rest_.low = static_cast<Int128>(square[column - 3]);
                if (length >= 4) {
                    subtractSquares(rest_.low, rest_.middle, digits, column - 3, index + 1);
                }
            }
            const SignedDigit digit = estimator.nearestDigit(rest_);
            digits[index] = digit;
            rest_.high -= static_cast<Int128>(digit) * twiceFirst;
            rest_.middle -= static_cast<Int128>(digit) * second * 2;
            if (index == length - 3) {
                rest_.low -= static_cast<Int128>(digit) * digit;
                if (first < fewestUnits) {
                    estimator = estimatorFor(static_cast<SignedDigit>(first), second, digit);
                }
            } else {
                rest_.low -= static_cast<Int128>(digit) * digits[length - 3] * 2;
            }
        }
    }

    // The root is right within a unit before one of these functions is called.
    void settle() noexcept { settleDigits(root_, false); }

    [[nodiscard]] bool settleExactly() noexcept
    {
        if (root_.size() == 1) {
            return rest_.high == 0;
        }
        const Sign sign = signFromTheTop(rest_, 2 * root_.size());
        if (sign != Sign::Unknown) {
            settleDigits(root_, sign == Sign::Negative);
            return false;
        }
        const auto lowColumn = [&](std::size_t index, Int128& column, Int128& above) {
            column = static_cast<Int128>(square_[index]);
            subtractSquares(column, above, digitsOf(root_), index, 0);
        };
        Int128 top = 0;
        const WholeRest whole = wholeRestOf(rest_, root_.size(), lowColumn, [](std::size_t, Limb) {}, top);
        settleDigits(root_, whole.isNegative);
        return whole.isZero;
    }

private:
    std::span<Limb> root_;
    std::span<const Limb> square_;
    Rest rest_;

    // For divisions by twice the root, whose first digits are given.
    [[nodiscard]] static DigitEstimator estimatorFor(SignedDigit first, SignedDigit second, SignedDigit third) noexcept
    {
        const auto carryOf = [](SignedDigit value) { return value >= 0 ? value / signedLimbBase : -((signedLimbBase - 1 - value) / signedLimbBase); };
        const SignedDigit carryOfThird = carryOf(2 * third);
        const SignedDigit twiceSecond = 2 * second + carryOfThird;
        const SignedDigit carryOfSecond = carryOf(twiceSecond);
        return {static_cast<std::uint64_t>(2 * first + carryOfSecond), static_cast<std::uint64_t>(twiceSecond - carryOfSecond * signedLimbBase), static_cast<std::uint64_t>(2 * third - carryOfThird * signedLimbBase)};
    }
};

}

void divideByColumns(std::span<Limb> quotient, std::span<Limb> remainder, std::span<const Limb> dividend, std::span<const Limb> divisor) noexcept
{
    assert(remainder.size() == divisor.size());
    ColumnDivision(quotient, dividend, divisor).settleWithRemainder(remainder);
}

bool quotientByColumns(std::span<Limb> quotient, std::span<const Limb> dividend, std::span<const Limb> divisor) noexcept { return ColumnDivision(quotient, dividend, divisor).settleExactly(); }

void nearbyQuotientByColumns(std::span<Limb> quotient, std::span<const Limb> dividend, std::span<const Limb> divisor) noexcept { ColumnDivision(quotient, dividend, divisor).settle(); }

bool squareRootByColumns(std::span<Limb> root, std::span<const Limb> square) noexcept { return ColumnSquareRoot(root, square).settleExactly(); }

void nearbySquareRootByColumns(std::span<Limb> root, std::span<const Limb> square) noexcept { ColumnSquareRoot(root, square).settle(); }

}
