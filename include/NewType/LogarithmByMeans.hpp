#pragma once

#include "NewType/Ball.hpp"

#include <cstdint>

namespace NewType::Internal {

// ln(argument) for argument > 0, by the arithmetic-geometric mean: some tens of products and square roots, whose number
// grows as the logarithm of the number of digits.
[[nodiscard]] Ball logarithmByMeans(const Value& argument, std::int64_t digits);
// The number of digits from which it takes less time than a series.
inline constexpr std::int64_t fewestDigitsForLogarithmByMeans = 1300;

// exp(argument), from a third of its digits and the logarithm of the number that they make. |argument| < 10^18.
[[nodiscard]] Ball exponentialByMeans(const Value& argument, std::int64_t digits);
// Between these numbers of digits, it takes less time than a series of numbers in fixed point and than binary splitting.
inline constexpr std::int64_t fewestDigitsForExponentialByMeans = 3200;
inline constexpr std::int64_t mostDigitsForExponentialByMeans = 15'000;

}
