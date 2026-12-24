#pragma once

#include "NewType/LimbArithmetic.hpp"
#include "NewType/NumberTheoreticTransform.hpp"

#include <span>

namespace NewType::Internal {

// Quotients and square roots of long numbers by Newton's method, which doubles the correct limbs at each step: about the
// time of three products.

// From which length, in limbs, of the divisor and of the quotient, or of the root, it takes over from the columns: for a
// division, for the quotient alone, for a square root, and for the reciprocals that it starts from. Changing them changes
// no result.
struct NewtonThresholds {
    std::size_t division;
    std::size_t quotient;
    std::size_t squareRoot;
    std::size_t reciprocal;
};

// The best ones for the transforms on these registers, measured as those of the products.
[[nodiscard]] NewtonThresholds measuredNewtonThresholds(VectorRegisters registers) noexcept;

// The ones in use: those of the processor at the start.
[[nodiscard]] NewtonThresholds newtonThresholds() noexcept;
void setNewtonThresholds(NewtonThresholds thresholds) noexcept;

enum class Wanted {
    Quotient,
    // The remainder is known to be zero.
    ExactQuotient,
    QuotientAndRemainder,
};

// quotient = floor(dividend / divisor), of dividend.size() - divisor.size() + 1 limbs, for a divisor of two limbs or more
// whose top one is not zero. Returns whether nothing remains. `remainder`, without leading zeros, is only written when it
// is wanted. The quotient overlaps no operand.
bool divideByNewton(std::span<Limb> quotient, Limbs& remainder, std::span<const Limb> dividend, std::span<const Limb> divisor, Wanted wanted);

// root = floor(sqrt(square)) for a square of twice as many limbs as the root, which has six of them or more, the two top
// ones not both zero. Returns whether nothing remains. The root does not overlap the square.
[[nodiscard]] bool squareRootByNewton(std::span<Limb> root, std::span<const Limb> square);

}
