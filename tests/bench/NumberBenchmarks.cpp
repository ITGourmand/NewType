#include "NewType/DecimalNumber.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/Rational.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <format>
#include <limits>
#include <print>
#include <random>
#include <string>

using namespace NewType;

namespace {

volatile std::size_t resultSink;

// Without arguments every group runs; otherwise only the groups whose name contains an argument.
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

// The fastest of five rounds: the first one also builds the tables of the kernels.
template <class Operation>
double secondsPerOperation(int repetitions, Operation&& operation)
{
    double fastest = std::numeric_limits<double>::infinity();
    for (int round = 0; round < 5; ++round) {
        const auto start = std::chrono::steady_clock::now();
        for (int repetition = 0; repetition < repetitions; ++repetition) {
            operation();
        }
        fastest = std::min(fastest, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() / repetitions);
    }
    return fastest;
}

void report(std::string_view label, double seconds)
{
    if (seconds < 1e-6) {
        std::println("  {:<46} {:>10.1f} ns", label, seconds * 1e9);
    } else if (seconds < 1e-3) {
        std::println("  {:<46} {:>10.2f} µs", label, seconds * 1e6);
    } else if (seconds < 1) {
        std::println("  {:<46} {:>10.2f} ms", label, seconds * 1e3);
    } else {
        std::println("  {:<46} {:>10.3f} s", label, seconds);
    }
}

std::string randomDigits(std::size_t count, unsigned seed)
{
    std::mt19937_64 generator(seed);
    std::string digits(count, '7');
    for (std::size_t index = 1; index < count; ++index) {
        digits[index] = static_cast<char>('0' + generator() % 10);
    }
    return digits;
}

void benchmarkSmallOperations()
{
    std::println("== small numbers");
    const Decimal left("123.456");
    const Decimal right("0.000000001");
    Decimal accumulator;
    report("accumulator += small number", secondsPerOperation(1'000'000, [&] { accumulator += right; }));
    report("a + b", secondsPerOperation(1'000'000, [&] { resultSink = (left + right).isZero(); }));
    report("a * b", secondsPerOperation(1'000'000, [&] { resultSink = (left * right).isZero(); }));
    report("a / 3 (50 digits)", secondsPerOperation(200'000, [&] { resultSink = (left / Decimal("3")).isZero(); }));
    report("parse \"123.456789\"", secondsPerOperation(1'000'000, [&] { resultSink = Decimal("123.456789").isZero(); }));
    report("toString", secondsPerOperation(1'000'000, [&] { resultSink = left.toString().size(); }));
    report("compare", secondsPerOperation(1'000'000, [&] { resultSink = static_cast<std::size_t>(left.compare(right)); }));
}

void benchmarkMultiplication()
{
    std::println("== product of two n-digit integers");
    for (std::size_t digitCount : {100u, 1'000u, 10'000u, 100'000u, 1'000'000u}) {
        const Integer left(randomDigits(digitCount, 1));
        const Integer right(randomDigits(digitCount, 2));
        const int repetitions = digitCount <= 1'000 ? 2000 : (digitCount <= 10'000 ? 100 : (digitCount <= 100'000 ? 5 : 1));
        report(std::format("n = {}", digitCount), secondsPerOperation(repetitions, [&] { resultSink = (left * right).isZero(); }));
    }
}

void benchmarkDivision()
{
    std::println("== division");
    const Decimal one("1");
    const Decimal seven("7");
    report("1/7 to 50 digits", secondsPerOperation(100'000, [&] { resultSink = (one / seven).isZero(); }));
    report("1/7 to 1000 digits", secondsPerOperation(2'000, [&] { resultSink = Math::divide(one, seven, 1000).isZero(); }));
    report("1/7 to 100000 digits", secondsPerOperation(3, [&] { resultSink = Math::divide(one, seven, 100'000).isZero(); }));
    const Integer dividend(randomDigits(20'000, 1));
    const Integer divisor(randomDigits(10'000, 2));
    report("integer 20000 / 10000 digits", secondsPerOperation(5, [&] { resultSink = (dividend / divisor).isZero(); }));
    const Integer largeDividend(randomDigits(600'000, 1));
    const Integer largeDivisor(randomDigits(300'000, 2));
    report("integer 600000 / 300000 digits (Newton)", secondsPerOperation(1, [&] { resultSink = (largeDividend / largeDivisor).isZero(); }));
}

void benchmarkFunctions()
{
    std::println("== functions, a new argument each time");
    struct Function {
        const char* name;
        Decimal (*compute)(const Decimal& argument, std::int64_t digits);
    };
    const Function functions[] = {
        {"sqrt(x)", [](const Decimal& argument, std::int64_t digits) { return Math::sqrt(argument, digits); }},
        {"exp(x)", [](const Decimal& argument, std::int64_t digits) { return Math::exp(argument, digits); }},
        {"ln(x)", [](const Decimal& argument, std::int64_t digits) { return Math::ln(argument, digits); }},
        {"sin(x)", [](const Decimal& argument, std::int64_t digits) { return Math::sin(argument, digits); }},
        {"atan(x)", [](const Decimal& argument, std::int64_t digits) { return Math::atan(argument, digits); }},
    };
    for (const Function& function : functions) {
        for (const std::int64_t digits : {16, 50, 100, 1000}) {
            Decimal argument;
            const Decimal step("0.0009765625");
            report(std::format("{} to {} digits", function.name, digits), secondsPerOperation(digits <= 100 ? 2'000 : 50, [&] {
                argument += step;
                resultSink = function.compute(argument, digits).isZero();
            }));
        }
    }
}

void benchmarkSparseNumbers()
{
    std::println("== astronomic sparse numbers (cost independent of the size)");
    const Decimal huge("1e1000000000");
    const Decimal one("1");
    report("(10^(10^9) + 1) - 10^(10^9)", secondsPerOperation(100'000, [&] { resultSink = ((huge + one) - huge).isZero(); }));
    report("(10^(10^9) - 1) + 1", secondsPerOperation(100'000, [&] { resultSink = ((huge - one) + one).isZero(); }));
    report("10^(10^9) * 10^(-10^9)", secondsPerOperation(100'000, [&] { resultSink = (huge * Decimal("1e-1000000000")).isZero(); }));
    report("comparison of 10^(10^9) + 1 and 10^(10^9) - 1", secondsPerOperation(100'000, [&] { resultSink = static_cast<std::size_t>((huge + one).compare(huge - one)); }));
}

void benchmarkRationals()
{
    std::println("== exact fractions and repeating expansions");
    const Rational third(1, 3);
    const Rational seventh(1, 7);
    const Rational reciprocalOfLargePrime(1, 1000000007);
    report("1/7: 100000 decimal places", secondsPerOperation(20, [&] { resultSink = seventh.toFixedPlaces(100'000).size(); }));
    report("1/7: repeating block 142857", secondsPerOperation(20'000, [&] { resultSink = seventh.decimalExpansion().periodLength(); }));
    report("1/9973: block of 9972 digits", secondsPerOperation(200, [&] { resultSink = Rational(1, 9973).decimalExpansion().periodLength(); }));
    report("period of 1/(10^9+7) (number theory)", secondsPerOperation(2'000, [&] { resultSink = static_cast<std::size_t>(reciprocalOfLargePrime.repeatingBlockLength().value()); }));
    report("1/3 + 1/7", secondsPerOperation(200'000, [&] { resultSink = (third + seventh).numerator().isZero(); }));
    report("harmonic number H(300), exact", secondsPerOperation(5, [&] {
        Rational harmonicNumber;
        for (int denominator = 1; denominator <= 300; ++denominator) {
            harmonicNumber += Rational(1, denominator);
        }
        resultSink = harmonicNumber.denominator().isZero();
    }));
    report("parse \"0.(142857)\"", secondsPerOperation(100'000, [&] { resultSink = Rational("0.(142857)").denominator().isZero(); }));
}

void benchmarkTextConversion()
{
    std::println("== text conversion of n digits");
    for (std::size_t digitCount : {1'000u, 100'000u, 10'000'000u}) {
        const std::string text = randomDigits(digitCount, 1);
        const int repetitions = digitCount <= 1'000 ? 5000 : (digitCount <= 100'000 ? 20 : 1);
        report(std::format("parse n = {}", digitCount), secondsPerOperation(repetitions, [&] { resultSink = Integer(text).isZero(); }));
        const Integer value(text);
        report(std::format("toString n = {}", digitCount), secondsPerOperation(repetitions, [&] { resultSink = value.toString().size(); }));
    }
}

void benchmarkFactorial()
{
    std::println("== factorial");
    report("5000! (products by small integers)", secondsPerOperation(1, [&] {
        Integer factorial(1);
        for (int factor = 2; factor <= 5000; ++factor) {
            factorial *= Integer(factor);
        }
        resultSink = factorial.isZero();
    }));
}

}

int main(int argumentCount, char** arguments)
{
    if (groupRequested(argumentCount, arguments, "small")) {
        benchmarkSmallOperations();
    }
    if (groupRequested(argumentCount, arguments, "multiplication")) {
        benchmarkMultiplication();
    }
    if (groupRequested(argumentCount, arguments, "division")) {
        benchmarkDivision();
    }
    if (groupRequested(argumentCount, arguments, "functions")) {
        benchmarkFunctions();
    }
    if (groupRequested(argumentCount, arguments, "sparse")) {
        benchmarkSparseNumbers();
    }
    if (groupRequested(argumentCount, arguments, "rational")) {
        benchmarkRationals();
    }
    if (groupRequested(argumentCount, arguments, "text")) {
        benchmarkTextConversion();
    }
    if (groupRequested(argumentCount, arguments, "factorial")) {
        benchmarkFactorial();
    }
}
