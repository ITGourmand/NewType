#pragma once

#include "NewType/LimbArithmetic.hpp"

#include <span>

namespace NewType::Internal {

// dividend = quotient * divisor + remainder with 0 <= remainder < divisor, both without leading zeros; the divisor
// is not zero.
void divideLimbs(Limbs& quotient, Limbs& remainder, std::span<const Limb> dividend, std::span<const Limb> divisor);

// The quotient alone, which takes less time, for a dividend that has as many limbs as the divisor at least, whose top limb
// is not zero. The quotient has dividend.size() - divisor.size() + 1 limbs. Returns whether nothing remains.
bool quotientOfLimbs(std::span<Limb> quotient, std::span<const Limb> dividend, std::span<const Limb> divisor);
// The same when the divisor is known to divide the dividend.
void exactQuotientOfLimbs(std::span<Limb> quotient, std::span<const Limb> dividend, std::span<const Limb> divisor);

// root = floor(sqrt(square)) for a square of twice as many limbs as the root, the two top ones not both zero. Returns
// whether nothing remains.
bool squareRootOfLimbs(std::span<Limb> root, std::span<const Limb> square);

// One algorithm at the top level, for the tests and the measures; a divisor of one limb always goes to
// divideByWord.
void divideSchoolbook(Limbs& quotient, Limbs& remainder, std::span<const Limb> dividend, std::span<const Limb> divisor);
void divideByNewton(Limbs& quotient, Limbs& remainder, std::span<const Limb> dividend, std::span<const Limb> divisor);

// A division of few limbs, which allocates nothing, with the same sizes. On return, the low divisor.size() limbs of the
// dividend hold the remainder.
void divideShort(std::span<Limb> quotient, std::span<Limb> dividend, std::span<const Limb> divisor) noexcept;

}
