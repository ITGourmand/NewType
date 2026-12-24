// What a program never does on purpose: allocations that fail one after the other, integers at the ends of their types,
// streams that refuse the text, processes that fork, threads and static objects that compute while the program ends.

#include "NewType/IntegerFactorization.hpp"
#include "NewType/ModularArithmetic.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/NewType.hpp"
#include "NewType/NumberTheory.hpp"
#include "NewType/ThreadPool.hpp"

#include "tools/FailingAllocations.hpp"
#include "tools/Testing.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <streambuf>
#include <string>
#include <thread>
#include <vector>

// The thread sanitizer refuses the threads of a child process.
#if (defined(__unix__) || defined(__APPLE__)) && !defined(__SANITIZE_THREAD__) && !defined(__EMSCRIPTEN__)
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>
#define TESTING_PROCESSES_FORK 1
#endif

using namespace NewType;

namespace {

constexpr std::int64_t lowestInt64 = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t highestInt64 = std::numeric_limits<std::int64_t>::max();
constexpr std::uint64_t highestUint64 = std::numeric_limits<std::uint64_t>::max();

template <class Setting, class Setter>
class SettingRestorer {
public:
    SettingRestorer(Setting previous, Setter setter)
        : previous_(previous)
        , setter_(setter)
    {
    }
    ~SettingRestorer() { setter_(previous_); }
    SettingRestorer(const SettingRestorer&) = delete;
    SettingRestorer& operator=(const SettingRestorer&) = delete;

private:
    Setting previous_;
    Setter setter_;
};

// 2 cos(pi / 2^10) - sqrt(2 + sqrt(2 + ...)) is zero, which the proofs do not reach.
std::string textOfAnUndecidableNumber()
{
    std::string nested = "sqrt(2)";
    for (int level = 0; level < 8; ++level) {
        nested = "sqrt(2 + " + nested + ")";
    }
    return nested + " - 2 cos(pi / 2^10)";
}

// Something of every part of the library, in a few milliseconds.
std::string aLittleOfEverything()
{
    std::string text = (Integer("7^3000") * Integer("3^5000")).preview() + (Integer("7^30000") / Integer("3^500")).preview();
    text += Math::pi(300).preview() + Math::exp(Decimal("1.5"), 30).toString() + Math::ln(Decimal(10), 30).toString() + Math::sin(Decimal(1), 30).toString() + Math::exp(Decimal("1.5"), 5000).preview();
    text += (Math::sin(Math::pi() / Real(12)) + Math::sqrt(Real(8)) + Math::log10(Real(7)) + Math::log2(Real(5)) + Math::exp(Real(Rational("1/3")))).toString(Precision::significantDigits(40));
    text += Math::acos(Real(Rational("1/2"))).toExactString() + Math::asin(Math::sqrt(Real(2)) / Real(2)).toExactString() + Math::atan(Real(1)).toExactString();
    text += Rational("1/1000003").toRepeatingNotation() + Rational("1/123456789012345678901").toString();
    text += (Number("10^10^20 / 7") % Number(97)).toExactString() + std::to_string(std::hash<Number>()(Number("10^10^20")));
    text += Calculator().evaluateToText("1/7 + pi; f(x) = x^2; f(3); 1/12345678901; sqrt(2) + sqrt(3) == sqrt(5 + 2 sqrt(6))");
    text += evaluateAs<Decimal>("sin(1) + max(1, 2)", 40).toString() + (123456789012345678901234567890_integer + 1).toString();
    return text + (Decimal("1e-5000") + 1).toString();
}

// Made before main, destroyed after the static objects of the library that main brought to life.
struct LastObject {
    std::string expected;

    ~LastObject()
    {
        if (!expected.empty() && aLittleOfEverything() != expected) {
            std::cerr << "✗ the numbers do not work any more after main\n";
            std::_Exit(1);
        }
    }
} lastObject;

}

TEST_CASE(anyAllocationMayFail)
{
    if (!Testing::canAllocationsFail()) {
        return;
    }
    const Integer integer("7^60");
    const Integer longInteger = Math::power(Integer(7), 3000) + 1;
    const Integer sparse = Integer("10^100000") + 3;
    const Decimal decimal = Decimal("0.123456789") * Decimal(longInteger);
    const Rational fraction(integer, Math::power(Integer(3), 90));
    const Rational longFraction(longInteger, Math::power(Integer(3), 4000));
    const Real root = Math::sqrt(Real(2)) + Math::sqrt(Real(3));
    const Real product = Math::exp(Real(Rational("1/3"))) * Math::pi();
    const Number giant("10^10^20 + 1/7");
    const std::pair<const char*, std::function<std::string()>> operations[] = {
        {"a text", [] { return Integer("123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890").toString(); }},
        {"a power", [] { return Integer("7^300").toString(); }},
        {"sums of integers", [&] { return (longInteger + integer - longInteger * integer).toString(); }},
        {"quotients of integers", [&] { return (longInteger / integer).toString() + (longInteger % integer).toString() + Math::gcd(longInteger, integer * 7).toString(); }},
        {"sparse numbers", [&] { return (sparse * sparse - sparse).preview() + (sparse / 7).preview(); }},
        {"operations in place", [&] {
             Integer value = longInteger;
             value += integer;
             value *= value;
             ++value;
             return value.toString();
         }},
        {"decimals", [&] { return (decimal * decimal - decimal).toString() + Math::divide(decimal, Decimal(7), Precision::significantDigits(300)).toString(); }},
        {"fractions", [&] { return (fraction + longFraction * fraction - Rational("0.1(6)")).toString(); }},
        {"expansions", [&] { return Rational("1/97").toRepeatingNotation() + fraction.toFixedPlaces(100, RoundingMode::HalfEven) + longFraction.preview(); }},
        {"functions", [&] { return Math::sqrt(decimal, 100).toString() + Math::exp(Decimal("1.25"), 60).toString() + Math::ln(Decimal("1.25"), 60).toString() + Math::sin(Decimal("1.25"), 60).toString(); }},
        {"long functions", [] { return Math::exp(Decimal("1.25"), 4500).preview(); }},
        {"sums of reals", [&] { return (root * root).toExactString() + (root + product).toString(Precision::significantDigits(40)); }},
        {"new functions of reals", [&] { return (Math::sin(product + Real(Rational("7/11"))) + Math::cbrt(root + Real(9)) + Math::atan(root)).toString(Precision::significantDigits(30)); }},
        {"comparisons of reals", [&] { return std::to_string(root.compare(product)) + (root == Math::sqrt(Real(5) + Real(2) * Math::sqrt(Real(6))) ? "=" : "!"); }},
        {"digits of reals", [&] {
             const std::unique_ptr<TextStream> stream = product.openDigitStream();
             return readTextStreamPrefix(*stream, 1000);
         }},
        {"giants", [&] { return (giant * giant - giant).toExactString() + (giant % Number(97)).toExactString() + giant.preview(); }},
        {"the language", [] { return Calculator().evaluateToText("x = 1/3; f(n) = if(n < 1, 1, n * f(n - 1)); f(20) + x; sqrt(8) * pi; 10^10^20 - 1; x < 1 and true"); }},
        {"the decimal language", [] { return evaluateAs<Decimal>("sqrt(2) + 1/3 + round(sin(1), 5)", 60).toString(); }},
        {"formats", [&] { return std::format("{:>100}|{:.20f}|{:e}", integer, decimal, fraction); }},
        {"factors", [] {
             std::string text;
             for (const Internal::IntegerFactor& factor : Internal::factorsOf(Integer("1234567890123456789012"))) {
                 text += factor.base.toString() + "^" + std::to_string(factor.exponent) + " ";
             }
             return text;
         }},
    };
    for (const auto& [name, operation] : operations) {
        (void)operation();
        const std::int64_t before = Testing::allocationCount();
        const std::string expected = operation();
        const std::int64_t count = Testing::allocationCount() - before;
        constexpr std::int64_t mostRanksTried = 150;
        for (std::int64_t rank = 1; rank <= count; rank += std::max<std::int64_t>(1, count / mostRanksTried)) {
            for (const Testing::Shortage shortage : {Testing::Shortage::OneAllocation, Testing::Shortage::EveryAllocationFromThere}) {
                std::int64_t blocksBefore = 0;
                for (int repetition = 0; repetition < 3; ++repetition) {
                    bool failed = false;
                    try {
                        const Testing::FailingAllocation failure(rank, shortage);
                        failed = operation() != expected;
                    } catch (const std::bad_alloc&) {
                    }
                    Testing::expectTrue(!failed, std::string(name) + ": another answer when the allocation " + std::to_string(rank) + " fails");
                    // The first time, a cache may keep something.
                    const std::int64_t blocksAfter = Testing::blocksInUse();
                    Testing::expectTrue(repetition < 2 || blocksAfter <= blocksBefore, std::string(name) + ": memory is lost when the allocation " + std::to_string(rank) + " fails");
                    blocksBefore = blocksAfter;
                }
            }
        }
        Testing::expectEqual(operation(), expected);
    }
}

TEST_CASE(functionsTakeTheIntegersAtTheEndsOfTheirTypes)
{
    const SettingRestorer budget(memoryBudget(), setMemoryBudget);
    setMemoryBudget(memoryInUse() + (std::uint64_t{32} << 20));
    std::vector<std::int64_t> counts{lowestInt64, lowestInt64 + 1, -20, -1, 0, 1, 17, 18, 19, highestInt64 - 1, highestInt64};
    for (const int shift : {31, 32, 56, 62}) {
        const std::int64_t power = std::int64_t{1} << shift;
        counts.insert(counts.end(), {-power - 1, -power, power - 1, power, power + 1});
    }
    std::size_t answers = 0;
    const auto attempt = [&](auto&& request) {
        try {
            request();
            ++answers;
        } catch (const std::exception&) {
        }
    };
    for (const std::int64_t count : counts) {
        const auto bits = static_cast<std::uint64_t>(count);
        const auto size = static_cast<std::size_t>(bits);
        for (const char* text : {"0", "1", "-7.5", "123456789012345678901234567890.123456789", "1e72057594037927936", "-1e-72057594037927936", "1e100000"}) {
            const Decimal decimal(text);
            const Integer integer(decimal);
            attempt([&] { (void)Decimal(decimal).roundAt(count); });
            attempt([&] { (void)Decimal(decimal).keepDigitsAtOrAbove(count); });
            attempt([&] { (void)Decimal(decimal).keepDigitsBelow(count); });
            attempt([&] { (void)Math::divide(decimal, 8, count); });
            attempt([&] { (void)Math::divide(decimal, 8, Precision::decimalPlaces(count, RoundingMode::TowardZero)); });
            attempt([&] { (void)Math::power(decimal, count); });
            attempt([&] { (void)Math::power(integer, count); });
            attempt([&] { (void)Math::power(integer, bits); });
            attempt([&] { (void)((decimal + count) * count - bits); });
            attempt([&] { (void)(integer / count + integer % bits); });
            attempt([&] { (void)decimal.preview(size); });
            attempt([&] { (void)Math::root(decimal, bits, 20); });
            attempt([&] { (void)Math::power(decimal, count, 20); });
        }
        for (const char* text : {"0", "-1/3", "1/8", "123456789012345678901234567890/998877665544332211", "1e1000000/7"}) {
            const Rational fraction(text);
            attempt([&] { (void)fraction.toFixedPlaces(bits); });
            attempt([&] { (void)fraction.toFixedPlaces(bits, RoundingMode::AwayFromZero); });
            attempt([&] { (void)fraction.toDecimalTruncatedToPlaces(bits); });
            attempt([&] { (void)fraction.toDecimal(count); });
            attempt([&] { (void)Math::power(fraction, count); });
            attempt([&] { (void)fraction.preview(size); });
            attempt([&] { (void)fraction.decimalExpansion(1000).toFixedPlaces(bits); });
        }
        for (const char* text : {"0", "-1/3", "sqrt(2)", "10^10^20 / 7 + 1", "10^-10^20"}) {
            const Number number(text);
            attempt([&] { (void)number.rounded(Precision::decimalPlaces(count)); });
            attempt([&] { (void)number.toDecimal(Precision::significantDigits(count)); });
            attempt([&] { (void)Math::power(number, Number(count)); });
            attempt([&] { (void)Math::power(Number(count), number); });
            attempt([&] { (void)Math::root(number, bits); });
            attempt([&] { (void)number.preview(size); });
            attempt([&] { (void)number.toExactString(size); });
            attempt([&] {
                std::string text;
                (void)number.openDigitStream()->readNextCharacters(text, size);
            });
        }
        attempt([&] { Calculator().setDigits(count); });
        attempt([&] { Calculator().setMaximumCharacters(bits); });
    }
    Testing::expectTrue(answers > 2500, std::to_string(answers) + " answers");

    Testing::expectEqual(Decimal("123.456").roundAt(lowestInt64).toString(), std::string("123.456"));
    Testing::expectEqual(Decimal("123.456").roundAt(highestInt64).toString(), std::string("0"));
    Testing::expectEqual(Decimal("1.5").rounded(Precision::decimalPlaces(highestInt64)).toString(), std::string("1.5"));
    Testing::expectEqual(Decimal("1.5").rounded(Precision::decimalPlaces(lowestInt64)).toString(), std::string("0"));
    Testing::expectEqual(Rational("1/8").toDecimalTruncatedToPlaces(highestUint64).toString(), std::string("0.125"));
    Testing::expectEqual(Math::divide(Decimal(1), Decimal(8), Precision::significantDigits(highestInt64)).toString(), std::string("0.125"));
    Testing::expectThrows<std::overflow_error>([] { (void)Decimal("1.5").rounded(Precision::decimalPlaces(lowestInt64, RoundingMode::Ceiling)); }, "the power of ten above every exponent");
    Testing::expectThrows<std::overflow_error>([] { (void)Rational("1/3").toDecimalTruncatedToPlaces(highestUint64); }, "digits below the smallest exponent");
    Testing::expectThrows<std::length_error>([] { (void)Rational("1/8").toFixedPlaces(highestInt64, RoundingMode::HalfEven); }, "2^63 places");
}

TEST_CASE(everyExponentUpToTheLargestIsRead)
{
    for (const std::int64_t exponent : {std::int64_t{72057594037927936}, std::int64_t{72057594037927935}, std::int64_t{72057594037927931}}) {
        for (const std::int64_t signedExponent : {exponent, -exponent}) {
            const std::string text = "1e" + std::to_string(signedExponent);
            Testing::expectEqual(Decimal(text).toString(true), text);
            Testing::expectEqual(Decimal(text).leadingDigitExponent(), signedExponent);
        }
    }
    for (const char* text : {"1e72057594037927937", "1e-72057594037927937", "9.9e72057594037927937"}) {
        Testing::expectThrows<std::out_of_range>([&] { (void)Decimal(text); }, text);
    }
}

TEST_CASE(previewsShowOneDigitAtLeastAndAsManyAsAStringHolds)
{
    constexpr std::size_t everyDigit = std::numeric_limits<std::size_t>::max();
    Testing::expectEqual(Integer("7^200").preview(0), std::string("1...1 (170 digits)"));
    Testing::expectEqual(Rational("1/7").preview(0), std::string("0.1..."));
    Testing::expectEqual(Number("pi").preview(0), std::string("3.1..."));
    Testing::expectEqual(Number("10^10^20 - 1").preview(0), std::string("9...9 (100000000000000000000 digits)"));
    Testing::expectEqual(Decimal("-1.5").preview(0), std::string("-1.5"));
    Testing::expectEqual(Integer("7^200").preview(everyDigit), Integer("7^200").toString());
    Testing::expectEqual(Decimal("-0.000125").preview(everyDigit), std::string("-0.000125"));
    for (const char* text : {"1/7", "pi", "10^10^20 - 1", "10^10^20 / 7"}) {
        for (const std::size_t edge : {everyDigit, everyDigit / 2, everyDigit / 2 + 1, defaultMaximumStringLength + 1}) {
            Testing::expectThrows<std::length_error>([&] { (void)Number(text).preview(edge); }, std::string(text) + " with " + std::to_string(edge) + " digits");
        }
    }
}

TEST_CASE(exponentialsStopAtTheLargestExponent)
{
    // From 10^18 - 2.3 on, ln(10) times one more than the exponent goes beyond 10^18.
    for (const char* text : {"999999999999999999", "999999999999999998.5", "999999999999999997.7", "200000000000000000", "1e30", "1e72057594037927936"}) {
        for (const std::int64_t digits : {5, 50, 4300}) {
            Testing::expectThrows<std::overflow_error>([&] { (void)Math::exp(Decimal(text), digits); }, std::string("exp ") + text);
            Testing::expectThrows<std::overflow_error>([&] { (void)Math::exp(-Decimal(text), digits); }, std::string("exp -") + text);
            Testing::expectThrows<std::overflow_error>([&] { (void)Math::sinh(Decimal(text), digits); }, std::string("sinh ") + text);
        }
    }
    Testing::expectEqual(Math::exp(Decimal("165000000000000000"), 12).toString(true), std::string("3.65120545529e71658589514036551"));

    // The hyperbolic tangent has a value everywhere: 1 less some 10^(-0.87 x).
    for (const char* text : {"100000000000000000", "999999999999999999", "1e30", "1e72057594037927936"}) {
        const Decimal value(text);
        Testing::expectEqual(Math::tanh(value, 20).toString(), std::string("1"));
        Testing::expectEqual(Math::tanh(-value, 20).toString(), std::string("-1"));
        Testing::expectEqual(Math::tanh(value, Precision::significantDigits(5, RoundingMode::TowardZero)).toString(), std::string("0.99999"));
        Testing::expectEqual(Math::tanh(-value, Precision::decimalPlaces(3, RoundingMode::Floor)).toString(), std::string("-1"));
        Testing::expectEqual(Math::tanh(-value, Precision::decimalPlaces(3, RoundingMode::Ceiling)).toString(), std::string("-0.999"));
        Testing::expectEqual(Math::tanh(value, Precision::decimalPlaces(-2, RoundingMode::Ceiling)).toString(), std::string("100"));
    }
    Testing::expectEqual(Math::tanh(Decimal("9e16"), 20).toString(), std::string("1"));

    // Refused from its first digits, not after the hundred thousand digits of its exponent.
    const auto start = std::chrono::steady_clock::now();
    Testing::expectThrows<std::overflow_error>([] { (void)Math::power(Real(30), Math::power(Real(Rational("123456789012345")), Real(Rational("6789.01234567890")))).toDecimal(Precision::significantDigits(5)); }, "30^(10^95667)");
    Testing::expectTrue(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(500), "refused at once");
}

TEST_CASE(powersModuloAWordTakeAnyExponent)
{
    // The exponent has ten billion and one digits; the base and the modulus have common factors.
    const Integer exponent("10^10000000000");
    Testing::expectEqual(Internal::powerModulo(Integer(10), exponent, Integer(6)), Integer(4));
    Testing::expectEqual(Internal::powerModulo(Integer(2), exponent + 1, Integer(12)), Integer(8));
    Testing::expectEqual(Internal::powerModulo(Integer(3), exponent, Integer(7)), Integer(4));
    Testing::expectEqual(Internal::powerModulo(Integer(6), exponent, Integer(1) + Integer(highestInt64)), Integer(0));
    Testing::expectEqual(Internal::powerModulo(Integer(0), exponent, Integer(9)), Integer(0));
    // Against the short exponents that are equal modulo phi(m) and as large as the powers of the primes of m need.
    for (std::uint64_t modulus = 1; modulus <= 60; ++modulus) {
        const std::uint64_t totient = modulus == 1 ? 1 : Internal::eulerTotient(Internal::primeFactorization(modulus));
        const Integer reduced = exponent % Integer(totient) + Integer(64 * totient);
        for (std::uint64_t base = 0; base < 20; ++base) {
            Testing::expectEqual(Internal::powerModulo(Integer(base), exponent, Integer(modulus)), Internal::powerModulo(Integer(base), reduced, Integer(modulus)));
        }
    }
}

TEST_CASE(productsOfScatteredNumbersStayFastAndCounted)
{
    const auto scattered = [](int terms, std::int64_t spread) {
        Decimal sum;
        for (int term = 1; term <= terms; ++term) {
            sum += Decimal(std::to_string(7 * term + 1) + "e-" + std::to_string(term * static_cast<std::int64_t>(term) * spread));
        }
        return sum;
    };
    for (const auto& [terms, spread] : {std::pair<int, std::int64_t>{40, 1}, {40, 30}, {120, 400}, {300, 25}, {60, 100'000'000'000}}) {
        const Decimal left = scattered(terms, spread);
        const Decimal right = scattered(terms / 2 + 1, spread * 3 + 1) + Decimal("1e50");
        // (l + r)^2 = l^2 + 2 l r + r^2, whose blocks are not the same ones.
        Testing::expectTrue((left + right) * (left + right) == left * left + 2 * left * right + right * right, std::to_string(terms) + " terms " + std::to_string(spread) + " apart");
        Decimal byTerms;
        for (int term = 1; term <= terms; ++term) {
            byTerms += right * Decimal(std::to_string(7 * term + 1) + "e-" + std::to_string(term * static_cast<std::int64_t>(term) * spread));
        }
        Testing::expectTrue(left * right == byTerms, "term by term");
    }
    // Two million products, each one below the last digit of the one before: refused by the budget, not by the machine.
    const SettingRestorer budget(memoryBudget(), setMemoryBudget);
    const Decimal wide = scattered(1500, 1'000'000'000);
    setMemoryBudget(memoryInUse() + (std::uint64_t{8} << 20));
    Testing::expectThrows<MemoryBudgetExceeded>([&] { (void)(wide * wide); }, "two million segments in 8 MB");
}

TEST_CASE(aRefusedRequestDoesNotDisturbTheOtherThreads)
{
    const SettingRestorer budget(memoryBudget(), setMemoryBudget);
    setMemoryBudget(memoryInUse() + (std::uint64_t{64} << 20));
    std::atomic<bool> isOver{false};
    std::atomic<int> refusals{0};
    std::thread greedy([&] {
        while (!isOver) {
            try {
                Internal::takeFromMemoryBudget(std::uint64_t{1} << 60);
            } catch (const MemoryBudgetExceeded&) {
                ++refusals;
            }
        }
    });
    const Integer base = Math::power(Integer(7), 300);
    bool isDisturbed = false;
    try {
        while (refusals < 50'000) {
            Testing::expectTrue((base * base - base).isNegative() == false, "a small product");
        }
    } catch (const MemoryBudgetExceeded&) {
        isDisturbed = true;
    }
    isOver = true;
    greedy.join();
    Testing::expectTrue(!isDisturbed, "a small request was refused because of a large one");
}

TEST_CASE(aComputationGivenUpStopsOnEveryThread)
{
    // The check only stops the thread that asked, as the one of the Python module does.
    static thread_local bool isAsking = false;
    static std::atomic<std::chrono::steady_clock::time_point> stopTime{std::chrono::steady_clock::time_point::max()};
    const SettingRestorer check(static_cast<InterruptionCheck>(nullptr), setInterruptionCheck);
    isAsking = true;
    setInterruptionCheck([] {
        if (isAsking && std::chrono::steady_clock::now() > stopTime.load()) {
            throw Interrupted();
        }
    });
    const auto start = std::chrono::steady_clock::now();
    stopTime = start + std::chrono::milliseconds(100);
    Testing::expectThrows<Interrupted>([] { (void)Math::e(20'000'000); }, "twenty million digits");
    const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
    isAsking = false;
    stopTime = std::chrono::steady_clock::time_point::max();
    Testing::expectTrue(elapsed.count() < 3, "stopped after " + std::to_string(elapsed.count()) + " s");

    // The tasks of a job inside a task stop when the outer job is given up.
    std::atomic<int> stopped{0};
    Testing::expectThrows<std::runtime_error>([&] {
        Internal::runInParallel(2, [&](std::size_t outer) {
            if (outer == 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                throw std::runtime_error("the first task fails");
            }
            Internal::runInParallel(2, [&](std::size_t) {
                const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(20);
                try {
                    while (std::chrono::steady_clock::now() < limit && Internal::parallelism() > 1) {
                        Internal::stopIfInterrupted();
                    }
                } catch (const Interrupted&) {
                    ++stopped;
                    throw;
                }
            });
        });
    },
        "a job whose first task fails");
    Testing::expectTrue(Internal::parallelism() == 1 || stopped > 0, "the inner tasks stopped");
}

namespace {

// Accepts so many characters, then refuses the others or throws.
class LimitedBuffer final : public std::streambuf {
public:
    LimitedBuffer(std::size_t accepted, bool throws)
        : left_(accepted)
        , throws_(throws)
    {
    }
    [[nodiscard]] const std::string& text() const noexcept { return text_; }
    [[nodiscard]] int refusals() const noexcept { return refusals_; }

protected:
    std::streamsize xsputn(const char* characters, std::streamsize count) override
    {
        const auto taken = std::min(left_, static_cast<std::size_t>(count));
        text_.append(characters, taken);
        left_ -= taken;
        if (taken < static_cast<std::size_t>(count)) {
            refuse();
        }
        return static_cast<std::streamsize>(taken);
    }
    int_type overflow(int_type character) override
    {
        const char text = traits_type::to_char_type(character);
        return xsputn(&text, 1) == 1 ? character : traits_type::eof();
    }

private:
    std::string text_;
    std::size_t left_;
    bool throws_;
    int refusals_ = 0;

    void refuse()
    {
        ++refusals_;
        if (throws_) {
            throw std::runtime_error("no more room");
        }
    }
};

template <class NumberType>
void expectToStopWithTheStream(const NumberType& number, const std::optional<std::string>& whole)
{
    for (const bool throws : {false, true}) {
        for (const std::size_t accepted : {std::size_t{0}, std::size_t{1}, std::size_t{18}, std::size_t{70'000}}) {
            LimitedBuffer buffer(accepted, throws);
            std::ostream output(&buffer);
            output << number;
            Testing::expectEqual(output.fail(), !whole || whole->size() > accepted);
            Testing::expectTrue(!whole || whole->starts_with(buffer.text()), "the first characters");
            Testing::expectTrue(buffer.refusals() <= 2, "the writing stops with the stream");
        }
    }
}

template <class NumberType>
void expectTheWidthOfItsText(const NumberType& number)
{
    std::ostringstream plain;
    plain << number;
    for (const int width : {-3, 0, 1, 12, 300}) {
        for (const auto side : {std::ios::left, std::ios::right, std::ios::internal}) {
            std::ostringstream actual;
            std::ostringstream expected;
            for (std::ostringstream* const output : {&actual, &expected}) {
                output->fill('*');
                output->setf(side, std::ios::adjustfield);
                output->width(width);
            }
            actual << number << '|' << std::setw(4) << 7;
            expected << plain.str() << '|' << std::setw(4) << 7;
            Testing::expectEqual(actual.str(), expected.str());
        }
    }
}

struct GroupedDigits : std::numpunct<char> {
    char do_thousands_sep() const override { return '.'; }
    char do_decimal_point() const override { return ','; }
    std::string do_grouping() const override { return "\3"; }
};

}

TEST_CASE(aStreamThatFailsStopsTheWriting)
{
    expectToStopWithTheStream(Integer("7^300"), Integer("7^300").toString());
    expectToStopWithTheStream(Decimal("-123.456"), "-123.456");
    expectToStopWithTheStream(Rational("-22/7"), "-22/7");
    expectToStopWithTheStream(Number("10^10^20 - 1"), "10^100000000000000000000 - 1");
    // Ten million billion digits, of which nobody wants the others.
    expectToStopWithTheStream(Integer("10^10000000000000000"), std::nullopt);
    expectToStopWithTheStream(Integer("10^10000000000000000") - 1, std::nullopt);
    expectToStopWithTheStream(Decimal("1.5e-10000000000000000") + 1, std::nullopt);
    expectToStopWithTheStream(Rational("1/7").toDecimalTruncatedToPlaces(10'000'000'000'000'000), std::nullopt);

    // The same writing is interrupted.
    const SettingRestorer check(static_cast<InterruptionCheck>(nullptr), setInterruptionCheck);
    static std::atomic<int> calls{0};
    calls = 0;
    setInterruptionCheck([] {
        if (++calls > 5) {
            throw Interrupted();
        }
    });
    struct EndlessBuffer final : std::streambuf {
        std::streamsize xsputn(const char*, std::streamsize count) override { return count; }
        int_type overflow(int_type character) override { return traits_type::not_eof(character); }
    } endless;
    std::ostream output(&endless);
    Testing::expectThrows<Interrupted>([&] { Integer("10^10000000000000000").writeTo(output); }, "a text that nobody waits for");
}

TEST_CASE(numbersHonourTheWidthOfAStream)
{
    expectTheWidthOfItsText(Integer(0));
    expectTheWidthOfItsText(Integer("-7^30"));
    expectTheWidthOfItsText(Integer("7^3000"));
    expectTheWidthOfItsText(Decimal("-0.000123456"));
    expectTheWidthOfItsText(Decimal("1e30"));
    expectTheWidthOfItsText(Fractional("-0.5"));
    expectTheWidthOfItsText(Rational("-22/7"));
    expectTheWidthOfItsText(Math::sqrt(Real(8)));
    expectTheWidthOfItsText(Number("10^10^20 / 7"));
}

TEST_CASE(wordsThatAreNoNumbersFailAsTheStreamSays)
{
    const SettingRestorer decisions(Real::decisionDigits(), Real::setDecisionDigits);
    Real::setDecisionDigits(100);
    std::string undecidable = "floor(10^50*(" + textOfAnUndecidableNumber() + "))";
    std::erase(undecidable, ' ');
    undecidable.replace(undecidable.find("-2cos"), 5, "-2*cos");
    for (const std::string& text : {std::string("abc"), std::string("1/0"), std::string("1e+"), std::string("1e99999999999999999999/0"), std::string("\xff\xfe"), std::string("7^10^10"), undecidable}) {
        std::istringstream input(text + " 5");
        Number number(3);
        input >> number;
        Testing::expectTrue(input.fail() && number == 3, "a failed reading changes nothing: " + text);
        input.clear();
        input >> number;
        Testing::expectTrue(!input.fail() && number == 5, "the next word is read: " + text);
    }
}

TEST_CASE(streamsOfDigitsGoOnAfterAnError)
{
    const SettingRestorer budget(memoryBudget(), setMemoryBudget);
    const std::pair<const char*, std::size_t> numbers[] = {{"pi - 5", 3000}, {"-1/7", 3000}, {"-12345/2^40", 200}, {"-10^10^20 / 7", 10000}, {"5", 10}};
    for (const auto& [text, length] : numbers) {
        const Number number(text);
        setMemoryBudget(unlimitedMemoryBudget);
        const std::string expected = readTextStreamPrefix(*number.openDigitStream(), length);
        std::size_t errors = 0;
        for (std::uint64_t room = 1; room < 60'000; room = room * 5 / 4 + 1) {
            const std::unique_ptr<TextStream> stream = number.openDigitStream();
            std::string actual;
            while (actual.size() < length) {
                try {
                    setMemoryBudget(errors % 2 == 0 ? memoryInUse() + room : unlimitedMemoryBudget);
                    if (!stream->readNextCharacters(actual, std::min<std::size_t>(length - actual.size(), 100))) {
                        break;
                    }
                } catch (const MemoryBudgetExceeded&) {
                    ++errors;
                }
            }
            setMemoryBudget(unlimitedMemoryBudget);
            errors += errors % 2;
            Testing::expectEqual(actual, expected);
        }
    }
    // Read by lengths, whatever fails in the middle.
    for (const std::uint64_t room : {std::uint64_t{0}, std::uint64_t{3000}, std::uint64_t{30'000}}) {
        const std::string expected = readTextStreamPrefix(*Number("pi - 5").openDigitStream(), 5000);
        Internal::TextStreamReader reader(Number("pi - 5").openDigitStream());
        std::string actual;
        for (const std::size_t count : {std::size_t{1}, std::size_t{0}, std::size_t{12}, std::size_t{700}, std::size_t{4000}, std::size_t{287}}) {
            setMemoryBudget(memoryInUse() + room);
            Testing::expectThrows<MemoryBudgetExceeded>([&] { (void)reader.read(100'000); }, "a hundred thousand digits do not fit there");
            setMemoryBudget(unlimitedMemoryBudget);
            actual += reader.read(count);
        }
        Testing::expectEqual(actual, expected);
    }
    Internal::TextStreamReader finite(Number("-12.5").openDigitStream());
    for (const auto& [count, text] : {std::pair<std::size_t, std::string>{3, "-12"}, {100, ".5"}, {100, ""}}) {
        Testing::expectEqual(finite.read(count), text);
    }
    if (Testing::canAllocationsFail()) {
        const Number number("-10^10^20 / 7");
        const std::string expected = readTextStreamPrefix(*number.openDigitStream(), 9000);
        for (std::int64_t rank = 1; rank < 60; ++rank) {
            const std::unique_ptr<TextStream> stream = number.openDigitStream();
            std::string actual;
            while (actual.size() < 9000) {
                try {
                    const Testing::FailingAllocation failure(rank);
                    (void)stream->readNextCharacters(actual, 9000 - actual.size());
                } catch (const std::bad_alloc&) {
                    (void)stream->readNextCharacters(actual, 9000 - actual.size());
                }
            }
            Testing::expectEqual(actual, expected);
        }
    }
}

TEST_CASE(theCalculatorSurvivesItsCommands)
{
    const SettingRestorer budget(memoryBudget(), setMemoryBudget);
    const SettingRestorer decisions(Real::decisionDigits(), Real::setDecisionDigits);
    Real::setDecisionDigits(100);
    Calculator calculator;
    std::ostringstream output;
    std::ostringstream errors;
    calculator.execute("x = " + textOfAnUndecidableNumber(), output, errors);
    for (const char* line : {"y = 10^100000 / 7 + sqrt(2)", "far = exp(10^20) (x + 1)", "z = 5"}) {
        calculator.execute(line, output, errors);
    }
    output.str("");
    calculator.execute(":vars", output, errors);
    Testing::expectTrue(output.str().find("x = (NewType: ") != std::string::npos && output.str().find("do not tell") != std::string::npos, "the name says why it has no digits: " + output.str());
    Testing::expectTrue(output.str().find("far = (NewType: exponent out of range)\n") != std::string::npos, "a number that has no digits: " + output.str());
    Testing::expectTrue(output.str().find("z = 5\n") != std::string::npos, "the names that follow it are listed: " + output.str());
    calculator.execute(":memory 1", output, errors);
    calculator.execute(":vars", output, errors);
    calculator.execute("7^1000", output, errors);
    calculator.execute(":memory unlimited", output, errors);
    output.str("");
    calculator.execute("z + 1", output, errors);
    Testing::expectEqual(output.str(), std::string("6\n"));
}

TEST_CASE(errorsShowUnreadableTextsReadably)
{
    using std::string_literals::operator""s;
    const auto messageOf = [](auto&& request) {
        try {
            request();
        } catch (const std::exception& error) {
            return std::string(error.what());
        }
        return std::string();
    };
    Testing::expectEqual(messageOf([] { (void)Number("1\0"s); }), std::string("position 1: unexpected character '\\x00'"));
    Testing::expectEqual(messageOf([] { (void)Number("\xff"s); }), std::string("position 0: unexpected character '\\xFF'"));
    Testing::expectEqual(messageOf([] { (void)Number("1é"s); }), std::string("position 1: unexpected character 'é'"));
    Testing::expectEqual(messageOf([] { (void)Number("\xe2\x82"s); }), std::string("position 0: unexpected character '\\xE2\\x82'"));
    Testing::expectEqual(messageOf([] { (void)Integer("1\0002"s); }), std::string("NewType: invalid number (unexpected character): \"1\\x002\""));
    Testing::expectEqual(messageOf([] { Calculator().setValue("1x", 3); }), std::string("position 0: \"1x\" is not a name that a value can have"));
    // Cut between two characters.
    const std::string message = messageOf([] {
        std::string text = "x";
        for (int count = 0; count < 100'000; ++count) {
            text += "é";
        }
        (void)Integer(text);
    });
    Testing::expectTrue(message.size() < 200 && message.ends_with("é...\""), message);
    Testing::expectEqual(messageOf([] { (void)Number::fromDecimalLiteral("1eabc"); }), std::string("NewType: invalid number (incomplete exponent): \"1eabc\""));
}

TEST_CASE(divisionsByZeroHaveTheirOwnType)
{
    const std::function<void()> divisions[] = {
        [] { (void)(Integer(1) / Integer(0)); },
        [] { (void)(Integer(1) % 0); },
        [] { (void)(Decimal(1) / Decimal(0)); },
        [] { (void)Math::divide(Decimal(1), Decimal(0), Precision::decimalPlaces(3)); },
        [] { (void)(Rational(1) / Rational(0)); },
        [] { (void)Rational(Integer(1), Integer(0)); },
        [] { (void)Rational("1/0"); },
        [] { (void)Rational(0).reciprocal(); },
        [] { (void)Math::power(Rational(0), -1); },
        [] { (void)Math::power(Decimal(0), -1); },
        [] { (void)Math::power(Decimal(0), Decimal("-0.5"), 10); },
        [] { (void)(Real(1) / (Math::sqrt(Real(2)) * Math::sqrt(Real(2)) - Real(2))); },
        [] { (void)(Number("10^10^20") / Number(0)); },
        [] { (void)(Number(1) % Number("sqrt(4) - 2")); },
        [] { (void)Number("0^-1"); },
        [] { (void)evaluateAs<double>("1/0"); },
        [] { (void)evaluateAs<Decimal>("1 % 0"); },
    };
    for (const std::function<void()>& division : divisions) {
        Testing::expectThrows<DivisionByZero>(division, "division " + std::to_string(&division - divisions));
    }
}

TEST_CASE(theDigitsOfAProgramThatGroupsItsOwnAreNotGrouped)
{
    const auto texts = [] {
        return Calculator().evaluateToText("1/7919; 1234567.5; 10^10^20/7; pi*10^9") + std::format("{:.3f} {} {:>30}", Decimal("1234567.891"), Integer("123456789012"), Rational("1/3")) + Decimal(1234.5).toString()
            + std::to_string(Decimal("1234.5").toDouble() == 1234.5) + memorySizeText(std::uint64_t{3} << 40);
    };
    const std::string expected = texts();
    const std::locale previous = std::locale::global(std::locale(std::locale::classic(), new GroupedDigits));
    const std::string actual = texts();
    std::locale::global(previous);
    Testing::expectEqual(actual, expected);
}

#if defined(TESTING_PROCESSES_FORK)

namespace {

bool isAChildProcess = false;

}

#if defined(__SANITIZE_ADDRESS__)
// Called by the leak sanitizer: a child process has not the threads of its parent, and what only they knew looks lost.
extern "C" int __lsan_is_turned_off() { return isAChildProcess ? 1 : 0; }
#endif

namespace {

// Runs an action in a child process, and tells whether it ended as it should.
template <class Action>
bool succeedsInAChildProcess(Action&& action)
{
    // What waits to be written would be written by both.
    std::cout.flush();
    std::fflush(stdout);
    const pid_t child = fork();
    if (child == 0) {
        constexpr unsigned secondsAllowed = 30;
        isAChildProcess = true;
        alarm(secondsAllowed);
        action();
        _exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

}

TEST_CASE(aProcessThatForksComputesOnBothSides)
{
    const Integer value = Math::power(Integer(7), 100'000);
    const std::string expected = (value * value).preview();
    // Another thread keeps the pool busy, and holds its locks now and then when the process forks.
    std::atomic<bool> isOver{false};
    std::thread busy([&] {
        while (!isOver) {
            (void)(value * value);
        }
    });
    int failures = 0;
    for (int round = 0; round < 40; ++round) {
        const auto computesRight = [&] {
            if ((value * value).preview() != expected) {
                _exit(1);
            }
        };
        failures += succeedsInAChildProcess(computesRight) ? 0 : 1;
    }
    isOver = true;
    busy.join();
    Testing::expectEqual(failures, 0);
    Testing::expectEqual((value * value).preview(), expected);
}

TEST_CASE(aProgramEndsWhileItsThreadsCompute)
{
    int failures = 0;
    for (int round = 0; round < 25; ++round) {
        const auto endsEarly = [&] {
            for (int thread = 0; thread < 3; ++thread) {
                std::thread([] {
                    while (true) {
                        (void)aLittleOfEverything();
                    }
                }).detach();
            }
            std::this_thread::sleep_for(std::chrono::microseconds(700 * round));
            std::exit(0);
        };
        failures += succeedsInAChildProcess(endsEarly) ? 0 : 1;
    }
    Testing::expectEqual(failures, 0);
}

#endif

TEST_CASE(staticObjectsStillComputeAfterMain)
{
    // Checked by the destructor of lastObject, after the last test.
    lastObject.expected = aLittleOfEverything();
    Testing::expectEqual(aLittleOfEverything(), lastObject.expected);
}
