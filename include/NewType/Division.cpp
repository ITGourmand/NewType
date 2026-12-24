#include "NewType/Division.hpp"

#include "NewType/ColumnDivision.hpp"
#include "NewType/NewtonMethod.hpp"

#include <algorithm>
#include <cassert>

namespace NewType::Internal {

namespace {

bool isForColumns(std::size_t threshold, std::size_t quotientLength, std::size_t divisorLength) noexcept { return std::min(divisorLength, quotientLength) < threshold; }

std::span<const Limb> withoutLeadingZeros(std::span<const Limb> limbs) noexcept { return limbs.first(significantLength(limbs)); }

// Answers the divisions that need no algorithm: a dividend below the divisor, a divisor of one limb.
bool divideTrivially(Limbs& quotient, Limbs& remainder, std::span<const Limb> dividend, std::span<const Limb> divisor)
{
    assert(!divisor.empty());
    if (compareLimbs(dividend, divisor) < 0) {
        const Limbs dividendCopy(dividend.begin(), dividend.end());
        quotient.clear();
        remainder = dividendCopy;
        return true;
    }
    if (divisor.size() == 1) {
        Limbs result(dividend.size());
        const std::uint64_t rest = divideByWord(result, dividend, divisor[0]);
        removeLeadingZeros(result);
        quotient = std::move(result);
        remainder.assign(rest != 0 ? 1 : 0, rest);
        return true;
    }
    return false;
}

}

void divideShort(std::span<Limb> quotient, std::span<Limb> dividend, std::span<const Limb> divisor) noexcept
{
    if (divisor.size() == 1) {
        dividend[0] = divideByWord(quotient, dividend, divisor[0]);
        return;
    }
    divideByColumns(quotient, dividend.first(divisor.size()), dividend, divisor);
}

void divideSchoolbook(Limbs& quotient, Limbs& remainder, std::span<const Limb> dividend, std::span<const Limb> divisor)
{
    dividend = withoutLeadingZeros(dividend);
    divisor = withoutLeadingZeros(divisor);
    if (divideTrivially(quotient, remainder, dividend, divisor)) {
        return;
    }
    Limbs result(dividend.size() + 1 - divisor.size());
    Limbs rest(divisor.size());
    divideByColumns(result, rest, dividend, divisor);
    removeLeadingZeros(result);
    removeLeadingZeros(rest);
    quotient = std::move(result);
    remainder = std::move(rest);
}

void divideByNewton(Limbs& quotient, Limbs& remainder, std::span<const Limb> dividend, std::span<const Limb> divisor)
{
    dividend = withoutLeadingZeros(dividend);
    divisor = withoutLeadingZeros(divisor);
    if (divideTrivially(quotient, remainder, dividend, divisor)) {
        return;
    }
    Limbs result(dividend.size() - divisor.size() + 1);
    Limbs rest;
    (void)divideByNewton(result, rest, dividend, divisor, Wanted::QuotientAndRemainder);
    removeLeadingZeros(result);
    quotient = std::move(result);
    remainder = std::move(rest);
}

void divideLimbs(Limbs& quotient, Limbs& remainder, std::span<const Limb> dividend, std::span<const Limb> divisor)
{
    dividend = withoutLeadingZeros(dividend);
    divisor = withoutLeadingZeros(divisor);
    if (divideTrivially(quotient, remainder, dividend, divisor)) {
        return;
    }
    if (isForColumns(newtonThresholds().division, dividend.size() - divisor.size() + 1, divisor.size())) {
        divideSchoolbook(quotient, remainder, dividend, divisor);
    } else {
        divideByNewton(quotient, remainder, dividend, divisor);
    }
}

bool quotientOfLimbs(std::span<Limb> quotient, std::span<const Limb> dividend, std::span<const Limb> divisor)
{
    if (divisor.size() == 1) {
        return divideByWord(quotient, dividend, divisor[0]) == 0;
    }
    if (isForColumns(newtonThresholds().quotient, quotient.size(), divisor.size())) {
        if (quotient.size() > 1 && dividend.back() < divisor.back()) {
            quotient.back() = 0;
            quotient = quotient.first(quotient.size() - 1);
        }
        return quotientByColumns(quotient, dividend, divisor);
    }
    Limbs unused;
    return divideByNewton(quotient, unused, dividend, divisor, Wanted::Quotient);
}

void exactQuotientOfLimbs(std::span<Limb> quotient, std::span<const Limb> dividend, std::span<const Limb> divisor)
{
    if (divisor.size() == 1) {
        [[maybe_unused]] const std::uint64_t remainder = divideByWord(quotient, dividend, divisor[0]);
        assert(remainder == 0);
        return;
    }
    if (isForColumns(newtonThresholds().quotient, quotient.size(), divisor.size())) {
        nearbyQuotientByColumns(quotient, dividend, divisor);
        return;
    }
    Limbs unused;
    (void)divideByNewton(quotient, unused, dividend, divisor, Wanted::ExactQuotient);
}

bool squareRootOfLimbs(std::span<Limb> root, std::span<const Limb> square)
{
    constexpr std::size_t shortestByNewton = 6;
    return root.size() < std::max(newtonThresholds().squareRoot, shortestByNewton) ? squareRootByColumns(root, square) : squareRootByNewton(root, square);
}

}
