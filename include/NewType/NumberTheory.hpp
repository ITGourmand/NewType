#pragma once

#include <cstdint>
#include <vector>

namespace NewType::Internal {

struct PrimePower {
    std::uint64_t prime;
    unsigned exponent;
};

[[nodiscard]] std::uint64_t multiplyModulo(std::uint64_t factorA, std::uint64_t factorB, std::uint64_t modulus) noexcept;
[[nodiscard]] std::uint64_t powerModulo(std::uint64_t base, std::uint64_t exponent, std::uint64_t modulus) noexcept;

// Miller-Rabin with witnesses that make it deterministic for every 64-bit integer.
[[nodiscard]] bool isPrime(std::uint64_t candidate) noexcept;

// Sorted, exponents grouped; trial division then Pollard's rho, about O(value^(1/4)). value >= 1.
[[nodiscard]] std::vector<PrimePower> primeFactorization(std::uint64_t value);

[[nodiscard]] std::uint64_t eulerTotient(const std::vector<PrimePower>& factorization) noexcept;

// The smallest k >= 1 with 10^k = 1 (mod modulus): the period of 1/modulus, found from the factorization of
// phi(modulus) rather than by k steps of long division. modulus > 1 and coprime with 10.
[[nodiscard]] std::uint64_t multiplicativeOrderOfTen(std::uint64_t modulus);

}
