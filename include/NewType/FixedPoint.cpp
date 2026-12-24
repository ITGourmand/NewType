#include "NewType/FixedPoint.hpp"

#include "NewType/ColumnDivision.hpp"
#include "NewType/Magnitude.hpp"
#include "NewType/Multiplication.hpp"

namespace NewType::Internal {

namespace {

// Covers the rounding of a few operations on doubles.
constexpr double roundingMargin = 1 + 1e-12;

}

static_assert(FixedPoint::mostPlaces < longestColumn);

FixedPoint::FixedPoint(std::size_t places, Limb whole, Limb fraction) noexcept
    : places_(places)
{
    std::fill_n(limbs_.begin(), places, 0);
    limbs_[places] = fraction;
    limbs_[places + 1] = whole;
}

FixedPoint FixedPoint::of(const Magnitude& magnitude, std::int64_t power, std::size_t places) noexcept
{
    FixedPoint result;
    result.places_ = places;
    if (magnitude.isZero()) {
        std::fill_n(result.limbs_.begin(), places + 2, 0);
        return result;
    }
    // The limb below the last place too, for the digits that the shift inside the limbs brings up.
    const std::int64_t lowest = -static_cast<std::int64_t>(places) - 1 - floorDiv(power, digitsPerLimb);
    const std::span<Limb> written(result.limbs_.data(), places + 2);
    for (std::size_t index = 0; index < written.size(); ++index) {
        written[index] = magnitude.limbAt(lowest + static_cast<std::int64_t>(index));
    }
    if (const std::int64_t digits = floorMod(power, digitsPerLimb); digits != 0) {
        [[maybe_unused]] const Limb overflow = multiplyByLimb(written, written, powerOfTenAsUint64(static_cast<unsigned>(digits)));
        assert(overflow == 0);
    }
    result.uncertainty_ = written[0] != 0 || magnitude.lowestPosition() < lowest ? 1 : 0;
    return result;
}

FixedPoint FixedPoint::cutTo(std::size_t places) const noexcept
{
    assert(places <= places_);
    if (places == places_) {
        return *this;
    }
    FixedPoint result;
    result.places_ = places;
    std::copy_n(limbs_.begin() + static_cast<std::ptrdiff_t>(1 + places_ - places), places + 1, result.limbs_.begin() + 1);
    result.uncertainty_ = 1 + uncertainty_ * 1e-18 * roundingMargin;
    return result;
}

FixedPoint FixedPoint::digitsTo(std::size_t places) const noexcept
{
    FixedPoint result;
    result.places_ = places;
    const std::size_t kept = std::min(places, places_) + 1;
    std::fill_n(result.limbs_.begin() + 1, places + 1 - kept, 0);
    std::copy_n(limbs_.begin() + static_cast<std::ptrdiff_t>(places_ + 2 - kept), kept, result.limbs_.begin() + static_cast<std::ptrdiff_t>(places + 2 - kept));
    return result;
}

double FixedPoint::unitsFrom(const FixedPoint& other) const noexcept
{
    const FixedPoint distance = *this < other ? other - *this : *this - other;
    double units = 0;
    for (std::size_t index = places_ + 2; index-- > 1;) {
        units = units * 1e18 + static_cast<double>(distance.limbs_[index]);
    }
    return (units + distance.uncertainty_) * roundingMargin;
}

Ball FixedPoint::toBall(std::int64_t power, std::int64_t digits, bool isNegative) const
{
    const std::int64_t shift = floorMod(power, digitsPerLimb);
    std::array<Limb, mostPlaces + 2> shifted;
    const std::span<Limb> low(shifted.data(), places_ + 1);
    shifted[places_ + 1] = multiplyByLimb(low, limbs(), powerOfTenAsUint64(static_cast<unsigned>(shift)));
    const std::int64_t position = floorDiv(power, digitsPerLimb) - static_cast<std::int64_t>(places_);

    ErrorBound radius(uncertainty_, power - static_cast<std::int64_t>(places_) * digitsPerLimb);
    const std::size_t length = significantLength({shifted.data(), places_ + 2});
    if (length == 0) {
        return Ball(Value(), radius);
    }
    // The limbs below the digits asked for would only slow down what follows.
    const std::int64_t surplus = static_cast<std::int64_t>(length - 1) * digitsPerLimb + digitCount(shifted[length - 1]) - digits - 1;
    const std::size_t dropped = surplus < digitsPerLimb ? 0 : std::min(static_cast<std::size_t>(surplus / digitsPerLimb), length - 1);
    if (dropped != 0) {
        radius = radius + ErrorBound::powerOfTen((position + static_cast<std::int64_t>(dropped)) * digitsPerLimb);
    }
    return Ball(Value(isNegative, Magnitude::fromFewLimbs(position + static_cast<std::int64_t>(dropped), {shifted.data() + dropped, length - dropped})), radius);
}

FixedPoint operator+(const FixedPoint& left, const FixedPoint& right) noexcept
{
    assert(left.places_ == right.places_);
    FixedPoint sum;
    sum.places_ = left.places_;
    [[maybe_unused]] const Limb carry = addLimbs(sum.limbs(), left.limbs(), right.limbs());
    assert(carry == 0);
    sum.uncertainty_ = (left.uncertainty_ + right.uncertainty_) * roundingMargin;
    return sum;
}

FixedPoint operator-(const FixedPoint& left, const FixedPoint& right) noexcept
{
    assert(left.places_ == right.places_);
    FixedPoint difference;
    difference.places_ = left.places_;
    [[maybe_unused]] const Limb borrow = subtractLimbs(difference.limbs(), left.limbs(), right.limbs());
    assert(borrow == 0);
    difference.uncertainty_ = (left.uncertainty_ + right.uncertainty_) * roundingMargin;
    return difference;
}

FixedPoint operator*(const FixedPoint& left, const FixedPoint& right) noexcept
{
    assert(left.places_ == right.places_ && left.places_ >= 2);
    FixedPoint product;
    product.places_ = left.places_;
    multiplyHigh(product.limbs_.data(), left.limbs().data(), right.limbs().data(), left.places_ + 1);
    product.uncertainty_ = (left.above() * right.uncertainty_ + right.above() * left.uncertainty_ + left.uncertainty_ * right.uncertainty_ * 1e-36 + static_cast<double>(left.places_ + 1)) * roundingMargin;
    return product;
}

FixedPoint FixedPoint::squared() const noexcept
{
    assert(places_ >= 2);
    FixedPoint square;
    square.places_ = places_;
    squareHigh(square.limbs_.data(), limbs().data(), places_ + 1);
    square.uncertainty_ = ((2 * above() + uncertainty_ * 1e-36) * uncertainty_ + static_cast<double>(places_ + 1)) * roundingMargin;
    return square;
}

FixedPoint FixedPoint::squareRoot() const noexcept
{
    assert(places_ >= 2 && whole() == 0 && fraction() != 0);
    std::array<Limb, 2 * mostPlaces> square;
    std::fill_n(square.begin(), places_, 0);
    std::copy_n(limbs().begin(), places_, square.begin() + static_cast<std::ptrdiff_t>(places_));
    FixedPoint root;
    root.places_ = places_;
    nearbySquareRootByColumns(root.limbs().first(places_), {square.data(), 2 * places_});
    root.limbs().back() = 0;
    // |sqrt(x) - sqrt(y)| = |x - y| / (sqrt(x) + sqrt(y)), and the first digits give sqrt(x) to one unit of 10^-18.
    root.uncertainty_ = uncertainty_ / (static_cast<double>(root.fraction()) * 1e-18) * roundingMargin + 1;
    return root;
}

FixedPoint operator*(const FixedPoint& left, Limb factor) noexcept
{
    FixedPoint product;
    product.places_ = left.places_;
    [[maybe_unused]] const Limb overflow = multiplyByLimb(product.limbs(), left.limbs(), factor);
    assert(overflow == 0);
    product.uncertainty_ = left.uncertainty_ * static_cast<double>(factor) * roundingMargin;
    return product;
}

FixedPoint operator/(const FixedPoint& dividend, Limb divisor) noexcept
{
    FixedPoint quotient;
    quotient.places_ = dividend.places_;
    (void)divideByWord(quotient.limbs(), dividend.limbs(), divisor);
    quotient.uncertainty_ = dividend.uncertainty_ / static_cast<double>(divisor) * roundingMargin + 1;
    return quotient;
}

FixedPoint operator/(const FixedPoint& dividend, const FixedPoint& divisor) noexcept
{
    const std::size_t places = dividend.places_;
    assert(places == divisor.places_ && places >= 2);
    const std::span<const Limb> divisorLimbs = divisor.limbs().first(significantLength(divisor.limbs()));
    std::array<Limb, 2 * FixedPoint::mostPlaces + 1> scaledDividend;
    std::fill_n(scaledDividend.begin(), places, 0);
    std::copy_n(dividend.limbs().begin(), places + 1, scaledDividend.begin() + static_cast<std::ptrdiff_t>(places));

    FixedPoint quotient;
    quotient.places_ = places;
    nearbyQuotientByColumns(quotient.limbs(), {scaledDividend.data(), places + quotient.limbs().size()}, divisorLimbs);
    // |a / b - (a + x) / (b + y)| <= (|x| + |a / b| |y|) / (b + y), and b + y is above 0.99 b.
    const double divisorBelow = divisor.above() * 0.99;
    quotient.uncertainty_ = (dividend.uncertainty_ + quotient.above() * divisor.uncertainty_) / divisorBelow * roundingMargin + 1;
    return quotient;
}

FixedPoint FixedPoint::halved(int times) const noexcept
{
    FixedPoint result;
    result.places_ = places_;
    const Limb mask = (Limb{1} << times) - 1;
    Limb remainder = 0;
    for (std::size_t index = places_ + 2; index-- > 1;) {
        const Uint128 dividend = static_cast<Uint128>(remainder) * limbBase + limbs_[index];
        result.limbs_[index] = static_cast<Limb>(dividend >> times);
        remainder = static_cast<Limb>(dividend) & mask;
    }
    result.uncertainty_ = uncertainty_ / static_cast<double>(mask + 1) * roundingMargin + 1;
    return result;
}

FixedPointSum::FixedPointSum(const FixedPoint& first) noexcept
    : places_(first.places_)
    , uncertainty_(first.uncertainty_)
{
    std::copy_n(first.limbs_.begin() + 1, places_ + 1, columns_.begin());
}

void FixedPointSum::add(const FixedPoint& number, Limb factor) noexcept
{
    assert(number.places_ == places_ && factor <= largestFactor);
    for (std::size_t index = 0; index <= places_; ++index) {
        columns_[index] += static_cast<Int128>(static_cast<Uint128>(number.limbs_[index + 1]) * factor);
    }
    uncertainty_ += number.uncertainty_ * static_cast<double>(factor);
}

void FixedPointSum::subtract(const FixedPoint& number, Limb factor) noexcept
{
    assert(number.places_ == places_ && factor <= largestFactor);
    for (std::size_t index = 0; index <= places_; ++index) {
        columns_[index] -= static_cast<Int128>(static_cast<Uint128>(number.limbs_[index + 1]) * factor);
    }
    uncertainty_ += number.uncertainty_ * static_cast<double>(factor);
}

FixedPoint FixedPointSum::value() const noexcept
{
    // Every column is above -2 B^2, B being the base: with that much more, it is divided as an unsigned number. It is
    // taken back as two units two columns above.
    static_assert(mostTerms * largestFactor < 2 * limbBase);
    constexpr Int128 raise = static_cast<Int128>(2 * limbBase) * limbBase;
    FixedPoint result;
    result.places_ = places_;
    Limb pending = 2 * limbBase;
    Limb carry = 0;
    for (std::size_t index = 0; index <= places_; ++index) {
        const WordDivision split = divideByLimbBase(static_cast<Uint128>(columns_[index] + raise));
        const Limb total = split.remainder + pending + carry;
        const Limb quotient = total / limbBase;
        result.limbs_[index + 1] = total - quotient * limbBase;
        carry = quotient - 2;
        pending = split.quotient;
    }
    assert(pending + carry == 2 * limbBase);
    result.uncertainty_ = uncertainty_ * roundingMargin;
    return result;
}

}
