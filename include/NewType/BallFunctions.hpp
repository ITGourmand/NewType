#pragma once

#include "NewType/Ball.hpp"
#include "NewType/Errors.hpp"
#include "NewType/MemoryBudget.hpp"
#include "NewType/Rounding.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace NewType::Internal {

// Every function returns a ball that holds the exact value for every number of the ball it is given. It works
// with about `digits` significant digits, and the radius of the result tells how many of them are right.

// Throws std::overflow_error when the result is out of the range of the exponents.
[[nodiscard]] Ball exponentialOf(const Ball& argument, std::int64_t digits);
// Throws std::domain_error for an argument that is certainly not positive.
[[nodiscard]] Ball naturalLogarithmOf(const Ball& argument, std::int64_t digits);

struct SineAndCosine {
    Ball sine;
    Ball cosine;
};
[[nodiscard]] SineAndCosine sineAndCosineOf(const Ball& angle, std::int64_t digits);
[[nodiscard]] Ball arctangentOf(const Ball& argument, std::int64_t digits);
// The positive root of a positive number.
[[nodiscard]] Ball rootOf(const Ball& radicand, std::uint64_t degree, std::int64_t digits);
[[nodiscard]] Ball quotientBall(const Value& numerator, const Value& denominator, std::int64_t digits);

// The digits that the ball settles: those of its middle above its radius. Unbounded for an exact ball, negative
// when the radius is above the middle.
[[nodiscard]] std::int64_t settledDigits(const Ball& ball) noexcept;

// The rounding shared by every number of the ball, when there is only one.
[[nodiscard]] std::optional<Value> roundedIfCertain(const Ball& ball, const Precision& precision);

// Working digits beyond which a rounding or a comparison gives up.
inline constexpr std::int64_t defaultDecisionDigits = 20'000;

// The only decimal of the ball on which the rounding may turn, nothing while the ball is too wide to tell.
[[nodiscard]] std::optional<Value> onlyBoundaryIn(const Ball& ball, const Precision& precision);
// The rounding of a number that no digit asked for tells from the boundary: it is the boundary itself for side 0, just
// above it for 1, just below it for -1.
[[nodiscard]] Value roundedBeside(const Value& boundary, int side, const Precision& precision);

// The exact value rounded once: evaluate(digits) is called with more and more digits until its ball lies on one
// side of every rounding boundary. sideOf(decimal) may tell sooner on which side of the last one the value is, with the
// sides of roundedBeside. Throws Undecidable when decisionDigits digits do not settle it, which happens for a value on
// a boundary without a proof.
// A sum whose terms are far above it says how many digits they have before the point: they come first.
template <class Evaluate, class SideOf>
[[nodiscard]] Value roundedOnce(Evaluate&& evaluate, const Precision& precision, std::int64_t decisionDigits, SideOf&& sideOf, std::int64_t digitsBeforeThePoint = 0)
{
    if (precision.count() > maximumDecimalExponent || precision.count() < -maximumDecimalExponent) {
        throw std::overflow_error("NewType: exponent out of range");
    }
    const bool placesAsked = precision.kind() == Precision::Kind::DecimalPlaces;
    std::int64_t digits = digitsBeforeThePoint + (placesAsked ? 16 : precision.count() + 8);
    std::int64_t limit = digits + decisionDigits;
    bool reachedLastPlace = !placesAsked;
    std::optional<Value> triedBoundary;
    for (;;) {
        requireMemoryForDigits(digits);
        std::optional<Ball> ball;
        try {
            ball = evaluate(digits);
        } catch (const InsufficientPrecision&) {
        }
        if (ball) {
            if (ball->isExact()) {
                return ball->mid().rounded(precision);
            }
            if (std::optional<Value> rounded = roundedIfCertain(*ball, precision)) {
                return std::move(*rounded);
            }
            if (!reachedLastPlace && !ball->mid().isZero()) {
                reachedLastPlace = true;
                const std::int64_t needed = (digitsBeforeThePoint > 0 ? digitsBeforeThePoint : ball->mid().leadingDigitExponent()) + precision.count() + 8;
                if (needed > digits) {
                    digits = needed;
                    limit = std::max(limit, needed + decisionDigits);
                    continue;
                }
            }
            if (std::optional<Value> boundary = onlyBoundaryIn(*ball, precision); boundary && !(triedBoundary && Value::equal(*boundary, *triedBoundary))) {
                // The side of zero says nothing of the first digits.
                if (const std::optional<int> side = sideOf(*boundary); side && (*side == 0 || placesAsked || !boundary->isZero())) {
                    return roundedBeside(*boundary, *side, precision);
                }
                triedBoundary = std::move(boundary);
            }
        }
        if (digits >= limit) {
            throw Undecidable("NewType: " + std::to_string(digits) + " digits do not tell which way the value rounds");
        }
        digits = std::min(limit, digits + std::max((digits - digitsBeforeThePoint) / 2 + 8, digitsBeforeThePoint / 8));
    }
}

template <class Evaluate>
[[nodiscard]] Value roundedOnce(Evaluate&& evaluate, const Precision& precision, std::int64_t decisionDigits = defaultDecisionDigits)
{
    return roundedOnce(std::forward<Evaluate>(evaluate), precision, decisionDigits, [](const Value&) { return std::optional<int>(); });
}

}
