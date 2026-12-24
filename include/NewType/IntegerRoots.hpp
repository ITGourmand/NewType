#pragma once

#include "NewType/Value.hpp"

#include <cstdint>
#include <optional>

namespace NewType::Internal {

struct IntegerRoot {
    Value root; // floor(n^(1 / degree))
    bool isExact; // root^degree is n
};
// n is an integer that is not negative.
[[nodiscard]] IntegerRoot integerSquareRoot(const Value& n);
// degree >= 1.
[[nodiscard]] IntegerRoot integerRoot(const Value& n, std::uint64_t degree);
// The root of a positive decimal when it is a decimal, nothing when it is irrational: its remainders tell it for nearly
// every long one, and the powers of ten that it holds count for nothing.
[[nodiscard]] std::optional<Value> exactRoot(const Value& positive, std::uint64_t degree);

struct TruncatedRoot {
    Value root;
    bool isExact;
};
// The square root of a value that is not negative, truncated to significantDigits digits.
[[nodiscard]] TruncatedRoot squareRootTruncated(const Value& value, std::int64_t significantDigits);

}
