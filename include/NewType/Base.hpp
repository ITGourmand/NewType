#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <stdexcept>

namespace NewType::Internal {

// Bounded so that every computation on decimal exponents and limb positions (sums of positions in a product, an
// exponent times 18) fits in an int64_t.
inline constexpr std::int64_t maximumDecimalExponent = std::int64_t{1} << 56;

// Rounded toward minus infinity; the divisor is positive.
[[nodiscard]] constexpr std::int64_t floorDiv(std::int64_t dividend, std::int64_t divisor) noexcept
{
    std::int64_t quotient = dividend / divisor;
    if ((dividend % divisor) < 0) {
        --quotient;
    }
    return quotient;
}

[[nodiscard]] constexpr std::int64_t floorMod(std::int64_t dividend, std::int64_t divisor) noexcept
{
    std::int64_t remainder = dividend % divisor;
    return remainder < 0 ? remainder + divisor : remainder;
}

// From 1 to 10^19.
inline constexpr std::array<std::uint64_t, 20> powersOfTen = [] {
    std::array<std::uint64_t, 20> powers{1};
    for (std::size_t exponent = 1; exponent < powers.size(); ++exponent) {
        powers[exponent] = 10 * powers[exponent - 1];
    }
    return powers;
}();
[[nodiscard]] constexpr std::uint64_t powerOfTenAsUint64(unsigned exponent) noexcept { return powersOfTen[exponent]; }

// 1 for zero.
[[nodiscard]] constexpr int digitCount(std::uint64_t value) noexcept
{
    // A number of so many bits has as many digits as the power of two above it, or one less: log10(2) is nearly 1233 / 2^12.
    const unsigned fewest = static_cast<unsigned>(std::bit_width(value | 1)) * 1233 >> 12;
    return static_cast<int>(fewest) + ((value | 1) >= powersOfTen[fewest] ? 1 : 0);
}

}
