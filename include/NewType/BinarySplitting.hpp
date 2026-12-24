#pragma once

#include "NewType/Ball.hpp"
#include "NewType/BallFunctions.hpp"
#include "NewType/ThreadPool.hpp"

#include <cstdint>

namespace NewType::Internal {

// Series summed by binary splitting: the terms are put together by halves, as fractions of longer and longer
// integers, and one division gives the sum. The time grows a little faster than the number of digits, where the usual
// sum of n terms of n digits takes much longer from some tens of thousands of digits on.

// What an index adds: the term k is a(k) p(first) ... p(k) / (b(k) q(first) ... q(k)).
struct SeriesFactors {
    Value p;
    Value q;
    Value b;
    Value a;
};

struct SeriesSum {
    Value p;
    Value q;
    Value b;
    Value t; // the sum of the terms is t / (b q)

    [[nodiscard]] Ball quotient(std::int64_t digits) const;
};

// The terms from first to last - 1, at least one.
[[nodiscard]] SeriesSum sumOfSeries(std::int64_t first, std::int64_t last, FunctionReference<SeriesFactors(std::int64_t)> factorsOf);

// The functions of BallFunctions.hpp for an exact argument and many digits. |argument| <= 1.
[[nodiscard]] Ball exponentialBySplitting(const Value& argument, std::int64_t digits);
[[nodiscard]] SineAndCosine sineAndCosineBySplitting(const Value& angle, std::int64_t digits);
[[nodiscard]] Ball arctangentBySplitting(const Value& argument, std::int64_t digits);

}
