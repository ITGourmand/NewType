#pragma once

#include "NewType/DecimalNumber.hpp"
#include "NewType/Expression.hpp"

#include <type_traits>

namespace NewType::Expressions {

// Decimal evaluation: + - * and the powers by a natural number are exact, / and the functions keep `digits`
// significant digits (the quotient truncated, the functions rounded once from their exact value). Constants pi,
// e (or euler) and tau; names are case insensitive.
class DecimalTraits {
public:
    using Value = Decimal;

    explicit DecimalTraits(std::int64_t digits = Decimal::defaultDivisionPrecision);

    [[nodiscard]] Value parseNumber(std::string_view text, std::size_t position) const;
    [[nodiscard]] std::optional<Value> symbol(std::string_view name) const;
    [[nodiscard]] Value unary(Op op, const Value& a) const;
    [[nodiscard]] Value binary(Op op, const Value& a, const Value& b) const;
    [[nodiscard]] int compare(const Value& a, const Value& b) const { return a.compare(b); }
    [[nodiscard]] Value call(std::string_view name, std::span<const Value> args, std::size_t position) const;
    // True for the names that call() knows.
    [[nodiscard]] static bool hasFunction(std::string_view name);

private:
    std::int64_t digits_;
};

static_assert(NumericTraits<DecimalTraits>);
static_assert(NumericTraits<DoubleTraits>);

[[nodiscard]] Decimal evaluateToDecimal(std::string_view expression, std::int64_t digits = Decimal::defaultDivisionPrecision);

// Evaluates in Decimal, then converts to double, Decimal, Integer or Fractional: evaluateAs<Integer>("7 / 2") is 3.
template <typename N>
[[nodiscard]] N evaluateAs(std::string_view expression, std::int64_t digits = Decimal::defaultDivisionPrecision)
{
    if constexpr (std::is_same_v<N, double>) {
        DoubleTraits traits;
        return evaluate(expression, traits);
    } else {
        return N(evaluateToDecimal(expression, digits));
    }
}

}

namespace NewType {
using Expressions::evaluateAs;
}
