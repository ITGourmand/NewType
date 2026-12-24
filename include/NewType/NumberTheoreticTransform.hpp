#pragma once

#include "NewType/LimbArithmetic.hpp"

#include <span>

namespace NewType::Internal {

// The registers that hold the residues of the transforms: four with SSE4.1 or NEON, eight with AVX2, which not every x86
// processor has.
enum class VectorRegisters {
    None,
    Bits128,
    Bits256,
};

// The widest ones of this processor.
[[nodiscard]] VectorRegisters vectorRegisters() noexcept;
// Leaves out the wider ones than `widest`, for the tests and the measures; changes no result.
void limitVectorRegisters(VectorRegisters widest) noexcept;

// Each limb gives two coefficients of 9 digits, and one transform holds at most 2^24 coefficients.
inline constexpr std::size_t longestTransformProduct = std::size_t{1} << 23;

// product = left * right with transforms modulo three primes below 2^30, rebuilt by the Chinese remainder theorem;
// product.size() == left.size() + right.size() <= longestTransformProduct and product overlaps neither operand.
void multiplyByTransform(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right);
void squareByTransform(std::span<Limb> square, std::span<const Limb> value);

}
