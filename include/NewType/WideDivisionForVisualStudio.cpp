#include "NewType/LimbArithmetic.hpp"

#include <bit>
#include <cstdint>

// clang-cl divides 128-bit integers by two functions of the library of Clang, which the linker of Visual Studio does not
// look for, and which Visual Studio does not have for ARM64.
#if defined(__clang__) && defined(_MSC_VER)

namespace {

using NewType::Internal::Uint128;
using NewType::Internal::WordDivision;

struct WideDivision {
    Uint128 quotient;
    Uint128 remainder;
};

#if defined(__x86_64__)

// dividend / divisor, where the quotient fits in 64 bits.
WordDivision divideByWord(Uint128 dividend, std::uint64_t divisor) noexcept
{
    WordDivision result{static_cast<std::uint64_t>(dividend), static_cast<std::uint64_t>(dividend >> 64)};
    __asm__("divq %[divisor]" : "+a"(result.quotient), "+d"(result.remainder) : [divisor] "r"(divisor) : "cc");
    return result;
}

#else

constexpr std::uint64_t largestHalfWord = 0xFFFF'FFFF;

// The next 32 bits of a quotient (Knuth, algorithm D), where rest < divisor and the top bit of the divisor is set.
std::uint64_t nextHalfWord(std::uint64_t& rest, std::uint64_t halfWord, std::uint64_t divisor) noexcept
{
    const std::uint64_t top = divisor >> 32;
    std::uint64_t quotient = rest / top;
    std::uint64_t left = rest % top;
    while (left <= largestHalfWord && (quotient > largestHalfWord || quotient * (divisor & largestHalfWord) > ((left << 32) | halfWord))) {
        --quotient;
        left += top;
    }
    rest = ((rest << 32) | halfWord) - quotient * divisor;
    return quotient;
}

// dividend / divisor, where the quotient fits in 64 bits.
WordDivision divideByWord(Uint128 dividend, std::uint64_t divisor) noexcept
{
    const int shift = std::countl_zero(divisor);
    const Uint128 normalized = dividend << shift;
    auto rest = static_cast<std::uint64_t>(normalized >> 64);
    const auto low = static_cast<std::uint64_t>(normalized);
    const std::uint64_t quotientHigh = nextHalfWord(rest, low >> 32, divisor << shift);
    const std::uint64_t quotientLow = nextHalfWord(rest, low & largestHalfWord, divisor << shift);
    return {(quotientHigh << 32) | quotientLow, rest >> shift};
}

#endif

WideDivision divide(Uint128 dividend, Uint128 divisor) noexcept
{
    const auto divisorHigh = static_cast<std::uint64_t>(divisor >> 64);
    if (divisorHigh == 0) {
        const auto word = static_cast<std::uint64_t>(divisor);
        const auto high = static_cast<std::uint64_t>(dividend >> 64);
        const WordDivision low = divideByWord((Uint128{high % word} << 64) | static_cast<std::uint64_t>(dividend), word);
        return {(Uint128{high / word} << 64) | low.quotient, low.remainder};
    }
    // From the top word of the divisor, a quotient that is right or one too small (Hacker's Delight, 9-5).
    const int shift = std::countl_zero(divisorHigh);
    std::uint64_t quotient = divideByWord(dividend >> 1, static_cast<std::uint64_t>((divisor << shift) >> 64)).quotient >> (63 - shift);
    quotient -= quotient != 0;
    Uint128 remainder = dividend - quotient * divisor;
    if (remainder >= divisor) {
        ++quotient;
        remainder -= divisor;
    }
    return {quotient, remainder};
}

}

extern "C" Uint128 __udivti3(Uint128 dividend, Uint128 divisor) { return divide(dividend, divisor).quotient; }
extern "C" Uint128 __umodti3(Uint128 dividend, Uint128 divisor) { return divide(dividend, divisor).remainder; }

#endif
