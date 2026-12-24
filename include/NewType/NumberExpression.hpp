#pragma once

#include "NewType/DecimalExpression.hpp"
#include "NewType/Expression.hpp"
#include "NewType/Number.hpp"

namespace NewType::Expressions {

// Exact evaluation: "1/3 * 3" is 1, never 0.999..., "sqrt(2)^2" is 2, "sin(pi/6)" is 1/2, and "10**40**40 - 1" is
// a giant of 40^40 nines. Nothing is rounded: the functions keep the exact form of their result, whose digits are
// computed when they are shown.
//   Functions: sqrt cbrt root(x, n) pow(x, y) exp ln log(x[, base]) log10 log2 sin cos tan asin acos atan sinh cosh
//   tanh abs sign floor ceil trunc round(x[, places]) min max. Constants: pi, e (or euler), tau.
// The numbers too long to be stored take the arithmetic, the comparisons, abs, sign, floor, ceil, trunc, round,
// min, max, the integer powers, log10 of a power of ten and the roots that are exact.
class NumberTraits {
public:
    using Value = Number;

    [[nodiscard]] Value parseNumber(std::string_view text, std::size_t position) const;
    [[nodiscard]] std::optional<Value> symbol(std::string_view name) const;
    [[nodiscard]] Value unary(Op op, const Value& operand) const;
    [[nodiscard]] Value binary(Op op, const Value& left, const Value& right) const;
    [[nodiscard]] int compare(const Value& left, const Value& right) const { return Number::compare(left, right); }
    [[nodiscard]] Value call(std::string_view name, std::span<const Value> arguments, std::size_t position) const;
    // True for the names that call() knows.
    [[nodiscard]] static bool hasFunction(std::string_view name);
};

static_assert(NumericTraits<NumberTraits>);

[[nodiscard]] Number evaluateToNumber(std::string_view expression);

}
