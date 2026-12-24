#pragma once

#include "NewType/Ball.hpp"
#include "NewType/BallFunctions.hpp"
#include "NewType/FixedPoint.hpp"

#include <cstdint>

namespace NewType::Internal {

// The functions of BallFunctions.hpp for an exact argument and up to some thousands of digits: series of numbers in fixed
// point, which allocate nothing. Their time grows faster than the square of the number of digits: beyond this limit,
// binary splitting is about as fast.
inline constexpr std::int64_t mostDigitsInFixedPoint = static_cast<std::int64_t>(FixedPoint::mostPlaces) * digitsPerLimb - 100;

// |argument| < 10^18.
[[nodiscard]] Ball exponentialInFixedPoint(const Value& argument, std::int64_t digits);
// argument > 0.
[[nodiscard]] Ball logarithmInFixedPoint(const Value& argument, std::int64_t digits);
// |angle| < 10^18, not zero.
[[nodiscard]] SineAndCosine sineAndCosineInFixedPoint(const Value& angle, std::int64_t digits);
// Numbers below 10^-mostZerosOfAnArgument: they are multiplied by a series near 1, and their own zeros need no places.
inline constexpr std::int64_t mostZerosOfAnArgument = 9;
// sinh(argument) and cosh(argument) for such a number, not zero.
[[nodiscard]] SineAndCosine hyperbolicSineAndCosineOfSmall(const Value& argument, std::int64_t digits);
// argument > 0.
[[nodiscard]] Ball arctangentInFixedPoint(const Value& argument, std::int64_t digits);
// radicand > 0, 2 <= degree <= largestDegreeInFixedPoint.
inline constexpr std::uint64_t largestDegreeInFixedPoint = 8;
[[nodiscard]] Ball rootInFixedPoint(const Value& radicand, std::uint64_t degree, std::int64_t digits);

}
