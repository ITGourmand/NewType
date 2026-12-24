#pragma once

#include "NewType/Ball.hpp"
#include "NewType/LimbArithmetic.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>

namespace NewType::Internal {

// A real number from 0 to 10^18, not included, known to some limbs after the point, which live in the object. The
// operations cut their results and count what may be missing: the exact number is within uncertainty() units of the
// last place. Two operands have as many places, and the caller sees to it that the results stay in the range.
class FixedPoint {
public:
    // Limbs after the point.
    static constexpr std::size_t mostPlaces = 240;

    FixedPoint() noexcept = default;
    // whole + fraction / 10^18, both below 10^18.
    FixedPoint(std::size_t places, Limb whole, Limb fraction = 0) noexcept;
    FixedPoint(const FixedPoint& other) noexcept { *this = other; }
    FixedPoint& operator=(const FixedPoint& other) noexcept
    {
        places_ = other.places_;
        uncertainty_ = other.uncertainty_;
        std::copy_n(other.limbs_.begin() + 1, places_ + 1, limbs_.begin() + 1);
        return *this;
    }
    // magnitude * 10^power.
    [[nodiscard]] static FixedPoint of(const Magnitude& magnitude, std::int64_t power, std::size_t places) noexcept;

    [[nodiscard]] std::size_t places() const noexcept { return places_; }
    [[nodiscard]] double uncertainty() const noexcept { return uncertainty_; }
    void addUncertainty(double units) noexcept { uncertainty_ += units; }
    [[nodiscard]] Limb whole() const noexcept { return limbs_[places_ + 1]; }
    // The first eighteen digits after the point.
    [[nodiscard]] Limb fraction() const noexcept { return limbs_[places_]; }
    // The number that the digits make, as a double, and a double that is certainly not below it.
    [[nodiscard]] double approximation() const noexcept { return static_cast<double>(whole()) + (static_cast<double>(fraction()) + static_cast<double>(limbs_[places_ - 1]) * 1e-18) * 1e-18; }
    [[nodiscard]] double above() const noexcept { return (static_cast<double>(whole()) + static_cast<double>(fraction() + 1) * 1e-18) * (1 + 1e-15); }
    [[nodiscard]] FixedPoint cutTo(std::size_t places) const noexcept;
    // The number that the digits make, with as many places as wanted: what they leave out is forgotten.
    [[nodiscard]] FixedPoint digitsTo(std::size_t places) const noexcept;
    // At least the distance to another number, in units of the last place.
    [[nodiscard]] double unitsFrom(const FixedPoint& other) const noexcept;
    // The number times 10^power, to about `digits` significant digits.
    [[nodiscard]] Ball toBall(std::int64_t power, std::int64_t digits, bool isNegative) const;

    friend bool operator<(const FixedPoint& left, const FixedPoint& right) noexcept { return compareLimbs(left.limbs(), right.limbs()) < 0; }
    friend FixedPoint operator+(const FixedPoint& left, const FixedPoint& right) noexcept;
    // left >= right.
    friend FixedPoint operator-(const FixedPoint& left, const FixedPoint& right) noexcept;
    friend FixedPoint operator*(const FixedPoint& left, const FixedPoint& right) noexcept;
    friend FixedPoint operator*(const FixedPoint& left, Limb factor) noexcept;
    // A divisor of a tenth at least, and two places at least.
    friend FixedPoint operator/(const FixedPoint& dividend, const FixedPoint& divisor) noexcept;
    friend FixedPoint operator/(const FixedPoint& dividend, Limb divisor) noexcept;
    [[nodiscard]] FixedPoint squared() const noexcept;
    // For a number from 10^-18 to 1, not included, and two places at least.
    [[nodiscard]] FixedPoint squareRoot() const noexcept;
    // Divided by 2^times, times < 60.
    [[nodiscard]] FixedPoint halved(int times) const noexcept;

private:
    friend class FixedPointSum;

    // limbs_[1] has the last place and limbs_[places_ + 1] the whole part. The products write one limb on either side.
    std::size_t places_ = 0;
    double uncertainty_ = 0;
    std::array<Limb, mostPlaces + 3> limbs_;

    [[nodiscard]] std::span<Limb> limbs() noexcept { return {limbs_.data() + 1, places_ + 1}; }
    [[nodiscard]] std::span<const Limb> limbs() const noexcept { return {limbs_.data() + 1, places_ + 1}; }
};

// A sum of numbers times integers, whose carries are only propagated at the end.
class FixedPointSum {
public:
    static constexpr Limb largestFactor = 100'000'000'000'000'000;
    static constexpr std::size_t mostTerms = 16;

    explicit FixedPointSum(const FixedPoint& first) noexcept;
    // At most mostTerms calls of the four functions below, with factors up to largestFactor.
    void add(const FixedPoint& number, Limb factor) noexcept;
    void subtract(const FixedPoint& number, Limb factor) noexcept;
    void add(Limb integer) noexcept { columns_[places_] += integer; }
    void subtract(Limb integer) noexcept { columns_[places_] -= integer; }
    // The sum, when it is not negative.
    [[nodiscard]] FixedPoint value() const noexcept;

private:
    std::size_t places_;
    double uncertainty_;
    std::array<Int128, FixedPoint::mostPlaces + 1> columns_;
};

}
