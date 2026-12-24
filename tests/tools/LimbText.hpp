#pragma once

#include "NewType/LimbArithmetic.hpp"

#include <random>
#include <span>
#include <string>
#include <string_view>

namespace Testing {

using NewType::Internal::Limb;
using NewType::Internal::Limbs;

// Decimal digits without sign; 18 digits make a limb, so the conversion only cuts the text.
inline Limbs limbsFromText(std::string_view digits)
{
    Limbs limbs;
    std::size_t end = digits.size();
    while (end > 0) {
        const std::size_t begin = end >= NewType::Internal::digitsPerLimb ? end - NewType::Internal::digitsPerLimb : 0;
        Limb value = 0;
        for (std::size_t index = begin; index < end; ++index) {
            value = value * 10 + static_cast<Limb>(digits[index] - '0');
        }
        limbs.push_back(value);
        end = begin;
    }
    NewType::Internal::removeLeadingZeros(limbs);
    return limbs;
}

inline std::string textFromLimbs(std::span<const Limb> limbs)
{
    const std::size_t length = NewType::Internal::significantLength(limbs);
    if (length == 0) {
        return "0";
    }
    std::string text = std::to_string(limbs[length - 1]);
    for (std::size_t index = length - 1; index-- > 0;) {
        const std::string part = std::to_string(limbs[index]);
        text.append(static_cast<std::size_t>(NewType::Internal::digitsPerLimb) - part.size(), '0');
        text += part;
    }
    return text;
}

// Uniform limbs with a non-zero top limb.
inline Limbs randomLimbs(std::mt19937_64& generator, std::size_t count)
{
    std::uniform_int_distribution<Limb> limbDistribution(0, NewType::Internal::limbBase - 1);
    Limbs limbs(count);
    for (Limb& limb : limbs) {
        limb = limbDistribution(generator);
    }
    if (count > 0 && limbs.back() == 0) {
        limbs.back() = 1;
    }
    return limbs;
}

enum class LimbPattern {
    Random,
    AllNines,
    PowerOfBase,
    PowerOfBaseMinusOne,
    SparseRandom,
    SmallLimbs,
    HalfBase,
};

inline constexpr LimbPattern allLimbPatterns[] = {
    LimbPattern::Random,
    LimbPattern::AllNines,
    LimbPattern::PowerOfBase,
    LimbPattern::PowerOfBaseMinusOne,
    LimbPattern::SparseRandom,
    LimbPattern::SmallLimbs,
    LimbPattern::HalfBase,
};

// Operands that stress the carries, the estimates of quotients and the zero limbs.
inline Limbs patternedLimbs(std::mt19937_64& generator, LimbPattern pattern, std::size_t count)
{
    constexpr Limb base = NewType::Internal::limbBase;
    Limbs limbs = randomLimbs(generator, count);
    if (count == 0) {
        return limbs;
    }
    switch (pattern) {
    case LimbPattern::Random:
        break;
    case LimbPattern::AllNines:
    case LimbPattern::PowerOfBaseMinusOne:
        std::fill(limbs.begin(), limbs.end(), base - 1);
        break;
    case LimbPattern::PowerOfBase:
        std::fill(limbs.begin(), limbs.end(), 0);
        limbs.back() = 1;
        break;
    case LimbPattern::SparseRandom:
        for (std::size_t index = 0; index + 1 < count; ++index) {
            if (generator() % 4 != 0) {
                limbs[index] = 0;
            }
        }
        break;
    case LimbPattern::SmallLimbs:
        for (Limb& limb : limbs) {
            limb = generator() % 3;
        }
        limbs.back() = 1 + generator() % 2;
        break;
    case LimbPattern::HalfBase:
        for (Limb& limb : limbs) {
            limb = base / 2 + (generator() % 3) - 1;
        }
        break;
    }
    return limbs;
}

}
