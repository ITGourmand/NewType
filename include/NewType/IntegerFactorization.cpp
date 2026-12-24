#include "NewType/IntegerFactorization.hpp"

#include "NewType/Immortal.hpp"
#include "NewType/IntegerRoots.hpp"
#include "NewType/Magnitude.hpp"
#include "NewType/NumberTheory.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace NewType::Internal {

namespace {

// The factors looked for in the numbers of more than 64 bits: the primes from 3 to 10007 but 5, gathered in products
// below 2^62, whose remainder tells which of them divide.
struct PrimeBatch {
    std::vector<std::uint64_t> primes;
    std::uint64_t product;
    PreparedDivisor divisor;
};

const std::vector<PrimeBatch>& trialPrimes()
{
    static const Immortal batches([] {
        constexpr std::uint64_t largestTrialPrime = 10'007;
        constexpr std::uint64_t largestProduct = std::uint64_t{1} << 62;
        std::vector<PrimeBatch> gathered;
        std::vector<std::uint64_t> primes;
        std::uint64_t product = 1;
        const auto closeBatch = [&] { gathered.push_back({std::exchange(primes, {}), product, PreparedDivisor(std::exchange(product, 1))}); };
        for (std::uint64_t prime = 3; prime <= largestTrialPrime; prime += 2) {
            if (prime == 5 || !isPrime(prime)) {
                continue;
            }
            if (product > largestProduct / prime) {
                closeBatch();
            }
            product *= prime;
            primes.push_back(prime);
        }
        closeBatch();
        return gathered;
    }());
    return *batches;
}

// Whether the number is long, and mostly made of limbs that each pass over it reads one by one.
bool isLongAndDense(const Magnitude& integer)
{
    std::uint64_t denseLimbs = 0;
    for (const Segment& segment : integer.segments()) {
        denseLimbs += segment.shape == SegmentShape::Dense ? segment.length : 0;
    }
    constexpr std::uint64_t fewestLimbs = 300;
    return denseLimbs > fewestLimbs && static_cast<std::uint64_t>(integer.highestPosition()) < 2 * denseLimbs;
}

// The number, or for a long one its remainder by the product of all the trial primes, which they divide just as well.
Magnitude reducedByTrialPrimes(const Magnitude& integer)
{
    static const Immortal everyPrime([] {
        Magnitude product = fromUnsigned(1);
        for (const PrimeBatch& batch : trialPrimes()) {
            product = mulMagnitude(product, fromUnsigned(batch.product));
        }
        return product;
    }());
    return isLongAndDense(integer) ? divModMagnitude(integer, *everyPrime).remainder : integer;
}

void appendFactorsOfWord(std::uint64_t value, std::uint64_t scale, std::vector<IntegerFactor>& factors)
{
    for (const PrimePower& power : primeFactorization(value)) {
        factors.push_back({Integer(power.prime), power.exponent * scale});
    }
}

// The prime factors of an integer >= 1. A number too large to be factored keeps a last factor that may not be
// prime, after its small factors and its roots are taken out.
void appendFactorsOf(Integer value, std::uint64_t scale, std::vector<IntegerFactor>& factors)
{
    const Integer wordLimit("18446744073709551616");
    if (value < wordLimit) {
        appendFactorsOfWord(value.toUint64(), scale, factors);
        return;
    }
    FactorsOfTwoAndFive tens = splitOffFactorsOfTwoAndFive(value.internalValue().magnitude());
    if (tens.twoCount != 0) {
        factors.push_back({Integer(2), tens.twoCount * scale});
    }
    if (tens.fiveCount != 0) {
        factors.push_back({Integer(5), tens.fiveCount * scale});
    }
    Magnitude rest = std::move(tens.remainingFactor);

    // The other small primes, a batch in one pass over the limbs. None of them divides ten: the position of the limbs
    // does not matter.
    const Magnitude& wordLimitMagnitude = wordLimit.internalValue().magnitude();
    const Magnitude reduced = reducedByTrialPrimes(rest);
    for (const PrimeBatch& batch : trialPrimes()) {
        if (compareMagnitude(rest, wordLimitMagnitude) < 0) {
            break;
        }
        const std::uint64_t remainder = reduced.isZero() ? 0 : remainderOfLimbs(reduced, batch.divisor);
        for (const std::uint64_t prime : batch.primes) {
            if (remainder % prime == 0) {
                PowerSplit split = splitOffPowersOf(rest, fromUnsigned(prime));
                factors.push_back({Integer(prime), split.count * scale});
                rest = std::move(split.remainingFactor);
            }
        }
    }
    value = Integer::fromInternalValue(Value(false, std::move(rest)));
    if (value < wordLimit) {
        if (value > 1) {
            appendFactorsOfWord(value.toUint64(), scale, factors);
        }
        return;
    }
    for (const std::uint64_t degree : {2u, 3u, 5u, 7u}) {
        if (std::optional<Value> root = exactRoot(value.internalValue(), degree)) {
            appendFactorsOf(Integer::fromInternalValue(std::move(*root)), scale * degree, factors);
            return;
        }
    }
    factors.push_back({std::move(value), scale});
}

}

std::vector<IntegerFactor> factorsOf(const Integer& value)
{
    std::vector<IntegerFactor> factors;
    appendFactorsOf(value, 1, factors);
    // The same base may come from the small factors and from a root.
    std::sort(factors.begin(), factors.end(), [](const IntegerFactor& left, const IntegerFactor& right) { return left.base < right.base; });
    std::vector<IntegerFactor> merged;
    for (IntegerFactor& factor : factors) {
        if (!merged.empty() && merged.back().base == factor.base) {
            merged.back().exponent += factor.exponent;
        } else {
            merged.push_back(std::move(factor));
        }
    }
    return merged;
}

}
