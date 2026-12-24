#include "NewType/NumberTheory.hpp"

#include "NewType/GreatestCommonDivisor.hpp"

#include <algorithm>
#include <cassert>

namespace NewType::Internal {

namespace {

__extension__ typedef unsigned __int128 UnsignedInt128;

constexpr std::uint64_t smallPrimeTrialLimit = 1000;

std::uint64_t absoluteDifference(std::uint64_t first, std::uint64_t second) noexcept { return first > second ? first - second : second - first; }

// Products modulo an odd number without a division (Montgomery): the residue of x stands for x 2^64.
class MontgomeryModulus {
public:
    explicit MontgomeryModulus(std::uint64_t odd) noexcept
        : modulus_(odd)
        , inverse_(odd)
    {
        // Newton's iteration modulo 2^64: 3 right bits at first, twice as many each time.
        constexpr int doublings = 5;
        for (int doubling = 0; doubling < doublings; ++doubling) {
            inverse_ *= 2 - odd * inverse_;
        }
        one_ = (0 - odd) % odd;
    }

    [[nodiscard]] std::uint64_t one() const noexcept { return one_; }
    [[nodiscard]] std::uint64_t residueOf(std::uint64_t value) const noexcept { return static_cast<std::uint64_t>(static_cast<UnsignedInt128>(value % modulus_) * one_ % modulus_); }
    [[nodiscard]] std::uint64_t multiply(std::uint64_t left, std::uint64_t right) const noexcept
    {
        const UnsignedInt128 product = static_cast<UnsignedInt128>(left) * right;
        const std::uint64_t quotient = static_cast<std::uint64_t>(product) * inverse_;
        const auto high = static_cast<std::uint64_t>(product >> 64);
        const auto removed = static_cast<std::uint64_t>(static_cast<UnsignedInt128>(quotient) * modulus_ >> 64);
        return high >= removed ? high - removed : high - removed + modulus_;
    }
    [[nodiscard]] std::uint64_t power(std::uint64_t base, std::uint64_t exponent) const noexcept
    {
        std::uint64_t result = one_;
        for (; exponent != 0; exponent >>= 1) {
            if ((exponent & 1) != 0) {
                result = multiply(result, base);
            }
            base = multiply(base, base);
        }
        return result;
    }

private:
    std::uint64_t modulus_;
    std::uint64_t inverse_;
    std::uint64_t one_ = 0;
};

// Pollard's rho as Brent runs it, with one gcd for many steps; `composite` is odd.
std::uint64_t findNonTrivialFactor(std::uint64_t composite)
{
    constexpr std::uint64_t stepsPerGcd = 128;
    const MontgomeryModulus modulus(composite);
    for (std::uint64_t constant = 1;; ++constant) {
        const auto next = [&](std::uint64_t value) {
            const std::uint64_t square = modulus.multiply(value, value);
            return square >= composite - constant ? square - (composite - constant) : square + constant;
        };
        std::uint64_t leader = 2;
        std::uint64_t follower = leader;
        std::uint64_t checkpoint = leader;
        std::uint64_t product = modulus.one();
        std::uint64_t divisor = 1;
        for (std::uint64_t length = 1; divisor == 1; length *= 2) {
            follower = leader;
            for (std::uint64_t step = 0; step < length; ++step) {
                leader = next(leader);
            }
            for (std::uint64_t done = 0; done < length && divisor == 1; done += stepsPerGcd) {
                checkpoint = leader;
                for (std::uint64_t step = 0; step < std::min(stepsPerGcd, length - done); ++step) {
                    leader = next(leader);
                    product = modulus.multiply(product, absoluteDifference(follower, leader));
                }
                divisor = wordGreatestCommonDivisor(product, composite);
            }
        }
        if (divisor == composite) {
            // Two factors, or the same one twice, showed up in these steps: they are taken again one at a time.
            do {
                checkpoint = next(checkpoint);
                divisor = wordGreatestCommonDivisor(absoluteDifference(follower, checkpoint), composite);
            } while (divisor == 1);
        }
        if (divisor != composite) {
            return divisor;
        }
    }
}

void collectPrimeFactors(std::uint64_t value, std::vector<std::uint64_t>& primes)
{
    if (value == 1) {
        return;
    }
    if (isPrime(value)) {
        primes.push_back(value);
        return;
    }
    const std::uint64_t factor = findNonTrivialFactor(value);
    collectPrimeFactors(factor, primes);
    collectPrimeFactors(value / factor, primes);
}

}

std::uint64_t multiplyModulo(std::uint64_t factorA, std::uint64_t factorB, std::uint64_t modulus) noexcept
{
    return static_cast<std::uint64_t>(static_cast<UnsignedInt128>(factorA) * factorB % modulus);
}

std::uint64_t powerModulo(std::uint64_t base, std::uint64_t exponent, std::uint64_t modulus) noexcept
{
    std::uint64_t result = 1 % modulus;
    base %= modulus;
    while (exponent != 0) {
        if (exponent & 1u) {
            result = multiplyModulo(result, base, modulus);
        }
        base = multiplyModulo(base, base, modulus);
        exponent >>= 1;
    }
    return result;
}

bool isPrime(std::uint64_t candidate) noexcept
{
    if (candidate < 2) {
        return false;
    }
    static constexpr std::uint64_t witnesses[] = {2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37};
    for (std::uint64_t prime : witnesses) {
        if (candidate % prime == 0) {
            return candidate == prime;
        }
    }

    std::uint64_t oddPart = candidate - 1;
    unsigned twoExponent = 0;
    while ((oddPart & 1u) == 0) {
        oddPart >>= 1;
        ++twoExponent;
    }

    const MontgomeryModulus modulus(candidate);
    const std::uint64_t one = modulus.one();
    const std::uint64_t minusOne = candidate - one;
    for (std::uint64_t witness : witnesses) {
        std::uint64_t current = modulus.power(modulus.residueOf(witness), oddPart);
        if (current == one || current == minusOne) {
            continue;
        }
        bool compositeProven = true;
        for (unsigned round = 1; round < twoExponent; ++round) {
            current = modulus.multiply(current, current);
            if (current == minusOne) {
                compositeProven = false;
                break;
            }
        }
        if (compositeProven) {
            return false;
        }
    }
    return true;
}

std::vector<PrimePower> primeFactorization(std::uint64_t value)
{
    assert(value >= 1);
    std::vector<std::uint64_t> primes;
    for (std::uint64_t divisor = 2; divisor <= smallPrimeTrialLimit && divisor * divisor <= value; ++divisor) {
        while (value % divisor == 0) {
            primes.push_back(divisor);
            value /= divisor;
        }
    }
    collectPrimeFactors(value, primes);
    std::sort(primes.begin(), primes.end());

    std::vector<PrimePower> factorization;
    for (std::uint64_t prime : primes) {
        if (!factorization.empty() && factorization.back().prime == prime) {
            ++factorization.back().exponent;
        } else {
            factorization.push_back({prime, 1});
        }
    }
    return factorization;
}

std::uint64_t eulerTotient(const std::vector<PrimePower>& factorization) noexcept
{
    std::uint64_t totient = 1;
    for (const PrimePower& factor : factorization) {
        totient *= factor.prime - 1;
        for (unsigned i = 1; i < factor.exponent; ++i) {
            totient *= factor.prime;
        }
    }
    return totient;
}

std::uint64_t multiplicativeOrderOfTen(std::uint64_t modulus)
{
    assert(modulus > 1 && modulus % 2 != 0 && modulus % 5 != 0);
    // The order divides phi(modulus): remove each prime factor of phi while 10^order stays 1.
    std::uint64_t order = eulerTotient(primeFactorization(modulus));
    for (const PrimePower& factor : primeFactorization(order)) {
        while (order % factor.prime == 0 && powerModulo(10, order / factor.prime, modulus) == 1) {
            order /= factor.prime;
        }
    }
    return order;
}

}
