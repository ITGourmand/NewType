#pragma once

#include "NewType/LimbArithmetic.hpp"

#include <span>

namespace NewType::Internal {

// Divisions and square roots by columns, for numbers of up to some hundreds of limbs: the products of a column add up in
// 128 bits and are divided by 10^18 once. A digit of the result, of base 10^18, is estimated from the highest columns of
// what is left; it may be a unit off, which the following digits make up for: the digits are signed until the end.
// Nothing is allocated, and no result overlaps an operand unless it is said here.

// quotient = floor(dividend / divisor) and remainder = dividend - quotient * divisor. The divisor has two limbs at least,
// the top one not zero, and the remainder as many; it may be the low limbs of the dividend. The quotient has
// dividend.size() - divisor.size() + 1 limbs, or one less when the top one is known to be zero.
void divideByColumns(std::span<Limb> quotient, std::span<Limb> remainder, std::span<const Limb> dividend, std::span<const Limb> divisor) noexcept;
// The quotient alone, for half of the products or less. Returns whether nothing remains.
[[nodiscard]] bool quotientByColumns(std::span<Limb> quotient, std::span<const Limb> dividend, std::span<const Limb> divisor) noexcept;
// The quotient itself when nothing remains, and otherwise one of the two integers around it.
void nearbyQuotientByColumns(std::span<Limb> quotient, std::span<const Limb> dividend, std::span<const Limb> divisor) noexcept;

// floor(sqrt(square)) for a square below 10^36, not zero.
[[nodiscard]] Limb squareRootOfTwoLimbs(Uint128 square) noexcept;
// root = floor(sqrt(square)). The square has twice as many limbs as the root, the two top ones not both zero. Returns
// whether nothing remains.
[[nodiscard]] bool squareRootByColumns(std::span<Limb> root, std::span<const Limb> square) noexcept;
// The root itself when nothing remains, and otherwise one of the two integers around it.
void nearbySquareRootByColumns(std::span<Limb> root, std::span<const Limb> square) noexcept;

}
