#pragma once

#include <cstdint>
#include <stdexcept>

namespace NewType {

// What happens to a result that falls between two representable numbers.
enum class RoundingMode {
    HalfEven, // to the nearest; a tie goes to the even digit (0.125 -> 0.12, 0.135 -> 0.14)
    HalfAwayFromZero, // to the nearest; a tie goes away from zero (0.125 -> 0.13, -0.125 -> -0.13)
    HalfTowardZero, // to the nearest; a tie goes toward zero (0.125 -> 0.12)
    TowardZero, // truncation
    AwayFromZero,
    Floor, // toward minus infinity
    Ceiling, // toward plus infinity
};

namespace Internal {

// The mode that rounds -x to the opposite of x rounded in this one.
[[nodiscard]] constexpr RoundingMode mirrored(RoundingMode mode) noexcept
{
    if (mode == RoundingMode::Floor) {
        return RoundingMode::Ceiling;
    }
    return mode == RoundingMode::Ceiling ? RoundingMode::Floor : mode;
}

}

// Where a result is cut and how: a number of significant digits, or a number of digits after the point (which
// may be negative: -2 rounds to hundreds). Every function that takes a Precision returns the correctly rounded
// result: the exact value, rounded once.
class Precision {
public:
    enum class Kind {
        SignificantDigits,
        DecimalPlaces,
    };

    // Throws std::invalid_argument when count < 1.
    [[nodiscard]] static constexpr Precision significantDigits(std::int64_t count, RoundingMode mode = RoundingMode::HalfEven)
    {
        if (count < 1) {
            throw std::invalid_argument("NewType: the precision must be at least 1 digit");
        }
        return Precision(Kind::SignificantDigits, count, mode);
    }
    [[nodiscard]] static constexpr Precision decimalPlaces(std::int64_t count, RoundingMode mode = RoundingMode::HalfEven)
    {
        return Precision(Kind::DecimalPlaces, count, mode);
    }

    [[nodiscard]] constexpr Kind kind() const noexcept { return kind_; }
    [[nodiscard]] constexpr std::int64_t count() const noexcept { return count_; }
    [[nodiscard]] constexpr RoundingMode mode() const noexcept { return mode_; }
    [[nodiscard]] constexpr Precision with(RoundingMode mode) const noexcept { return Precision(kind_, count_, mode); }

private:
    constexpr Precision(Kind kind, std::int64_t count, RoundingMode mode) noexcept
        : kind_(kind)
        , count_(count)
        , mode_(mode)
    {
    }

    Kind kind_;
    std::int64_t count_;
    RoundingMode mode_;
};

}
