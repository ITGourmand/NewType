#pragma once

#include "NewType/DecimalNumber.hpp"

#include <cstdint>
#include <optional>

namespace NewType::Internal {

struct FloorDivision {
    Integer quotient;
    Integer remainder; // in [0, divisor)
};

// These functions take integers of any length and a modulus above zero.

[[nodiscard]] FloorDivision floorDivide(const Integer& dividend, const Integer& positiveDivisor);
// In [0, modulus), also for a negative value.
[[nodiscard]] Integer modulo(const Integer& value, const Integer& modulus);
// base^exponent modulo modulus for an exponent that is not negative.
[[nodiscard]] Integer powerModulo(const Integer& base, const Integer& exponent, const Integer& modulus);

// The smallest k >= 1 with 10^k = 1 (mod modulus), the period of 1/modulus: from the factors of the modulus, and by
// following up to `mostSteps` remainders for a factor too long to be factored. Nothing when it is not found or does
// not fit in 64 bits. The modulus is above 1 and coprime with 10.
[[nodiscard]] std::optional<std::uint64_t> multiplicativeOrderOfTen(const Integer& modulus, std::uint64_t mostSteps);

}
