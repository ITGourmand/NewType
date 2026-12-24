#pragma once

#include "NewType/Ball.hpp"

#include <cstdint>

namespace NewType::Internal {

// pi, e and the logarithms of integers, by binary splitting: quasi-linear in the number of digits. The digits already
// computed are kept, and read when as many or fewer are asked for again.

[[nodiscard]] Ball piBall(std::int64_t digits);
// Without the memory of piBall, for the measurements.
[[nodiscard]] Ball computePiForBenchmark(std::int64_t digits);
[[nodiscard]] Ball eulerBall(std::int64_t digits);

inline constexpr std::int64_t largestIntegerWithAKnownLogarithm = std::int64_t{1} << 31;
// ln(integer) for an integer from 1 to largestIntegerWithAKnownLogarithm, not included.
[[nodiscard]] Ball logarithmOfInteger(std::uint64_t integer, std::int64_t digits);

}
