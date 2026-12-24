#include "NewType/ColumnDivision.hpp"
#include "NewType/Division.hpp"
#include "NewType/GreatestCommonDivisor.hpp"
#include "NewType/Multiplication.hpp"
#include "NewType/NewtonMethod.hpp"
#include "NewType/NumberTheoreticTransform.hpp"
#include "NewType/ThreadPool.hpp"

#include <chrono>
#include <cstring>
#include <format>
#include <functional>
#include <limits>
#include <optional>
#include <print>
#include <random>
#include <string>

using namespace NewType::Internal;

namespace {

volatile std::uint64_t resultSink;

// Every measure when no group is named; "portable" and "128bit" name none.
bool groupRequested(int argumentCount, char** arguments, const char* group)
{
    bool groupNamed = false;
    for (int index = 1; index < argumentCount; ++index) {
        const std::string_view argument = arguments[index];
        if (argument == "portable" || argument == "128bit") {
            continue;
        }
        groupNamed = true;
        if (argument == group) {
            return true;
        }
    }
    return !groupNamed;
}

// The tunings are long: they run only when named, or with "thresholds".
bool tuningRequested(int argumentCount, char** arguments, std::string_view tuning)
{
    for (int index = 1; index < argumentCount; ++index) {
        if (arguments[index] == tuning || std::string_view(arguments[index]) == "thresholds") {
            return true;
        }
    }
    return false;
}

// Repeats the operation for about a fifth of a second and returns the mean time of one run.
double secondsPerRun(const std::function<void()>& operation)
{
    using Clock = std::chrono::steady_clock;
    operation();
    std::size_t runs = 0;
    const auto start = Clock::now();
    double elapsed = 0;
    do {
        operation();
        ++runs;
        elapsed = std::chrono::duration<double>(Clock::now() - start).count();
    } while (elapsed < 0.2);
    return elapsed / static_cast<double>(runs);
}

// The fastest mean time of a run over five batches: the noise of a shared machine only slows runs down.
double fastestSecondsPerRun(const std::function<void()>& operation)
{
    using Clock = std::chrono::steady_clock;
    operation();
    double fastest = std::numeric_limits<double>::infinity();
    for (int batch = 0; batch < 5; ++batch) {
        std::size_t runs = 0;
        const auto start = Clock::now();
        double elapsed = 0;
        do {
            operation();
            ++runs;
            elapsed = std::chrono::duration<double>(Clock::now() - start).count();
        } while (elapsed < 0.04);
        fastest = std::min(fastest, elapsed / static_cast<double>(runs));
    }
    return fastest;
}

std::string formatDuration(double seconds)
{
    if (seconds < 1e-6) {
        return std::format("{:8.1f} ns", seconds * 1e9);
    }
    if (seconds < 1e-3) {
        return std::format("{:8.2f} µs", seconds * 1e6);
    }
    if (seconds < 1) {
        return std::format("{:8.2f} ms", seconds * 1e3);
    }
    return std::format("{:8.3f} s ", seconds);
}

Limbs randomLimbs(std::mt19937_64& generator, std::size_t count)
{
    std::uniform_int_distribution<Limb> distribution(0, limbBase - 1);
    Limbs limbs(count);
    for (Limb& limb : limbs) {
        limb = distribution(generator);
    }
    limbs.back() = std::max<Limb>(limbs.back(), 1);
    return limbs;
}

void benchmarkProducts()
{
    std::println("== product of two n-digit integers");
    std::mt19937_64 generator(1);
    for (std::size_t digits : {90u, 180u, 450u, 900u, 1800u, 4500u, 9000u, 18000u, 45000u, 90000u, 180000u, 450000u, 900000u, 1800000u, 9000000u}) {
        const std::size_t limbCount = digits / digitsPerLimb;
        const Limbs left = randomLimbs(generator, limbCount);
        const Limbs right = randomLimbs(generator, limbCount);
        Limbs product(2 * limbCount);
        const double seconds = secondsPerRun([&] {
            multiplyLimbs(product, left, right);
            resultSink = product[0];
        });
        std::println("  n = {:>8}   {}", digits, formatDuration(seconds));
    }
}

void benchmarkSquares()
{
    std::println("== square of an n-digit integer");
    std::mt19937_64 generator(2);
    for (std::size_t digits : {180u, 900u, 4500u, 18000u, 90000u, 900000u}) {
        const std::size_t limbCount = digits / digitsPerLimb;
        const Limbs value = randomLimbs(generator, limbCount);
        const Limbs copy = value;
        Limbs result(2 * limbCount);
        const double product = secondsPerRun([&] {
            multiplyLimbs(result, value, copy);
            resultSink = result[0];
        });
        const double square = secondsPerRun([&] {
            squareLimbs(result, value);
            resultSink = result[0];
        });
        std::println("  n = {:>8}   product {}   square {}   x{:.2f}", digits, formatDuration(product), formatDuration(square), product / square);
    }
}

using Multiplier = void (*)(std::span<Limb>, std::span<const Limb>, std::span<const Limb>);
using Divider = void (*)(Limbs&, Limbs&, std::span<const Limb>, std::span<const Limb>);

constexpr std::size_t never = std::size_t{1} << 40;

// The first length from which the challenger beats the incumbent at every length measured, the earlier thresholds in
// place; never when it does not win at the last length.
std::size_t crossover(std::string_view title, std::initializer_list<std::size_t> lengths, const std::function<double(std::size_t, bool)>& secondsOf)
{
    std::println("  {}", title);
    std::optional<std::size_t> threshold;
    for (std::size_t length : lengths) {
        const double incumbent = secondsOf(length, false);
        const double challenger = secondsOf(length, true);
        std::println("    n = {:>6}   {}   {}   x{:.2f}", length, formatDuration(incumbent), formatDuration(challenger), incumbent / challenger);
        if (challenger < incumbent) {
            threshold = threshold.value_or(length);
        } else {
            threshold.reset();
        }
    }
    return threshold.value_or(never);
}

std::function<double(std::size_t, bool)> productTimes(Multiplier incumbent, Multiplier challenger)
{
    return [=](std::size_t length, bool measuresChallenger) {
        std::mt19937_64 generator(length);
        const Limbs left = randomLimbs(generator, length);
        const Limbs right = randomLimbs(generator, length);
        Limbs product(2 * length);
        return fastestSecondsPerRun([&] {
            (measuresChallenger ? challenger : incumbent)(product, left, right);
            resultSink = product[0];
        });
    };
}

std::function<double(std::size_t, bool)> divisionTimes(Divider incumbent, Divider challenger)
{
    return [=](std::size_t length, bool measuresChallenger) {
        std::mt19937_64 generator(length);
        const Limbs dividend = randomLimbs(generator, 2 * length);
        const Limbs divisor = randomLimbs(generator, length);
        Limbs quotient;
        Limbs remainder;
        return fastestSecondsPerRun([&] {
            (measuresChallenger ? challenger : incumbent)(quotient, remainder, dividend, divisor);
            resultSink = quotient[0];
        });
    };
}

void multiplyByDispatch(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right) { multiplyLimbs(product, left, right); }
void squareByColumns(std::span<Limb> square, std::span<const Limb> value, std::span<const Limb>) { squareSchoolbook(square, value); }
void squareByKaratsuba(std::span<Limb> square, std::span<const Limb> value, std::span<const Limb>) { squareKaratsuba(square, value); }
void squareByDispatch(std::span<Limb> square, std::span<const Limb> value, std::span<const Limb>) { squareLimbs(square, value); }
void squareByTransformOnly(std::span<Limb> square, std::span<const Limb> value, std::span<const Limb>) { squareByTransform(square, value); }

// Each threshold in turn, the ones found before in place; prints the values for Multiplication.hpp and leaves them
// in place for the division.
void tuneMultiplicationThresholds()
{
    std::println("== multiplication thresholds: incumbent, challenger, speedup of the challenger");
    const std::initializer_list<std::size_t> transformLengths = {64, 80, 96, 112, 128, 144, 160, 192, 224, 256, 288, 320, 352, 400, 500, 600, 700, 800, 900, 1000, 1200, 1500};
    MultiplicationThresholds found{{never, never}, {never, never}};
    setMultiplicationThresholds(found);
    found.products.karatsuba = crossover("karatsuba / columns", {8, 12, 16, 20, 24, 28, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 256}, productTimes(multiplySchoolbook, multiplyKaratsuba));
    setMultiplicationThresholds(found);
    found.products.transform = crossover("transform / karatsuba", transformLengths, productTimes(multiplyByDispatch, multiplyByTransform));
    setMultiplicationThresholds(found);
    found.squares.karatsuba = crossover("square: karatsuba / columns", {16, 24, 32, 48, 64, 80, 96, 128, 160, 192, 256}, productTimes(squareByColumns, squareByKaratsuba));
    setMultiplicationThresholds(found);
    found.squares.transform = crossover("square: transform / karatsuba", transformLengths, productTimes(squareByDispatch, squareByTransformOnly));
    setMultiplicationThresholds(found);
    std::println("  products {{ {}, {} }}, squares {{ {}, {} }}", found.products.karatsuba, found.products.transform, found.squares.karatsuba, found.squares.transform);
}

void quotientAloneByColumns(Limbs& quotient, Limbs&, std::span<const Limb> dividend, std::span<const Limb> divisor)
{
    quotient.resize(dividend.size() - divisor.size() + 1);
    (void)quotientByColumns(quotient, dividend, divisor);
}
void quotientAloneByNewton(Limbs& quotient, Limbs&, std::span<const Limb> dividend, std::span<const Limb> divisor)
{
    const NewtonThresholds thresholds = newtonThresholds();
    setNewtonThresholds({thresholds.division, 2, thresholds.squareRoot, thresholds.reciprocal});
    quotient.resize(dividend.size() - divisor.size() + 1);
    (void)quotientOfLimbs(quotient, dividend, divisor);
    setNewtonThresholds(thresholds);
}

double squareRootTime(std::size_t length, bool byNewton)
{
    std::mt19937_64 generator(length);
    const Limbs square = randomLimbs(generator, 2 * length);
    Limbs root(length);
    return fastestSecondsPerRun([&] {
        resultSink = byNewton ? squareRootByNewton(root, square) : squareRootByColumns(root, square);
    });
}

void tuneDivisionThresholds()
{
    std::println("== division thresholds: incumbent, challenger, speedup of the challenger");
    NewtonThresholds found{never, never, never, never};
    std::println("  reciprocals by columns below: total time of divisions by 600, 900, 1300, 2000 and 3000 limbs");
    double fastestTotal = std::numeric_limits<double>::infinity();
    for (std::size_t reciprocal : {32u, 64u, 96u, 128u, 160u, 200u, 250u, 320u, 400u, 500u, 640u, 800u}) {
        setNewtonThresholds({2, never, never, reciprocal});
        double total = 0;
        for (std::size_t length : {600u, 900u, 1300u, 2000u, 3000u}) {
            total += divisionTimes(divideByNewton, divideByNewton)(length, true);
        }
        std::println("    below {:>4}   {}", reciprocal, formatDuration(total));
        if (total < fastestTotal) {
            fastestTotal = total;
            found.reciprocal = reciprocal;
        }
    }
    setNewtonThresholds(found);
    found.division = crossover("newton / columns", {200, 300, 400, 500, 600, 700, 800, 900, 1000, 1200, 1400, 1700, 2000, 2800}, divisionTimes(divideSchoolbook, divideByNewton));
    setNewtonThresholds(found);
    found.quotient = crossover("quotient alone: newton / columns", {300, 400, 500, 600, 700, 800, 900, 1000, 1200, 1400, 1700, 2000, 2800, 4000}, divisionTimes(quotientAloneByColumns, quotientAloneByNewton));
    setNewtonThresholds(found);
    found.squareRoot = crossover("square root: newton / columns", {400, 500, 600, 800, 1000, 1200, 1400, 1700, 2000, 2400, 2800, 3400, 4000}, squareRootTime);
    setNewtonThresholds(found);
    std::println("  newton {{ {}, {}, {}, {} }}", found.division, found.quotient, found.squareRoot, found.reciprocal);
}

// The same operations on one thread, then on all of them.
void benchmarkScaling()
{
    std::println("== {} threads: one thread, all threads, speedup", parallelism());
    std::mt19937_64 generator(7);
    const Limbs millionLeft = randomLimbs(generator, 50000);
    const Limbs millionRight = randomLimbs(generator, 50000);
    const Limbs tenMillionLeft = randomLimbs(generator, 500000);
    const Limbs tenMillionRight = randomLimbs(generator, 500000);
    const Limbs dividend = randomLimbs(generator, 100000);
    Limbs product(1000000);
    Limbs quotient;
    Limbs remainder;
    const std::pair<const char*, std::function<void()>> operations[] = {
        {"product, 900000 digits", [&] { multiplyLimbs(std::span<Limb>(product).first(100000), millionLeft, millionRight); }},
        {"product, 9000000 digits", [&] { multiplyLimbs(product, tenMillionLeft, tenMillionRight); }},
        {"division, 1800000 / 900000 digits", [&] { divideLimbs(quotient, remainder, dividend, millionRight); }},
        {"gcd, 900000 digits", [&] { resultSink = greatestCommonDivisor(millionLeft, millionRight).size(); }},
    };
    for (const auto& [name, operation] : operations) {
        limitParallelism(1);
        const double alone = secondsPerRun(operation);
        limitParallelism(0);
        const double shared = secondsPerRun(operation);
        std::println("  {:<36} {}   {}   x{:.2f}", name, formatDuration(alone), formatDuration(shared), alone / shared);
    }
}

std::function<double(std::size_t, bool)> greatestCommonDivisorTimes(GreatestCommonDivisorThresholds incumbent, GreatestCommonDivisorThresholds challenger)
{
    return [=](std::size_t length, bool measuresChallenger) {
        std::mt19937_64 generator(length);
        const Limbs first = randomLimbs(generator, length);
        const Limbs second = randomLimbs(generator, length);
        setGreatestCommonDivisorThresholds(measuresChallenger ? challenger : incumbent);
        return fastestSecondsPerRun([&] { resultSink = greatestCommonDivisor(first, second).size(); });
    };
}

void tuneGreatestCommonDivisorThresholds()
{
    std::println("== gcd thresholds: incumbent, challenger, speedup of the challenger");
    GreatestCommonDivisorThresholds found{8, never};
    std::println("  recursion of the half-gcd: total time of gcds of 1000, 2000 and 4000 limbs");
    double fastestTotal = std::numeric_limits<double>::infinity();
    for (std::size_t recursion : {16u, 24u, 32u, 48u, 64u, 96u, 128u, 192u, 256u}) {
        double total = 0;
        for (std::size_t length : {1000u, 2000u, 4000u}) {
            total += greatestCommonDivisorTimes({8, recursion}, {8, recursion})(length, true);
        }
        std::println("    recursion = {:>4}   {}", recursion, formatDuration(total));
        if (total < fastestTotal) {
            fastestTotal = total;
            found.recursiveHalfReduction = recursion;
        }
    }
    found.halfReduction = crossover("half-gcd / lehmer", {50, 75, 100, 150, 200, 250, 300, 400, 500, 700, 1000}, greatestCommonDivisorTimes({never, found.recursiveHalfReduction}, {8, found.recursiveHalfReduction}));
    setGreatestCommonDivisorThresholds(found);
    std::println("  gcd {{ {}, {} }}", found.halfReduction, found.recursiveHalfReduction);
}

void benchmarkDivisions()
{
    std::println("== division of a 2n-digit integer by an n-digit integer");
    std::mt19937_64 generator(4);
    for (std::size_t digits : {90u, 180u, 450u, 900u, 1800u, 4500u, 9000u, 18000u, 45000u, 90000u, 180000u, 450000u, 900000u}) {
        const std::size_t limbCount = digits / digitsPerLimb;
        const Limbs dividend = randomLimbs(generator, 2 * limbCount);
        const Limbs divisor = randomLimbs(generator, limbCount);
        Limbs quotient;
        Limbs remainder;
        const double seconds = secondsPerRun([&] {
            divideLimbs(quotient, remainder, dividend, divisor);
            resultSink = quotient[0];
        });
        std::println("  n = {:>8}   {}", digits, formatDuration(seconds));
    }
}

void benchmarkGreatestCommonDivisors()
{
    std::println("== gcd of two n-digit integers: half-gcd and Lehmer, Lehmer, Euclid");
    std::mt19937_64 generator(6);
    for (std::size_t digits : {90u, 180u, 450u, 900u, 1800u, 4500u, 9000u, 18000u, 45000u, 90000u, 180000u, 450000u, 900000u}) {
        const std::size_t limbCount = digits / digitsPerLimb;
        const Limbs first = randomLimbs(generator, limbCount);
        const Limbs second = randomLimbs(generator, limbCount);
        const double dispatched = secondsPerRun([&] { resultSink = greatestCommonDivisor(first, second).size(); });
        const std::string lehmer = digits <= 90000 ? formatDuration(secondsPerRun([&] { resultSink = greatestCommonDivisorByLehmer(first, second).size(); })) : std::string("          -");
        const std::string euclid = digits <= 18000 ? formatDuration(secondsPerRun([&] { resultSink = greatestCommonDivisorByEuclid(first, second).size(); })) : std::string("          -");
        std::println("  n = {:>8}   {}   {}   {}", digits, formatDuration(dispatched), lehmer, euclid);
    }
}

}

int main(int argumentCount, char** arguments)
{
    for (int index = 1; index < argumentCount; ++index) {
        if (std::strcmp(arguments[index], "portable") == 0) {
            limitVectorRegisters(VectorRegisters::None);
            std::println("(portable transforms, without vector instructions)");
        }
        if (std::strcmp(arguments[index], "128bit") == 0) {
            limitVectorRegisters(VectorRegisters::Bits128);
            std::println("(transforms on registers of 128 bits)");
        }
    }
    if (groupRequested(argumentCount, arguments, "products")) {
        benchmarkProducts();
    }
    if (groupRequested(argumentCount, arguments, "squares")) {
        benchmarkSquares();
    }
    if (groupRequested(argumentCount, arguments, "divisions")) {
        benchmarkDivisions();
    }
    if (groupRequested(argumentCount, arguments, "gcd")) {
        benchmarkGreatestCommonDivisors();
    }
    if (groupRequested(argumentCount, arguments, "scaling")) {
        benchmarkScaling();
    }
    if (tuningRequested(argumentCount, arguments, "multiplication thresholds")) {
        tuneMultiplicationThresholds();
    }
    if (tuningRequested(argumentCount, arguments, "division thresholds")) {
        tuneDivisionThresholds();
    }
    if (tuningRequested(argumentCount, arguments, "gcd thresholds")) {
        tuneGreatestCommonDivisorThresholds();
    }
}
