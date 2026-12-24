#include "NewType/NumberTheoreticTransform.hpp"

#include "NewType/Allocator.hpp"
#include "NewType/ThreadPool.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cassert>
#include <memory>
#include <stdexcept>
#include <vector>

#if defined(__x86_64__) || defined(__i386__)
#define NEWTYPE_X86
#include <immintrin.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif
#elif defined(__aarch64__)
#define NEWTYPE_NEON
#include <arm_neon.h>
#endif

namespace NewType::Internal {

namespace {

using Residue = std::uint32_t;

constexpr std::uint64_t powerModulo(std::uint64_t base, std::uint64_t exponent, std::uint64_t modulus) noexcept
{
    std::uint64_t result = 1;
    base %= modulus;
    while (exponent != 0) {
        if ((exponent & 1) != 0) {
            result = result * base % modulus;
        }
        base = base * base % modulus;
        exponent >>= 1;
    }
    return result;
}

class AlignedFree {
public:
    AlignedFree() noexcept = default;
    explicit AlignedFree(std::size_t bytes) noexcept
        : bytes(bytes)
    {
    }

    void operator()(Residue* residues) const noexcept { alignedFree(residues, bytes); }

private:
    std::size_t bytes = 0;
};
using ResidueBuffer = std::unique_ptr<Residue[], AlignedFree>;

ResidueBuffer allocateResidues(std::size_t count)
{
    constexpr std::size_t alignment = 64;
    const std::size_t bytes = (count * sizeof(Residue) + alignment - 1) / alignment * alignment;
    return ResidueBuffer(static_cast<Residue*>(alignedAlloc(alignment, bytes)), AlignedFree(bytes));
}

// floor(constant * 2^32 / p) goes with a constant: value * constant mod p then needs no division (Shoup).
struct ConstantFactor {
    Residue constant;
    Residue shoupFactor;
};

struct PrimeConstants {
    Residue prime;
    Residue inverseModuloWord;
};

// Eight times the prime fits in 32 bits.
template <Residue Prime, Residue PrimitiveRoot>
struct TransformPrime {
    static_assert(Prime < (Residue{1} << 29));
    static constexpr Residue prime = Prime;
    static constexpr unsigned largestLog2Order = std::countr_zero(Prime - 1);
    static constexpr PrimeConstants constants{Prime, [] {
                                                  Residue inverse = Prime;
                                                  for (int step = 0; step < 5; ++step) {
                                                      inverse *= 2 - Prime * inverse;
                                                  }
                                                  return inverse;
                                              }()};

    static constexpr Residue multiply(Residue left, Residue right) noexcept { return static_cast<Residue>(static_cast<std::uint64_t>(left) * right % Prime); }
    static constexpr Residue inverse(Residue value) noexcept { return static_cast<Residue>(powerModulo(value, Prime - 2, Prime)); }
    static constexpr Residue powerOfTwo(unsigned exponent) noexcept { return static_cast<Residue>((std::uint64_t{1} << exponent) % Prime); }
    static constexpr ConstantFactor factor(Residue constant) noexcept { return {constant, static_cast<Residue>((static_cast<std::uint64_t>(constant) << 32) / Prime)}; }

    // The roots of the blocks 1, 2, 4, 8, ...: primitive roots of unity of order 4, 8, 16, 32, ...
    static constexpr unsigned rootCount = largestLog2Order - 1;
    using Roots = std::array<Residue, rootCount>;
    static constexpr Roots rootsOfPowersOfTwo = [] {
        Roots roots{};
        for (unsigned index = 0; index < rootCount; ++index) {
            roots[index] = static_cast<Residue>(powerModulo(PrimitiveRoot, (Prime - 1) >> (index + 2), Prime));
        }
        return roots;
    }();
    static constexpr Roots inverseRootsOfPowersOfTwo = [] {
        Roots roots{};
        for (unsigned index = 0; index < rootCount; ++index) {
            roots[index] = inverse(rootsOfPowersOfTwo[index]);
        }
        return roots;
    }();
};

using FirstPrime = TransformPrime<469762049, 3>; // 7 * 2^26 + 1
using SecondPrime = TransformPrime<167772161, 3>; // 5 * 2^25 + 1
using ThirdPrime = TransformPrime<377487361, 7>; // 45 * 2^23 + 1

template <class Field>
constexpr PrimeConstants primeConstants = Field::constants;

constexpr std::uint64_t firstPrime = FirstPrime::prime;
constexpr std::uint64_t secondPrime = SecondPrime::prime;
constexpr std::uint64_t thirdPrime = ThirdPrime::prime;
constexpr std::uint64_t productOfFirstTwo = firstPrime * secondPrime;

// Garner: a coefficient below p1 p2 p3 is r1 + t2 p1 + t3 p1 p2, where r1 is its residue modulo p1 and the digits
// t2 < p2 and t3 < p3 come from the other residues. The digits replace the residues.
constexpr ConstantFactor inverseOfFirstModuloSecond = SecondPrime::factor(SecondPrime::inverse(firstPrime % secondPrime));
constexpr ConstantFactor firstModuloThird = ThirdPrime::factor(firstPrime % thirdPrime);
constexpr ConstantFactor inverseOfFirstTwoModuloThird = ThirdPrime::factor(ThirdPrime::inverse(productOfFirstTwo % thirdPrime));

// The transforms work in the rings x^n = c. When c = r^2, such a ring splits into the rings x^(n/2) = r and
// x^(n/2) = -r, down to rings of four coefficients, which are multiplied directly. The ring x^n = -1 is the block 1, and
// the halves of the block b are the blocks 2b and 2b + 1: the root r of a block does not depend on n.
struct RootList {
    ConstantFactor at(std::size_t block) const noexcept { return {constants[block], shoupFactors[block]}; }

    const Residue* constants;
    const Residue* shoupFactors;
};

struct RootTable {
    RootList roots;
    RootList inverseRoots;
};

// The loops written for one set of registers.
struct VectorLoops {
    using Multiply = void(Residue* left, Residue* right, std::size_t size, std::size_t block, const RootTable& table, const PrimeConstants& field);
    using ColumnPass = void(Residue* values, std::size_t part, std::size_t begin, std::size_t end, const RootList& roots, std::size_t block, const PrimeConstants& field);

    std::size_t lanes;
    std::size_t smallestRing;
    Multiply* multiplyInRing;
    Multiply* squareInRing;
    ColumnPass* splitColumnsInFour;
    ColumnPass* splitColumnsInTwo;
    ColumnPass* joinColumnsOfFour;
    ColumnPass* joinColumnsOfTwo;
    void (*joinColumnsOfFourScaled)(Residue* values, std::size_t quarter, std::size_t begin, std::size_t end, const RootList& inverseRoots, std::size_t block, ConstantFactor scale, ConstantFactor scaledInverseRoot, const PrimeConstants& field);
    void (*joinColumnsOfTwoScaled)(Residue* values, std::size_t half, std::size_t begin, std::size_t end, ConstantFactor scale, ConstantFactor scaledInverseRoot, const PrimeConstants& field);
    void (*multiplyRoots)(Residue* products, Residue* shoupFactors, const Residue* roots, std::size_t count, ConstantFactor factor, const PrimeConstants& field);
    void (*addCoefficients)(Residue* residues, const Residue* coefficients, std::size_t count, const PrimeConstants& field);
    void (*subtractCoefficients)(Residue* residues, const Residue* coefficients, std::size_t count, const PrimeConstants& field);
    void (*joinTwoPartsAndOne)(Residue* values, std::size_t part, std::size_t begin, std::size_t end, const PrimeConstants& field);
    void (*joinFourPartsAndOne)(Residue* values, std::size_t part, std::size_t begin, std::size_t end, const PrimeConstants& field);
    void (*joinFourPartsAndThree)(Residue* values, std::size_t part, std::size_t begin, std::size_t end, const PrimeConstants& field);
    void (*computeGarnerDigits)(Residue* first, Residue* second, Residue* third, std::size_t count);
};

namespace OneResidue {

#define NEWTYPE_VECTOR
#define NEWTYPE_LANES 1
using Register = Residue;
using Operand = Residue;
using Products = std::uint64_t;

inline Register load(const Residue* source) noexcept { return *source; }
inline void store(Residue* target, Register value) noexcept { *target = value; }
inline Register broadcast(Residue value) noexcept { return value; }
inline Register subtract(Register left, Register right) noexcept { return left - right; }
inline Register minimum(Register left, Register right) noexcept { return std::min(left, right); }
inline Register multiplyLow(Register left, Register right) noexcept { return left * right; }
inline Operand operand(Register value) noexcept { return value; }
inline Products multiply(Operand left, Operand right) noexcept { return static_cast<Products>(left) * right; }
template <class Number>
inline Number add(Number left, Number right) noexcept
{
    return left + right;
}
inline Register highHalves(Products products) noexcept { return static_cast<Register>(products >> 32); }
inline Register montgomeryDifference(Products sum, Operand prime, Operand inverse) noexcept { return highHalves(sum) - highHalves(multiply(static_cast<Register>(sum) * inverse, prime)); }

#include "NewType/TransformVectorLoops.hpp"
#undef NEWTYPE_LANES
#undef NEWTYPE_VECTOR

}

#if defined(NEWTYPE_X86)

// Only called on a processor that has AVX2.
namespace Vector256 {

#define NEWTYPE_VECTOR __attribute__((target("avx2")))
#define NEWTYPE_LANES 8
using Register = __m256i;
struct Operand {
    Register evenLanes;
    Register oddLanes;
};
struct Products {
    Register ofEvenLanes;
    Register ofOddLanes;
};

NEWTYPE_VECTOR inline Register load(const Residue* source) noexcept { return _mm256_loadu_si256(reinterpret_cast<const Register*>(source)); }
NEWTYPE_VECTOR inline void store(Residue* target, Register value) noexcept { _mm256_storeu_si256(reinterpret_cast<Register*>(target), value); }
NEWTYPE_VECTOR inline Register broadcast(Residue value) noexcept { return _mm256_set1_epi32(static_cast<int>(value)); }
NEWTYPE_VECTOR inline Register add(Register left, Register right) noexcept { return _mm256_add_epi32(left, right); }
NEWTYPE_VECTOR inline Register subtract(Register left, Register right) noexcept { return _mm256_sub_epi32(left, right); }
NEWTYPE_VECTOR inline Register minimum(Register left, Register right) noexcept { return _mm256_min_epu32(left, right); }
NEWTYPE_VECTOR inline Register multiplyLow(Register left, Register right) noexcept { return _mm256_mullo_epi32(left, right); }

NEWTYPE_VECTOR inline Register oddLanesInEvenOnes(Register value) noexcept { return _mm256_shuffle_epi32(value, 0b11110101); }
NEWTYPE_VECTOR inline Register takeOddLanes(Register even, Register odd) noexcept { return _mm256_blend_epi32(even, odd, 0b10101010); }
NEWTYPE_VECTOR inline Operand operand(Register value) noexcept { return {value, oddLanesInEvenOnes(value)}; }
NEWTYPE_VECTOR inline Register registerOf(const Operand& operand) noexcept { return operand.evenLanes; }
NEWTYPE_VECTOR inline Products multiply(const Operand& left, const Operand& right) noexcept { return {_mm256_mul_epu32(left.evenLanes, right.evenLanes), _mm256_mul_epu32(left.oddLanes, right.oddLanes)}; }
NEWTYPE_VECTOR inline Products add(const Products& left, const Products& right) noexcept { return {_mm256_add_epi64(left.ofEvenLanes, right.ofEvenLanes), _mm256_add_epi64(left.ofOddLanes, right.ofOddLanes)}; }
NEWTYPE_VECTOR inline Register highHalves(const Products& products) noexcept { return takeOddLanes(oddLanesInEvenOnes(products.ofEvenLanes), products.ofOddLanes); }
NEWTYPE_VECTOR inline Register montgomeryDifference(const Products& sum, const Operand& prime, const Operand& inverse) noexcept
{
    const auto difference = [&](Register products) NEWTYPE_VECTOR { return _mm256_sub_epi64(products, _mm256_mul_epu32(_mm256_mul_epu32(products, inverse.evenLanes), prime.evenLanes)); };
    return highHalves({difference(sum.ofEvenLanes), difference(sum.ofOddLanes)});
}

NEWTYPE_VECTOR inline Register joinHalves(Register low, Register high) noexcept { return _mm256_blend_epi32(low, high, 0b11110000); }
NEWTYPE_VECTOR inline Register takeHighPairs(Register low, Register high) noexcept { return _mm256_blend_epi32(low, high, 0b11001100); }
// (a0 | a1), (b0 | b1) into (a0 | b0), (a1 | b1).
NEWTYPE_VECTOR inline void exchangeHalves(Register& first, Register& second) noexcept
{
    const Register low = _mm256_permute2x128_si256(first, second, 0x20);
    second = _mm256_permute2x128_si256(first, second, 0x31);
    first = low;
}
NEWTYPE_VECTOR inline void transposeFours(Register (&rows)[4]) noexcept
{
    const Register low01 = _mm256_unpacklo_epi32(rows[0], rows[1]), high01 = _mm256_unpackhi_epi32(rows[0], rows[1]);
    const Register low23 = _mm256_unpacklo_epi32(rows[2], rows[3]), high23 = _mm256_unpackhi_epi32(rows[2], rows[3]);
    rows[0] = _mm256_unpacklo_epi64(low01, low23);
    rows[1] = _mm256_unpackhi_epi64(low01, low23);
    rows[2] = _mm256_unpacklo_epi64(high01, high23);
    rows[3] = _mm256_unpackhi_epi64(high01, high23);
}

#include "NewType/TransformVectorLoops.hpp"
#undef NEWTYPE_LANES
#undef NEWTYPE_VECTOR

}

// Only called on a processor that has SSE4.1.
namespace Vector128 {

#define NEWTYPE_VECTOR __attribute__((target("sse4.1")))
#define NEWTYPE_LANES 4
using Register = __m128i;
struct Operand {
    Register evenLanes;
    Register oddLanes;
};
struct Products {
    Register ofEvenLanes;
    Register ofOddLanes;
};

NEWTYPE_VECTOR inline Register load(const Residue* source) noexcept { return _mm_loadu_si128(reinterpret_cast<const Register*>(source)); }
NEWTYPE_VECTOR inline void store(Residue* target, Register value) noexcept { _mm_storeu_si128(reinterpret_cast<Register*>(target), value); }
NEWTYPE_VECTOR inline Register broadcast(Residue value) noexcept { return _mm_set1_epi32(static_cast<int>(value)); }
NEWTYPE_VECTOR inline Register add(Register left, Register right) noexcept { return _mm_add_epi32(left, right); }
NEWTYPE_VECTOR inline Register subtract(Register left, Register right) noexcept { return _mm_sub_epi32(left, right); }
NEWTYPE_VECTOR inline Register minimum(Register left, Register right) noexcept { return _mm_min_epu32(left, right); }
NEWTYPE_VECTOR inline Register multiplyLow(Register left, Register right) noexcept { return _mm_mullo_epi32(left, right); }

NEWTYPE_VECTOR inline Register oddLanesInEvenOnes(Register value) noexcept { return _mm_shuffle_epi32(value, 0b11110101); }
NEWTYPE_VECTOR inline Register takeOddLanes(Register even, Register odd) noexcept { return _mm_blend_epi16(even, odd, 0b11001100); }
NEWTYPE_VECTOR inline Operand operand(Register value) noexcept { return {value, oddLanesInEvenOnes(value)}; }
NEWTYPE_VECTOR inline Register registerOf(const Operand& operand) noexcept { return operand.evenLanes; }
NEWTYPE_VECTOR inline Products multiply(const Operand& left, const Operand& right) noexcept { return {_mm_mul_epu32(left.evenLanes, right.evenLanes), _mm_mul_epu32(left.oddLanes, right.oddLanes)}; }
NEWTYPE_VECTOR inline Products add(const Products& left, const Products& right) noexcept { return {_mm_add_epi64(left.ofEvenLanes, right.ofEvenLanes), _mm_add_epi64(left.ofOddLanes, right.ofOddLanes)}; }
NEWTYPE_VECTOR inline Register highHalves(const Products& products) noexcept { return takeOddLanes(oddLanesInEvenOnes(products.ofEvenLanes), products.ofOddLanes); }
NEWTYPE_VECTOR inline Register montgomeryDifference(const Products& sum, const Operand& prime, const Operand& inverse) noexcept
{
    const auto difference = [&](Register products) NEWTYPE_VECTOR { return _mm_sub_epi64(products, _mm_mul_epu32(_mm_mul_epu32(products, inverse.evenLanes), prime.evenLanes)); };
    return highHalves({difference(sum.ofEvenLanes), difference(sum.ofOddLanes)});
}

NEWTYPE_VECTOR inline Register joinHalves(Register low, Register high) noexcept { return _mm_blend_epi16(low, high, 0b11110000); }
NEWTYPE_VECTOR inline void transposeFours(Register (&rows)[4]) noexcept
{
    const Register low01 = _mm_unpacklo_epi32(rows[0], rows[1]), high01 = _mm_unpackhi_epi32(rows[0], rows[1]);
    const Register low23 = _mm_unpacklo_epi32(rows[2], rows[3]), high23 = _mm_unpackhi_epi32(rows[2], rows[3]);
    rows[0] = _mm_unpacklo_epi64(low01, low23);
    rows[1] = _mm_unpackhi_epi64(low01, low23);
    rows[2] = _mm_unpacklo_epi64(high01, high23);
    rows[3] = _mm_unpackhi_epi64(high01, high23);
}

#include "NewType/TransformVectorLoops.hpp"
#undef NEWTYPE_LANES
#undef NEWTYPE_VECTOR

}

#elif defined(NEWTYPE_NEON)

namespace Vector128 {

#define NEWTYPE_VECTOR
#define NEWTYPE_LANES 4
using Register = uint32x4_t;
using Operand = uint32x4_t;
struct Products {
    uint64x2_t ofLowLanes;
    uint64x2_t ofHighLanes;
};

inline Register load(const Residue* source) noexcept { return vld1q_u32(source); }
inline void store(Residue* target, Register value) noexcept { vst1q_u32(target, value); }
inline Register broadcast(Residue value) noexcept { return vdupq_n_u32(value); }
inline Register add(Register left, Register right) noexcept { return vaddq_u32(left, right); }
inline Register subtract(Register left, Register right) noexcept { return vsubq_u32(left, right); }
inline Register minimum(Register left, Register right) noexcept { return vminq_u32(left, right); }
inline Register multiplyLow(Register left, Register right) noexcept { return vmulq_u32(left, right); }

inline Operand operand(Register value) noexcept { return value; }
inline Register registerOf(Operand operand) noexcept { return operand; }
inline Products multiply(Operand left, Operand right) noexcept { return {vmull_u32(vget_low_u32(left), vget_low_u32(right)), vmull_high_u32(left, right)}; }
inline Products add(const Products& left, const Products& right) noexcept { return {vaddq_u64(left.ofLowLanes, right.ofLowLanes), vaddq_u64(left.ofHighLanes, right.ofHighLanes)}; }
inline Register highHalves(const Products& products) noexcept { return vuzp2q_u32(vreinterpretq_u32_u64(products.ofLowLanes), vreinterpretq_u32_u64(products.ofHighLanes)); }
inline Register montgomeryDifference(const Products& sum, Operand prime, Operand inverse) noexcept
{
    const Register lowHalves = vuzp1q_u32(vreinterpretq_u32_u64(sum.ofLowLanes), vreinterpretq_u32_u64(sum.ofHighLanes));
    return subtract(highHalves(sum), highHalves(multiply(multiplyLow(lowHalves, inverse), prime)));
}

inline Register takeOddLanes(Register even, Register odd) noexcept
{
    constexpr std::uint32_t oddLanes[4] = {0, ~std::uint32_t{0}, 0, ~std::uint32_t{0}};
    return vbslq_u32(vld1q_u32(oddLanes), odd, even);
}
inline Register joinHalves(Register low, Register high) noexcept { return vcombine_u32(vget_low_u32(low), vget_high_u32(high)); }
inline void transposeFours(Register (&rows)[4]) noexcept
{
    const uint64x2_t even01 = vreinterpretq_u64_u32(vtrn1q_u32(rows[0], rows[1])), odd01 = vreinterpretq_u64_u32(vtrn2q_u32(rows[0], rows[1]));
    const uint64x2_t even23 = vreinterpretq_u64_u32(vtrn1q_u32(rows[2], rows[3])), odd23 = vreinterpretq_u64_u32(vtrn2q_u32(rows[2], rows[3]));
    rows[0] = vreinterpretq_u32_u64(vtrn1q_u64(even01, even23));
    rows[1] = vreinterpretq_u32_u64(vtrn1q_u64(odd01, odd23));
    rows[2] = vreinterpretq_u32_u64(vtrn2q_u64(even01, even23));
    rows[3] = vreinterpretq_u32_u64(vtrn2q_u64(odd01, odd23));
}

#include "NewType/TransformVectorLoops.hpp"
#undef NEWTYPE_LANES
#undef NEWTYPE_VECTOR

}

#endif

std::atomic<VectorRegisters> largestRegistersAllowed{VectorRegisters::Bits256};

#if defined(NEWTYPE_X86) && defined(_MSC_VER)

// __builtin_cpu_supports needs the library of Clang, which the linker of Visual Studio does not look for.
__attribute__((target("xsave"))) VectorRegisters registersFoundByCpuid() noexcept
{
    constexpr int usesXsave = 1 << 27;
    constexpr int hasSse41 = 1 << 19;
    constexpr int hasAvx2 = 1 << 5;
    constexpr unsigned long long savesWideRegisters = 0b110;
    int answer[4] = {};
    __cpuid(answer, 0);
    const int lastQuestion = answer[0];
    __cpuid(answer, 1);
    const int features = answer[2];
    if (lastQuestion >= 7 && (features & usesXsave) != 0 && (_xgetbv(0) & savesWideRegisters) == savesWideRegisters) {
        __cpuidex(answer, 7, 0);
        if ((answer[1] & hasAvx2) != 0) {
            return VectorRegisters::Bits256;
        }
    }
    return (features & hasSse41) != 0 ? VectorRegisters::Bits128 : VectorRegisters::None;
}

#endif

// The processor is asked once.
VectorRegisters registersOfTheProcessor() noexcept
{
#if defined(NEWTYPE_X86)
    static const VectorRegisters available = [] {
#if defined(_MSC_VER)
        return registersFoundByCpuid();
#else
        __builtin_cpu_init();
        if (__builtin_cpu_supports("avx2") != 0) {
            return VectorRegisters::Bits256;
        }
        return __builtin_cpu_supports("sse4.1") != 0 ? VectorRegisters::Bits128 : VectorRegisters::None;
#endif
    }();
    return available;
#elif defined(NEWTYPE_NEON)
    return VectorRegisters::Bits128;
#else
    return VectorRegisters::None;
#endif
}

const VectorLoops& vectorLoops() noexcept
{
    switch (vectorRegisters()) {
#if defined(NEWTYPE_X86)
    case VectorRegisters::Bits256:
        return Vector256::loops;
#endif
#if defined(NEWTYPE_X86) || defined(NEWTYPE_NEON)
    case VectorRegisters::Bits128:
        return Vector128::loops;
#endif
    default:
        return OneResidue::loops;
    }
}

// The roots of the blocks below blockCount, a power of two, seen from a given ring: the block 1 is this ring, and its
// parts are the blocks 2, 3, then 4 to 7, and so on. Outside the memory budget.
template <class Field>
class RootsOfRing {
public:
    // The ring x^n = -1 itself, from the blocks before: r_(2^k + j) = r_(2^k) r_j for j < 2^k.
    explicit RootsOfRing(std::size_t blockCount)
        : residues(new Residue[4 * blockCount])
        , blockCount(blockCount)
    {
        const VectorLoops& loops = vectorLoops();
        const std::array<Residue*, 4> lists = listsOfResidues();
        const ConstantFactor one = Field::factor(1);
        lists[0][0] = lists[2][0] = one.constant;
        lists[1][0] = lists[3][0] = one.shoupFactor;
        for (unsigned level = 0; (std::size_t{2} << level) <= blockCount; ++level) {
            fillLevel(level, table(), Field::rootsOfPowersOfTwo[level], Field::inverseRootsOfPowersOfTwo[level], loops);
        }
    }

    // The ring of a block among the ones that `first` describes, itself too far to have its parts there: the block
    // 2^k block + j, j < 2^k, has the root r_(2^k block) r_j.
    RootsOfRing(std::size_t blockCount, std::size_t block, const RootTable& first)
        : residues(new Residue[4 * blockCount])
        , blockCount(blockCount)
    {
        const VectorLoops& loops = vectorLoops();
        // From the last level to the first one, since the root of a block is the square of the one of its first half.
        auto level = static_cast<unsigned>(std::countr_zero(blockCount)) - 1;
        Residue root = 1;
        Residue inverseRoot = 1;
        for (unsigned bit = 0; (block >> bit) != 0; ++bit) {
            if (((block >> bit) & 1) != 0) {
                root = Field::multiply(root, Field::rootsOfPowersOfTwo[bit + level]);
                inverseRoot = Field::multiply(inverseRoot, Field::inverseRootsOfPowersOfTwo[bit + level]);
            }
        }
        for (;; --level) {
            fillLevel(level, first, root, inverseRoot, loops);
            if (level == 0) {
                break;
            }
            root = Field::multiply(root, root);
            inverseRoot = Field::multiply(inverseRoot, inverseRoot);
        }
    }

    RootTable table() const noexcept
    {
        const std::array<Residue*, 4> lists = listsOfResidues();
        return {{lists[0], lists[1]}, {lists[2], lists[3]}};
    }

private:
    std::array<Residue*, 4> listsOfResidues() const noexcept { return {residues.get(), residues.get() + blockCount, residues.get() + 2 * blockCount, residues.get() + 3 * blockCount}; }

    void fillLevel(unsigned level, const RootTable& first, Residue root, Residue inverseRoot, const VectorLoops& loops) noexcept
    {
        const std::array<Residue*, 4> lists = listsOfResidues();
        multiplyRoots(level, lists[0], lists[1], first.roots, root, loops);
        multiplyRoots(level, lists[2], lists[3], first.inverseRoots, inverseRoot, loops);
    }

    static void multiplyRoots(unsigned level, Residue* products, Residue* shoupFactors, const RootList& roots, Residue factor, const VectorLoops& loops) noexcept
    {
        const std::size_t count = std::size_t{1} << level;
        if (count >= loops.lanes) {
            loops.multiplyRoots(products + count, shoupFactors + count, roots.constants, count, Field::factor(Field::multiply(factor, Field::powerOfTwo(32))), Field::constants);
            return;
        }
        for (std::size_t index = 0; index < count; ++index) {
            const ConstantFactor product = Field::factor(Field::multiply(roots.constants[index], factor));
            products[count + index] = product.constant;
            shoupFactors[count + index] = product.shoupFactor;
        }
    }

    std::unique_ptr<Residue[]> residues;
    std::size_t blockCount;
};

// A ring of n coefficients needs the roots of n / 4 blocks. Those of the rings up to this size are kept for the life of the
// program, 800 KB at most; the larger rings make those of their parts.
constexpr std::size_t largestRingOfKeptRoots = std::size_t{1} << 15;
constexpr std::size_t largestPartOfOwnRoots = std::size_t{1} << 14;

template <class Field>
class KeptRoots {
public:
    static RootTable ofRing(std::size_t size)
    {
        const std::size_t blockCount = std::max(std::min(size, largestRingOfKeptRoots) / 4, smallestBlockCount);
        std::atomic<const RootsOfRing<Field>*>& slot = slots[static_cast<std::size_t>(std::countr_zero(blockCount / smallestBlockCount))];
        if (const RootsOfRing<Field>* existing = slot.load(std::memory_order_acquire)) {
            return existing->table();
        }
        auto built = std::make_unique<RootsOfRing<Field>>(blockCount);
        // Two threads may build the same roots: the first one to publish them wins, the other copy is freed.
        const RootsOfRing<Field>* expected = nullptr;
        if (slot.compare_exchange_strong(expected, built.get(), std::memory_order_acq_rel)) {
            return built.release()->table();
        }
        return expected->table();
    }

private:
    static constexpr std::size_t smallestBlockCount = 64;
    static inline std::array<std::atomic<const RootsOfRing<Field>*>, std::countr_zero(largestRingOfKeptRoots / 4 / smallestBlockCount) + 1> slots{};
};

// From this size on, the threads share the work of one ring: the chunks of a pass, then the parts of the ring.
constexpr std::size_t parallelRingSize = std::size_t{1} << 16;
constexpr std::size_t parallelChunkLength = std::size_t{1} << 14;

// action(begin, end) on chunks of [0, length), in parallel when there are threads and enough work; length and
// minimumChunk are powers of two, so the chunks are too.
template <class Action>
void forEachChunk(std::size_t length, std::size_t minimumChunk, const Action& action)
{
    const std::size_t chunkCount = parallelism() > 1 ? std::min(std::bit_floor(4 * parallelism()), length / minimumChunk) : 1;
    if (chunkCount <= 1) {
        action(std::size_t{0}, length);
        return;
    }
    const std::size_t chunkLength = length / chunkCount;
    runInParallel(chunkCount, [&](std::size_t chunk) { action(chunk * chunkLength, (chunk + 1) * chunkLength); });
}

// left <- left * right in the ring x^size = -1, or left^2 without right.
template <class Field>
class RingProduct {
public:
    explicit RingProduct(std::size_t largestSize)
        : loops(vectorLoops())
        , table(KeptRoots<Field>::ofRing(largestSize))
        , hasEveryRoot(largestSize <= largestRingOfKeptRoots)
    {
    }

    // The product divided by 2^halvings, below 2p.
    void multiply(Residue* left, Residue* right, std::size_t size, unsigned halvings) const
    {
        multiplyParts(left, right, size, 1);
        // The loops leave size / 2^34 times the product.
        const Residue scale = Field::powerOfTwo(34 - static_cast<unsigned>(std::countr_zero(size)) - halvings);
        const ConstantFactor sumScale = Field::factor(scale);
        const ConstantFactor differenceScale = Field::factor(Field::multiply(scale, table.inverseRoots.at(1).constant));
        forEachColumn(size, [&](std::size_t part, std::size_t begin, std::size_t end) {
            if (isSplitInTwo(size)) {
                loops.joinColumnsOfTwoScaled(left, part, begin, end, sumScale, differenceScale, Field::constants);
            } else {
                loops.joinColumnsOfFourScaled(left, part, begin, end, table.inverseRoots, 1, sumScale, differenceScale, Field::constants);
            }
        });
    }

private:
    bool isSplitInTwo(std::size_t size) const noexcept { return std::countr_zero(size / loops.smallestRing) % 2 != 0; }

    // action(part, begin, end) on the columns of the parts of a ring.
    template <class Action>
    void forEachColumn(std::size_t size, const Action& action) const
    {
        const std::size_t part = size / (isSplitInTwo(size) ? 2 : 4);
        forEachChunk(part, parallelChunkLength, [&](std::size_t begin, std::size_t end) { action(part, begin, end); });
    }

    // Splits a ring, then multiplies in its parts.
    void multiplyParts(Residue* left, Residue* right, std::size_t size, std::size_t block) const
    {
        const bool inTwo = isSplitInTwo(size);
        const auto split = inTwo ? loops.splitColumnsInTwo : loops.splitColumnsInFour;
        forEachColumn(size, [&](std::size_t part, std::size_t begin, std::size_t end) {
            split(left, part, begin, end, table.roots, block, Field::constants);
            if (right != nullptr) {
                split(right, part, begin, end, table.roots, block, Field::constants);
            }
        });
        const std::size_t partCount = inTwo ? 2 : 4;
        const std::size_t partSize = size / partCount;
        const auto multiplyPart = [&](std::size_t part) { multiplyInBlock(left + part * partSize, right == nullptr ? nullptr : right + part * partSize, partSize, partCount * block + part); };
        if (size >= parallelRingSize && parallelism() > 1) {
            runInParallel(partCount, multiplyPart);
            return;
        }
        for (std::size_t part = 0; part < partCount; ++part) {
            multiplyPart(part);
        }
    }

    void multiplyInBlock(Residue* left, Residue* right, std::size_t size, std::size_t block) const
    {
        const auto multiplyInRing = right == nullptr ? loops.squareInRing : loops.multiplyInRing;
        if (hasEveryRoot) {
            multiplyInRing(left, right, size, block, table, Field::constants);
            return;
        }
        if (size <= largestPartOfOwnRoots) {
            const RootsOfRing<Field> roots(size / 4, block, table);
            multiplyInRing(left, right, size, 1, roots.table(), Field::constants);
            return;
        }
        multiplyParts(left, right, size, block);
        const auto join = isSplitInTwo(size) ? loops.joinColumnsOfTwo : loops.joinColumnsOfFour;
        forEachColumn(size, [&](std::size_t part, std::size_t begin, std::size_t end) { join(left, part, begin, end, table.inverseRoots, block, Field::constants); });
    }

    const VectorLoops& loops;
    RootTable table;
    bool hasEveryRoot;
};

// A product of n coefficients is computed modulo a multiple of degree n or more: with y = x^part, the product of y^4 + 1
// and of y^2 + 1, y + 1, both or neither, so that n is 4, 5, 6 or 7 parts, a part being a power of two.
struct TransformShape {
    TransformShape(std::size_t coefficientCount, std::size_t smallestPart) noexcept
        : part(std::max(std::bit_floor(coefficientCount) / 4, smallestPart))
        , partCount(std::max<std::size_t>((coefficientCount + part - 1) / part, 4))
    {
        if (partCount == 8) {
            part *= 2;
            partCount = 4;
        }
    }

    std::size_t size() const noexcept { return part * partCount; }

    struct Ring {
        std::size_t offset;
        std::size_t size;
        // The number of times that joining the rings doubles what it gives.
        unsigned halvings;
    };
    std::size_t ringCount() const noexcept { return partCount == 4 ? 1 : partCount == 7 ? 3
                                                                                        : 2; }
    Ring ring(std::size_t index) const noexcept
    {
        if (index == 0) {
            return {0, 4 * part, partCount == 4 ? 0U : 1U};
        }
        const unsigned halvings = partCount == 7 ? 2 : 1;
        return index == 1 && partCount != 5 ? Ring{4 * part, 2 * part, halvings} : Ring{(partCount - 1) * part, part, halvings};
    }

    std::size_t part;
    std::size_t partCount;
};

// The coefficients of a product fill registers of this many residues at most.
constexpr std::size_t coefficientAlignment = 16;
// The columns of the parts of a product that a thread finishes at once: they fit in the caches with the three primes.
constexpr std::size_t finishedColumnCount = 1024;
// A product shorter than this gains less from other threads than waking them costs.
constexpr std::size_t parallelTransformSize = std::size_t{1} << 12;
constexpr std::size_t parallelSplitLength = std::size_t{1} << 14;

// The product, or the square, of two numbers cut in coefficients of 9 digits, modulo three primes.
class ProductByTransform {
public:
    ProductByTransform(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right)
        : loops(vectorLoops())
        , product(product)
        , left(left)
        , right(right)
        , shape(roundedCoefficientCount(product.size()), 2 * loops.smallestRing)
        , size(shape.size())
        , residues(allocateResidues((right.empty() ? 3 : 6) * size + roundedCoefficientCount(left.size()) + roundedCoefficientCount(right.size())))
        , isParallel(size >= parallelTransformSize && parallelism() > 1)
    {
    }

    void compute()
    {
        split(left, leftCoefficients());
        split(right, rightCoefficients());
        const std::size_t ringCount = shape.ringCount();
        inParallel(3 * ringCount, [&](std::size_t task) { multiplyInRing(task % 3, shape.ring(task / 3)); });
        const std::size_t chunkCount = (shape.part + finishedColumnCount - 1) / finishedColumnCount;
        std::vector<Limb> carries(shape.partCount * chunkCount);
        inParallel(chunkCount, [&](std::size_t chunk) {
            const std::size_t begin = chunk * finishedColumnCount;
            finishColumns(begin, std::min(begin + finishedColumnCount, shape.part), std::span<Limb>(carries), chunk, chunkCount);
        });
        propagate(carries, chunkCount);
    }

private:
    static std::size_t roundedCoefficientCount(std::size_t limbCount) noexcept { return (2 * limbCount + coefficientAlignment - 1) / coefficientAlignment * coefficientAlignment; }

    bool isSquare() const noexcept { return right.empty(); }
    Residue* leftResidues(std::size_t prime) const noexcept { return residues.get() + prime * size; }
    Residue* rightResidues(std::size_t prime) const noexcept { return residues.get() + (3 + prime) * size; }
    std::span<Residue> leftCoefficients() const noexcept { return {residues.get() + (isSquare() ? 3 : 6) * size, roundedCoefficientCount(left.size())}; }
    std::span<Residue> rightCoefficients() const noexcept { return {leftCoefficients().data() + leftCoefficients().size(), roundedCoefficientCount(right.size())}; }

    template <class Task>
    void inParallel(std::size_t taskCount, const Task& task) const
    {
        if (isParallel) {
            runInParallel(taskCount, task);
            return;
        }
        for (std::size_t index = 0; index < taskCount; ++index) {
            task(index);
        }
    }

    // Each limb gives its two halves of 9 digits, once for the three primes; zeros fill the last register.
    void split(std::span<const Limb> limbs, std::span<Residue> coefficients) const
    {
        const auto splitLimbs = [&](std::size_t begin, std::size_t end) {
            for (std::size_t index = begin; index < end; ++index) {
                const Limb high = limbs[index] / halfLimbBase;
                coefficients[2 * index] = static_cast<Residue>(limbs[index] - high * halfLimbBase);
                coefficients[2 * index + 1] = static_cast<Residue>(high);
            }
        };
        const std::size_t chunkCount = isParallel ? limbs.size() / parallelSplitLength + 1 : 1;
        inParallel(chunkCount, [&](std::size_t chunk) { splitLimbs(chunk * limbs.size() / chunkCount, (chunk + 1) * limbs.size() / chunkCount); });
        std::fill(coefficients.begin() + static_cast<std::ptrdiff_t>(2 * limbs.size()), coefficients.end(), 0);
    }

    // The polynomial modulo x^size + 1 and a prime above 10^9 / 8.
    void reduceInto(Residue* target, std::size_t ringSize, std::span<const Residue> coefficients, const PrimeConstants& field) const noexcept
    {
        const std::size_t copied = std::min(coefficients.size(), ringSize);
        std::fill(std::copy_n(coefficients.begin(), copied, target), target + ringSize, 0);
        bool isSubtracted = true;
        for (std::size_t begin = ringSize; begin < coefficients.size(); begin += ringSize) {
            (isSubtracted ? loops.subtractCoefficients : loops.addCoefficients)(target, coefficients.data() + begin, std::min(ringSize, coefficients.size() - begin), field);
            isSubtracted = !isSubtracted;
        }
    }

    void multiplyInRing(std::size_t prime, const TransformShape::Ring& ring) const
    {
        switch (prime) {
        case 0:
            multiplyModulo<FirstPrime>(prime, ring);
            break;
        case 1:
            multiplyModulo<SecondPrime>(prime, ring);
            break;
        default:
            multiplyModulo<ThirdPrime>(prime, ring);
            break;
        }
    }

    template <class Field>
    void multiplyModulo(std::size_t prime, const TransformShape::Ring& ring) const
    {
        Residue* const leftRing = leftResidues(prime) + ring.offset;
        Residue* const rightRing = isSquare() ? nullptr : rightResidues(prime) + ring.offset;
        reduceInto(leftRing, ring.size, leftCoefficients(), Field::constants);
        if (rightRing != nullptr) {
            reduceInto(rightRing, ring.size, rightCoefficients(), Field::constants);
        }
        RingProduct<Field>(4 * shape.part).multiply(leftRing, rightRing, ring.size, ring.halvings);
    }

    // The columns [begin, end) of the parts: the rings are joined modulo each prime, then the limbs rebuilt.
    void finishColumns(std::size_t begin, std::size_t end, std::span<Limb> carries, std::size_t chunk, std::size_t chunkCount) const noexcept
    {
        joinRings(leftResidues(0), begin, end, FirstPrime::constants);
        joinRings(leftResidues(1), begin, end, SecondPrime::constants);
        joinRings(leftResidues(2), begin, end, ThirdPrime::constants);
        for (std::size_t part = 0; part < shape.partCount; ++part) {
            const std::size_t firstLimb = std::min((part * shape.part + begin) / 2, product.size());
            const std::size_t lastLimb = std::min((part * shape.part + end) / 2, product.size());
            carries[part * chunkCount + chunk] = rebuildLimbs(firstLimb, lastLimb);
        }
    }

    void joinRings(Residue* values, std::size_t begin, std::size_t end, const PrimeConstants& field) const noexcept
    {
        const std::size_t part = shape.part;
        switch (shape.partCount) {
        case 4:
            break;
        case 5:
            loops.joinFourPartsAndOne(values, part, begin, end, field);
            break;
        case 6:
            loops.joinTwoPartsAndOne(values, 2 * part, begin, end, field);
            loops.joinTwoPartsAndOne(values, 2 * part, part + begin, part + end, field);
            break;
        default:
            loops.joinTwoPartsAndOne(values + 4 * part, part, begin, end, field);
            loops.joinFourPartsAndThree(values, part, begin, end, field);
            break;
        }
    }

    // A limb gathers two coefficients: c0 + 10^9 c1 = (r1 + 10^9 r1') + p1 (t2 + 10^9 t2') + p1 p2 (t3 + 10^9 t3'), below
    // 2^113. Returns the carry out of the limbs [begin, end), computed with no carry coming in: below 2^54, one limb.
    Limb rebuildLimbs(std::size_t begin, std::size_t end) const noexcept
    {
        Residue* const first = leftResidues(0) + 2 * begin;
        Residue* const second = leftResidues(1) + 2 * begin;
        Residue* const third = leftResidues(2) + 2 * begin;
        loops.computeGarnerDigits(first, second, third, 2 * (end - begin));
        const std::span<Limb> limbs = product.subspan(begin, end - begin);
        Uint128 carry = 0;
        for (std::size_t index = 0; index < limbs.size(); ++index) {
            const std::uint64_t firstDigits = first[2 * index] + halfLimbBase * first[2 * index + 1];
            const std::uint64_t secondDigits = second[2 * index] + halfLimbBase * second[2 * index + 1];
            const std::uint64_t thirdDigits = third[2 * index] + halfLimbBase * third[2 * index + 1];
            const Uint128 value = firstDigits + static_cast<Uint128>(secondDigits) * firstPrime + static_cast<Uint128>(thirdDigits) * productOfFirstTwo + carry;
            const WideDivision split = divideAnyByLimbBase(value);
            limbs[index] = split.remainder;
            carry = split.quotient;
        }
        return static_cast<Limb>(carry);
    }

    // The carries between the columns finished apart go up in order.
    void propagate(std::span<const Limb> carries, std::size_t chunkCount) const noexcept
    {
        Limb carry = 0;
        for (std::size_t index = 0; index < carries.size(); ++index) {
            const std::size_t firstLimb = std::min((index / chunkCount * shape.part + index % chunkCount * finishedColumnCount) / 2, product.size());
            const std::span<Limb> limbs = product.subspan(firstLimb);
            if (carry != 0) {
                [[maybe_unused]] const Limb overflow = addLimb(limbs, limbs, carry);
                assert(overflow == 0);
            }
            carry = carries[index];
        }
        assert(carry == 0);
    }

    const VectorLoops& loops;
    std::span<Limb> product;
    std::span<const Limb> left;
    std::span<const Limb> right;
    TransformShape shape;
    std::size_t size;
    ResidueBuffer residues;
    bool isParallel;
};

void multiplyOrSquare(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right)
{
    if (product.size() > longestTransformProduct) {
        throw std::length_error("NewType: the operands are too large for one transform");
    }
    ProductByTransform(product, left, right).compute();
}

}

void multiplyByTransform(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right)
{
    assert(product.size() == left.size() + right.size());
    if (left.empty() || right.empty()) {
        std::fill(product.begin(), product.end(), 0);
        return;
    }
    multiplyOrSquare(product, left, right);
}

void squareByTransform(std::span<Limb> square, std::span<const Limb> value)
{
    assert(square.size() == 2 * value.size());
    if (value.empty()) {
        return;
    }
    multiplyOrSquare(square, value, {});
}

VectorRegisters vectorRegisters() noexcept { return std::min(registersOfTheProcessor(), largestRegistersAllowed.load(std::memory_order_relaxed)); }

void limitVectorRegisters(VectorRegisters most) noexcept { largestRegistersAllowed.store(most, std::memory_order_relaxed); }

}
