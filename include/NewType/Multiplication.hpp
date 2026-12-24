#pragma once

#include "NewType/LimbArithmetic.hpp"
#include "NewType/NumberTheoreticTransform.hpp"

#include <memory>
#include <span>

namespace NewType::Internal {

// From which length of the operands, in limbs, each algorithm takes over. Changing them changes no result.
struct AlgorithmThresholds {
    std::size_t karatsuba;
    std::size_t transform;
};

struct MultiplicationThresholds {
    AlgorithmThresholds products;
    AlgorithmThresholds squares;
};

// The best ones for the transforms on these registers, measured with tests/bench/KernelBenchmarks.cpp: the groups
// "thresholds", "128bit thresholds" and "portable thresholds".
[[nodiscard]] MultiplicationThresholds measuredMultiplicationThresholds(VectorRegisters registers) noexcept;

// The ones in use: those of the processor at the start.
[[nodiscard]] MultiplicationThresholds multiplicationThresholds() noexcept;
void setMultiplicationThresholds(MultiplicationThresholds thresholds) noexcept;

// An external engine (a GPU, another library), offered the products whose shorter operand is long enough; when it
// declines or there is none, the processor multiplies. NewType ships no such engine.
class LargeMultiplicationBackend {
public:
    virtual ~LargeMultiplicationBackend() = default;
    [[nodiscard]] virtual std::size_t minimumShorterOperandLength() const noexcept = 0;
    // Writes left * right to product, of left.size() + right.size() limbs, and returns true; or returns false.
    [[nodiscard]] virtual bool tryMultiply(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right) noexcept = 0;
};

// nullptr removes the engine.
void setLargeMultiplicationBackend(std::shared_ptr<LargeMultiplicationBackend> backend) noexcept;

// product = left * right with product.size() == left.size() + right.size(); product overlaps neither operand.
void multiplyLimbs(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right);
void squareLimbs(std::span<Limb> square, std::span<const Limb> value);
// Without leading zeros.
[[nodiscard]] Limbs multiplyLimbs(std::span<const Limb> left, std::span<const Limb> right);

// A column of at most this many products adds up in 128 bits.
inline constexpr std::size_t longestColumn = 256;
// The length + 2 upper limbs of left * right, for two numbers of `length` limbs, from 3 to longestColumn. What the
// columns below would carry is left out: less than length units of the second limb written.
void multiplyHigh(Limb* product, const Limb* left, const Limb* right, std::size_t length) noexcept;
void squareHigh(Limb* square, const Limb* value, std::size_t length) noexcept;

// One algorithm at the top level, its sub-products chosen by size: for the tests and the measures of thresholds.
// Karatsuba needs the shorter operand longer than half the longer one; other operands go to multiplyLimbs.
void multiplySchoolbook(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right);
void squareSchoolbook(std::span<Limb> square, std::span<const Limb> value);
void multiplyKaratsuba(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right);
void squareKaratsuba(std::span<Limb> square, std::span<const Limb> value);

}
