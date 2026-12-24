#include "NewType/ModularArithmetic.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/NumberTheory.hpp"

#include "tools/Testing.hpp"

#include <numeric>
#include <random>

using namespace NewType;
using namespace NewType::Internal;

namespace {

// The order of 10 modulo m by long division: an independent reference in O(order).
std::uint64_t orderOfTenBySimulation(std::uint64_t modulus)
{
    std::uint64_t remainder = 10 % modulus;
    std::uint64_t steps = 1;
    while (remainder != 1) {
        remainder = remainder * 10 % modulus;
        ++steps;
    }
    return steps;
}

std::uint64_t productOf(const std::vector<PrimePower>& factorization)
{
    std::uint64_t product = 1;
    for (const PrimePower& factor : factorization) {
        for (unsigned i = 0; i < factor.exponent; ++i) {
            product *= factor.prime;
        }
    }
    return product;
}

}

TEST_CASE(numberTheoryModularArithmetic)
{
    // (2^64 - 1)^2 mod (10^9 + 7), computed with Python
    Testing::expectEqual(multiplyModulo(0xFFFFFFFFFFFFFFFFull, 0xFFFFFFFFFFFFFFFFull, 1000000007ull), 114944269ull);
    Testing::expectEqual(powerModulo(2, 10, 1000), 24u);
    Testing::expectEqual(powerModulo(10, 0, 7), 1u);
    Testing::expectEqual(powerModulo(7, 1000000006ull, 1000000007ull), 1u); // Fermat's little theorem
    Testing::expectEqual(powerModulo(5, 3, 1), 0u);
}

TEST_CASE(numberTheoryPrimalityIsExact)
{
    for (std::uint64_t n : {2ull, 3ull, 5ull, 7ull, 97ull, 1000000007ull, 998244353ull, 2305843009213693951ull,
             18446744073709551557ull /* the largest prime below 2^64 */}) {
        Testing::expectTrue(isPrime(n), "isPrime(n)");
    }
    for (std::uint64_t n : {0ull, 1ull, 4ull, 561ull /* Carmichael */, 3215031751ull /* a strong pseudoprime to 2, 3, 5 and 7 */,
             1000000007ull * 3ull, 4294967297ull /* 641 × 6700417 */, 18446744073709551615ull}) {
        Testing::expectTrue(!isPrime(n), "!isPrime(n)");
    }
    // Agrees with a naive sieve on the first 20000 integers.
    for (std::uint64_t n = 0; n < 20000; ++n) {
        bool naive = n >= 2;
        for (std::uint64_t d = 2; d * d <= n && naive; ++d) {
            naive = n % d != 0;
        }
        if (isPrime(n) != naive) {
            Testing::expectEqual(isPrime(n), naive);
            return;
        }
    }
}

TEST_CASE(numberTheoryFactorizationReconstructsAndIsPrime)
{
    std::mt19937_64 rng(0xFAC7);
    for (int round = 0; round < 300; ++round) {
        const std::uint64_t value = 1 + rng() % (1ull << (8 + rng() % 56));
        const auto factorization = primeFactorization(value);
        Testing::expectEqual(productOf(factorization), value);
        for (std::size_t i = 0; i < factorization.size(); ++i) {
            Testing::expectTrue(isPrime(factorization[i].prime), "isPrime(factorization[i].prime)");
            if (i > 0) {
                Testing::expectTrue(factorization[i - 1].prime < factorization[i].prime, "factorization[i - 1].prime < factorization[i].prime");
            }
        }
    }
    // A semiprime of two large primes (the worst case for Pollard's rho) and a prime power.
    const std::uint64_t semiprime = 4294967291ull * 4294967279ull; // deux premiers de 32 bits
    const auto f = primeFactorization(semiprime);
    Testing::expectEqual(f.size(), 2u);
    Testing::expectEqual(f[0].prime, 4294967279ull);
    Testing::expectEqual(f[1].prime, 4294967291ull);
    const auto power = primeFactorization(1ull << 63);
    Testing::expectEqual(power.size(), 1u);
    Testing::expectEqual(power[0].exponent, 63u);
    Testing::expectTrue(primeFactorization(1).empty(), "primeFactorization(1).empty()");
}

TEST_CASE(numberTheoryTotientMatchesDefinition)
{
    for (std::uint64_t n = 1; n <= 500; ++n) {
        std::uint64_t coprimes = 0;
        for (std::uint64_t k = 1; k <= n; ++k) {
            coprimes += std::gcd(k, n) == 1;
        }
        Testing::expectEqual(eulerTotient(primeFactorization(n)), coprimes);
    }
}

TEST_CASE(numberTheoryMultiplicativeOrderMatchesSimulationForAllSmallModuli)
{
    for (std::uint64_t modulus = 3; modulus <= 30000; ++modulus) {
        if (modulus % 2 == 0 || modulus % 5 == 0) {
            continue;
        }
        const std::uint64_t expected = orderOfTenBySimulation(modulus);
        if (multiplicativeOrderOfTen(modulus) != expected) {
            Testing::expectEqual(multiplicativeOrderOfTen(modulus), expected);
            Testing::expectEqual(modulus, 0u); // names the failing modulus
            return;
        }
    }
}

TEST_CASE(numberTheoryKnownPeriods)
{
    Testing::expectEqual(multiplicativeOrderOfTen(3), 1u); // 1/3  = 0.(3)
    Testing::expectEqual(multiplicativeOrderOfTen(9), 1u); // 1/9  = 0.(1)
    Testing::expectEqual(multiplicativeOrderOfTen(7), 6u); // 1/7  = 0.(142857)
    Testing::expectEqual(multiplicativeOrderOfTen(11), 2u); // 1/11 = 0.(09)
    Testing::expectEqual(multiplicativeOrderOfTen(13), 6u);
    Testing::expectEqual(multiplicativeOrderOfTen(17), 16u);
    Testing::expectEqual(multiplicativeOrderOfTen(97), 96u);
    Testing::expectEqual(multiplicativeOrderOfTen(101), 4u);
    Testing::expectEqual(multiplicativeOrderOfTen(3003), 6u); // 3 * 7 * 11 * 13: lcm(1, 6, 2, 6)
    // References computed with Python, out of reach of long division (10^9 steps and more).
    Testing::expectEqual(multiplicativeOrderOfTen(1000000007ull), 1000000006ull);
    Testing::expectEqual(multiplicativeOrderOfTen(998244353ull), 998244352ull);
    Testing::expectEqual(multiplicativeOrderOfTen(999999937ull), 333333312ull);
    Testing::expectEqual(multiplicativeOrderOfTen(9999999967ull), 9999999966ull);
    Testing::expectEqual(multiplicativeOrderOfTen(2305843009213693951ull), 1152921504606846975ull);
}

TEST_CASE(numberTheoryPowersModuloWithLongExponents)
{
    std::mt19937_64 random(20261222);
    for (int round = 0; round < 300; ++round) {
        const Integer modulus = round % 3 == 0 ? Integer(random() % 1000 + 1) : round % 3 == 1 ? Integer(random() | 1)
                                                                                               : Integer(random()) * Integer(random()) + 1;
        const Integer base = Integer(static_cast<std::int64_t>(random())) * Integer(random() % 1000 + 1);
        const Integer first(random() >> (random() % 64));
        const Integer second = Integer(random()) * Integer(random());
        // base^(a + b) = base^a base^b, base^(a b) = (base^a)^b.
        const Integer powerOfFirst = Internal::powerModulo(base, first, modulus);
        const Integer powerOfSecond = Internal::powerModulo(base, second, modulus);
        Testing::expectTrue(Internal::powerModulo(base, first + second, modulus) == Internal::modulo(powerOfFirst * powerOfSecond, modulus), "the power of a sum");
        Testing::expectTrue(Internal::powerModulo(base, first * second, modulus) == Internal::powerModulo(powerOfFirst, second, modulus), "the power of a product");
        const std::int64_t small = static_cast<std::int64_t>(random() % 40);
        Testing::expectTrue(Internal::powerModulo(base, Integer(small), modulus) == Internal::modulo(Math::power(base, small), modulus), "a small power");
    }
    // An exponent of 100 000 digits, reduced with Euler's theorem or read by limbs.
    const Integer longExponent = Math::power(Integer(7), 118'329);
    const std::uint64_t prime = 1'000'000'007;
    Testing::expectTrue(Internal::powerModulo(Integer(10), longExponent, Integer(prime)) == Internal::powerModulo(Integer(10), longExponent % Integer(prime - 1), Integer(prime)), "Fermat");
    Testing::expectTrue(Internal::powerModulo(Integer(10), longExponent, Integer(1'000'000)).isZero(), "a base that shares factors with the modulus");
    Testing::expectTrue(Internal::powerModulo(Integer(6), longExponent, Integer(1 << 20)).isZero(), "2 divides 6");
    Testing::expectTrue(Internal::powerModulo(Integer(5), Integer(0), Integer(1)).isZero() && Internal::powerModulo(Integer(5), Integer(0), Integer(7)) == 1, "a zero exponent");
}

TEST_CASE(numberTheoryPeriodsOfLongDenominators)
{
    const auto periodOf = [](const Integer& modulus) { return Internal::multiplicativeOrderOfTen(modulus, 10'000); };
    // The order k is right when 10^k is 1 and no 10^(k / p) is.
    const auto expectOrder = [&](const Integer& modulus, const std::string& name) {
        const std::optional<std::uint64_t> order = periodOf(modulus);
        Testing::expectTrue(order.has_value(), name + " has a period");
        Testing::expectTrue(Internal::powerModulo(Integer(10), Integer(*order), modulus) == 1, name + ": 10^k is 1");
        for (const Internal::PrimePower& factor : Internal::primeFactorization(*order)) {
            Testing::expectTrue(!(Internal::powerModulo(Integer(10), Integer(*order / factor.prime), modulus) == 1), name + ": k is the smallest");
        }
    };
    expectOrder(Math::power(Integer(3), 41), "3^41");
    expectOrder(Math::power(Integer(487), 8), "487^8");
    expectOrder(Math::power(Integer(7), 20) * Math::power(Integer(11), 3), "7^20 11^3");
    expectOrder(Math::power(Integer(9973), 3) * Integer(10007) * Integer(7919), "9973^3 10007 7919");
    expectOrder(Math::power(Integer(10), 100) - 1, "10^100 - 1");
    Testing::expectEqual(*periodOf(Math::power(Integer(10), 100) - 1), std::uint64_t{100});
    Testing::expectEqual(*periodOf(Math::power(Integer(10), 50) + 1), std::uint64_t{100});
    Testing::expectTrue(!periodOf(Math::power(Integer(3), 403)), "3^401 does not fit in 64 bits");
    for (std::int64_t power = 2; power <= 40; ++power) {
        // 3 is special: 1/3 and 1/9 both have the period 1.
        const std::optional<std::uint64_t> period = Internal::multiplicativeOrderOfTen(Math::power(3, power), 0);
        Testing::expectTrue(period && Integer(*period) == Math::power(3, power - 2), "the period of 1/3^" + std::to_string(power));
    }
}
