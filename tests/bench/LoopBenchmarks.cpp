#include "NewType/DecimalNumber.hpp"
#include "NewType/Number.hpp"
#include "NewType/Rational.hpp"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <print>
#include <string>

using namespace NewType;

namespace {

volatile std::uint64_t resultSink;

bool groupRequested(int argumentCount, char** arguments, const char* group)
{
    if (argumentCount < 2) {
        return true;
    }
    for (int index = 1; index < argumentCount; ++index) {
        if (std::strstr(group, arguments[index]) != nullptr) {
            return true;
        }
    }
    return false;
}

template <class Loop>
void reportLoop(std::string_view label, std::uint64_t iterations, Loop&& loop)
{
    const auto start = std::chrono::steady_clock::now();
    loop();
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::println("  {:<58} {:>8.2f} ns per iteration", label, seconds * 1e9 / static_cast<double>(iterations));
}

void benchmarkIntegerLoops(std::uint64_t iterations)
{
    std::println("== Integer loops ({} iterations)", iterations);
    reportLoop("a += 2", iterations, [&] {
        Integer accumulator;
        const Integer two(2);
        for (std::uint64_t index = 0; index < iterations; ++index) {
            accumulator += two;
        }
        resultSink = static_cast<std::uint64_t>(accumulator.toInt64());
    });
    reportLoop("a += 2 (builtin operand)", iterations, [&] {
        Integer accumulator;
        for (std::uint64_t index = 0; index < iterations; ++index) {
            accumulator += 2;
        }
        resultSink = static_cast<std::uint64_t>(accumulator.toInt64());
    });
    reportLoop("for (Integer i = 0; i < n; ++i) sum += i", iterations, [&] {
        Integer sum;
        const Integer limit(iterations);
        for (Integer index(0); index < limit; ++index) {
            sum += index;
        }
        resultSink = sum.significantDigitCount();
    });
    reportLoop("a = a + b - c (three small integers)", iterations, [&] {
        Integer accumulator(1);
        const Integer added(1234567), removed(1234560);
        for (std::uint64_t index = 0; index < iterations; ++index) {
            accumulator = accumulator + added - removed;
        }
        resultSink = static_cast<std::uint64_t>(accumulator.toInt64());
    });
    reportLoop("a *= 3, back to 1 above 10^17", iterations, [&] {
        Integer accumulator(1);
        const Integer three(3), limit(100'000'000'000'000'000);
        for (std::uint64_t index = 0; index < iterations; ++index) {
            accumulator *= three;
            if (accumulator > limit) {
                accumulator = Integer(1);
            }
        }
        resultSink = static_cast<std::uint64_t>(accumulator.toInt64());
    });
    reportLoop("a += 2 across 10^18 (two limbs)", iterations, [&] {
        Integer accumulator("999999999999999990");
        const Integer two(2);
        for (std::uint64_t index = 0; index < iterations; ++index) {
            accumulator += two;
        }
        resultSink = accumulator.significantDigitCount();
    });
    reportLoop("a -= 3 through zero", iterations, [&] {
        Integer accumulator(static_cast<std::int64_t>(iterations));
        const Integer three(3);
        for (std::uint64_t index = 0; index < iterations; ++index) {
            accumulator -= three;
        }
        resultSink = accumulator.significantDigitCount();
    });
    reportLoop("if (i % 7 == 0) ++count", iterations, [&] {
        Integer count;
        const Integer limit(iterations);
        for (Integer index(0); index < limit; ++index) {
            if (index % 7 == 0) {
                ++count;
            }
        }
        resultSink = static_cast<std::uint64_t>(count.toInt64());
    });
}

void benchmarkDecimalLoops(std::uint64_t iterations)
{
    std::println("== Decimal loops ({} iterations)", iterations);
    reportLoop("x += 0.1", iterations, [&] {
        Decimal accumulator;
        const Decimal step("0.1");
        for (std::uint64_t index = 0; index < iterations; ++index) {
            accumulator += step;
        }
        resultSink = accumulator.significantDigitCount();
    });
    reportLoop("x = x * 1.0001 rounded to 12 places", iterations, [&] {
        Decimal accumulator(1);
        const Decimal factor("1.0001");
        for (std::uint64_t index = 0; index < iterations; ++index) {
            accumulator *= factor;
            accumulator.roundAt(-12);
            if (accumulator > 2) {
                accumulator = Decimal(1);
            }
        }
        resultSink = accumulator.significantDigitCount();
    });
    reportLoop("total += price * quantity", iterations, [&] {
        Decimal total;
        const Decimal price("19.99");
        const Decimal quantity(3);
        for (std::uint64_t index = 0; index < iterations; ++index) {
            total += price * quantity;
        }
        resultSink = total.significantDigitCount();
    });
    reportLoop("x < limit", iterations, [&] {
        const Decimal value("123.456"), limit("123.457");
        std::uint64_t below = 0;
        for (std::uint64_t index = 0; index < iterations; ++index) {
            below += value < limit ? 1 : 0;
        }
        resultSink = below;
    });
}

// The type that also holds giants and irrational numbers, counting with integers.
void benchmarkNumberLoops(std::uint64_t iterations)
{
    std::println("== Number loops ({} iterations)", iterations);
    reportLoop("a += 2 (builtin operand)", iterations, [&] {
        Number accumulator;
        for (std::uint64_t index = 0; index < iterations; ++index) {
            accumulator += 2;
        }
        resultSink = accumulator.rational().numerator().toUint64();
    });
    reportLoop("for (Number i = 0; i < n; ++i) sum += i", iterations, [&] {
        Number sum;
        const Number limit(iterations);
        for (Number index = 0; index < limit; ++index) {
            sum += index;
        }
        resultSink = sum.rational().numerator().significantDigitCount();
    });
}

void benchmarkRationalLoops(std::uint64_t iterations)
{
    std::println("== Rational loops ({} iterations)", iterations);
    reportLoop("r += 1/3", iterations, [&] {
        Rational accumulator;
        const Rational third(Integer(1), Integer(3));
        for (std::uint64_t index = 0; index < iterations; ++index) {
            accumulator += third;
        }
        resultSink = accumulator.numerator().significantDigitCount();
    });
    reportLoop("r = r * 2/3 + 1", iterations, [&] {
        Rational accumulator(1);
        const Rational factor(Integer(2), Integer(3)), one(1);
        for (std::uint64_t index = 0; index < iterations; ++index) {
            accumulator = accumulator * factor + one;
            if (index % 32 == 31) {
                accumulator = Rational(1);
            }
        }
        resultSink = accumulator.numerator().significantDigitCount();
    });
}

}

// LoopBenchmarks [iterations] [group ...]: the cost of one iteration of tight loops on small numbers.
int main(int argumentCount, char** arguments)
{
    std::uint64_t iterations = 20'000'000;
    int firstGroup = 1;
    if (argumentCount > 1 && arguments[1][0] >= '0' && arguments[1][0] <= '9') {
        iterations = std::stoull(arguments[1]);
        firstGroup = 2;
    }
    if (groupRequested(argumentCount - firstGroup + 1, arguments + firstGroup - 1, "integer")) {
        benchmarkIntegerLoops(iterations);
    }
    if (groupRequested(argumentCount - firstGroup + 1, arguments + firstGroup - 1, "decimal")) {
        benchmarkDecimalLoops(iterations);
    }
    if (groupRequested(argumentCount - firstGroup + 1, arguments + firstGroup - 1, "number")) {
        benchmarkNumberLoops(iterations);
    }
    if (groupRequested(argumentCount - firstGroup + 1, arguments + firstGroup - 1, "rational")) {
        benchmarkRationalLoops(iterations / 20);
    }
    return 0;
}
