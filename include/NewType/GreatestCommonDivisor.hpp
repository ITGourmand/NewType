#pragma once

#include "NewType/LimbArithmetic.hpp"

#include <span>

namespace NewType::Internal {

// From which length of the smaller operand, in limbs, the gcd halves the operands by Möller's half-gcd, and from which
// length the half-gcd recurses rather than taking Lehmer's steps; measured with tests/bench/KernelBenchmarks.cpp
// (group "thresholds"). Changing them changes no result.
struct GreatestCommonDivisorThresholds {
    std::size_t halfReduction = 500;
    std::size_t recursiveHalfReduction = 64;
};

[[nodiscard]] GreatestCommonDivisorThresholds greatestCommonDivisorThresholds() noexcept;
void setGreatestCommonDivisorThresholds(GreatestCommonDivisorThresholds thresholds) noexcept;

// gcd(first, second) without leading zeros, with gcd(0, x) = x.
[[nodiscard]] Limbs greatestCommonDivisor(std::span<const Limb> first, std::span<const Limb> second);
// The same for words, and for numbers below 10^36.
[[nodiscard]] std::uint64_t wordGreatestCommonDivisor(std::uint64_t first, std::uint64_t second) noexcept;
[[nodiscard]] Uint128 wideGreatestCommonDivisor(Uint128 first, Uint128 second) noexcept;
// Lehmer's algorithm on leading parts of 124 bits: for the tests and the measures.
[[nodiscard]] Limbs greatestCommonDivisorByLehmer(std::span<const Limb> first, std::span<const Limb> second);

// Euclid's algorithm, one division per step: the reference of the tests and the measures.
[[nodiscard]] Limbs greatestCommonDivisorByEuclid(std::span<const Limb> first, std::span<const Limb> second);

}
