// The library handled badly on purpose: texts that are no numbers, operands that are also results, numbers moved
// away, memory that runs out in the middle of an operation, random lines of the language, very long loops.

#include "NewType/NewMath.hpp"
#include "NewType/NewType.hpp"

#include "tools/Testing.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <functional>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

using namespace NewType;

namespace {

template <class NumberType>
std::string exactTextOf(const NumberType& number)
{
    if constexpr (requires { number.toExactString(); }) {
        return number.toExactString();
    } else {
        return number.toString();
    }
}

template <class NumberType>
std::vector<NumberType> numbersOf(std::initializer_list<const char*> texts)
{
    std::vector<NumberType> numbers;
    for (const char* text : texts) {
        numbers.emplace_back(text);
    }
    return numbers;
}

const std::initializer_list<const char*> integerTexts{"0", "1", "-7", "999999999999999999", "-1000000000000000000", "123456789012345678901234567890", "-10^90", "7^200"};
const std::initializer_list<const char*> decimalTexts{"0", "1", "-7.5", "0.1", "-1e-18", "999999999999999999.999999999999999999", "-123456789012345678901234567890.5", "1e90", "-1e-90", "1.000000000000000000000000000000000000000000000000000000000000000000000000000001"};
const std::initializer_list<const char*> fractionalTexts{"0", "0.5", "-0.25", "0.999999999999999999999999999999999999", "-1e-90"};
const std::initializer_list<const char*> rationalTexts{"0", "1", "-1/3", "22/7", "999999999999999999/1000000000000000001", "-7^100/3^50", "0.1(6)", "1e90", "-1e-90"};
const std::initializer_list<const char*> numberTexts{"0", "1", "-1/3", "sqrt(2)", "-pi / 7", "1 + sqrt(5)", "10^10^20", "-10^10^20 / 7 + 1/3", "7^100"};

// Every type under its own name, each with numbers of all sizes.
template <class Check>
void forEveryType(Check&& check)
{
    check(numbersOf<Integer>(integerTexts));
    check(numbersOf<Decimal>(decimalTexts));
    check(numbersOf<Fractional>(fractionalTexts));
    check(numbersOf<Rational>(rationalTexts));
    std::vector<Real> reals = numbersOf<Real>(rationalTexts);
    reals.insert(reals.end(), {Math::sqrt(Real(2)), -Math::pi() / Real(7), Math::exp(Real(1) / Real(3)) - Real(1)});
    check(reals);
    check(numbersOf<Number>(numberTexts));
}

}

TEST_CASE(textsThatAreNoNumbersAreRefused)
{
    using std::string_literals::operator""s;
    const std::vector<std::string> texts{"", " ", "+", "-", ".", "-.", "+.", "--5", "+-5", "5-", "5+", "1 2", "1_000", "1,5", "1'000", "0x10", "1e+", "1e-", "1e5.0", "1ee5", "e5", ".e5", "1..2", "1.2.3", "10^", "^5",
        "1//3", "/3", "1/", "0.()", "0.(", "0.)", "0.(3)5", "0.(3", "inf", "-inf", "nan", "NaN", "Infinity", "1\0"s, "\0"s, "1\0002"s, "1\x80"s, "\xff\xfe"s, "é", "１", "∞", "½", "1e5e5", "(", ")", "()", "*", "1**", "%", "1%", "#", "$1"};
    for (const std::string& text : texts) {
        Testing::expectThrows<std::invalid_argument>([&] { (void)Integer(text); }, text);
        Testing::expectThrows<std::invalid_argument>([&] { (void)Decimal(text); }, text);
        Testing::expectThrows<std::invalid_argument>([&] { (void)Fractional(text); }, text);
        // The end of a repeating block is optional in a fraction, and a sign may follow another one in an expression.
        if (text != "0.(3") {
            Testing::expectThrows<std::invalid_argument>([&] { (void)Rational(text); }, text);
        }
        if (text != "--5" && text != "+-5") {
            Testing::expectThrows<std::invalid_argument>([&] { (void)Number(text); }, text);
        }
    }
    for (const char* text : {"1/0", "0/0", "0^-1"}) {
        Testing::expectThrows<std::domain_error>([&] { (void)Rational(text); }, text);
        Testing::expectThrows<std::domain_error>([&] { (void)Number(text); }, text);
    }
    for (const char* text : {"1e9223372036854775807", "-1e-9223372036854775808", "1e99999999999999999999999", "10^9223372036854775807"}) {
        Testing::expectThrows<std::out_of_range>([&] { (void)Decimal(text); }, text);
        Testing::expectThrows<std::out_of_range>([&] { (void)Rational(text); }, text);
        Testing::expectEqual(Number(Number(text).toExactString()), Number(text));
    }
    Testing::expectTrue(Decimal("0e99999999999999999999999").isZero(), "a zero has no exponent");
}

TEST_CASE(randomTextsAreNumbersOrErrors)
{
    constexpr std::string_view characters = "00112345678999..--+eE^*/()% ";
    std::mt19937_64 random(20261222);
    std::size_t numberCount = 0;
    for (int round = 0; round < 60'000; ++round) {
        std::string text;
        for (std::size_t length = 1 + random() % 9; length > 0; --length) {
            text += characters[random() % characters.size()];
        }
        // Towers of powers and exponents of more than three digits only take time.
        const std::size_t firstExponent = text.find_first_of("eE^*");
        const std::size_t lastExponent = text.find_last_of("eE^*");
        if (firstExponent != std::string::npos && (lastExponent > firstExponent + 1 || text.size() - lastExponent > 4)) {
            continue;
        }
        const auto readsItsOwnText = [&]<class NumberType>(std::type_identity<NumberType>) {
            try {
                const NumberType number(text);
                Testing::expectEqual(NumberType(exactTextOf(number)), number);
                ++numberCount;
            } catch (const std::invalid_argument&) {
            } catch (const std::domain_error&) {
            } catch (const std::length_error&) {
            }
        };
        readsItsOwnText(std::type_identity<Integer>());
        readsItsOwnText(std::type_identity<Decimal>());
        readsItsOwnText(std::type_identity<Rational>());
        readsItsOwnText(std::type_identity<Number>());
    }
    Testing::expectTrue(numberCount > 5000, "many of the texts are numbers");
}

TEST_CASE(operandsMayAlsoBeTheResult)
{
    forEveryType([]<class NumberType>(const std::vector<NumberType>& numbers) {
        for (const NumberType& original : numbers) {
            NumberType value = original;
            NumberType& same = value;
            value = same;
            Testing::expectEqual(value, original);
            value = std::move(same);
            Testing::expectEqual(value, original);
            std::swap(value, same);
            Testing::expectEqual(value, original);

            value += same;
            Testing::expectEqual(value, original + original);
            value = original;
            value -= same;
            Testing::expectTrue(value.isZero() && !value.isNegative() && exactTextOf(value) == "0", "x - x is 0");
            value = original;
            value *= same;
            Testing::expectEqual(value, original * original);
            value = original;
            value = value - value + value;
            Testing::expectEqual(value, original);
            if (!original.isZero()) {
                value = original;
                value /= same;
                Testing::expectEqual(value, original / original);
                value = original;
                value = value * value / value;
                Testing::expectEqual(value, original * original / original);
            }
            Testing::expectEqual(-(-value), value);
        }
    });
}

TEST_CASE(numbersMovedAwayAreZero)
{
    forEveryType([]<class NumberType>(const std::vector<NumberType>& numbers) {
        static_assert(std::is_nothrow_move_constructible_v<NumberType> && std::is_nothrow_move_assignable_v<NumberType>);
        static_assert(std::is_nothrow_swappable_v<NumberType>);
        const auto expectZero = [](const NumberType& moved) {
            Testing::expectTrue(moved.isZero() && !moved.isNegative(), "a number moved away is zero");
            Testing::expectEqual(moved, NumberType());
            Testing::expectEqual(exactTextOf(moved), std::string("0"));
        };
        for (const NumberType& original : numbers) {
            NumberType source = original;
            NumberType target = std::move(source);
            Testing::expectEqual(target, original);
            expectZero(source);
            source += target;
            Testing::expectEqual(source, original);

            target = NumberType();
            target = std::move(source);
            Testing::expectEqual(target, original);
            expectZero(source);
            source -= target;
            source *= target;
            Testing::expectEqual(source, -(original * original));
        }
    });
}

TEST_CASE(numbersLiveInContainersAndSort)
{
    forEveryType([]<class NumberType>(const std::vector<NumberType>& numbers) {
        std::mt19937 random(5);
        std::vector<NumberType> many;
        for (int copies = 0; copies < 30; ++copies) {
            many.insert(many.begin() + static_cast<std::ptrdiff_t>(many.size() / 2), numbers.begin(), numbers.end());
        }
        std::shuffle(many.begin(), many.end(), random);
        std::sort(many.begin(), many.end());
        Testing::expectTrue(std::is_sorted(many.begin(), many.end()), "sorted");
        many.erase(std::unique(many.begin(), many.end()), many.end());
        const std::set<NumberType> expected(numbers.begin(), numbers.end());
        Testing::expectEqual(many.size(), expected.size());
        Testing::expectTrue(std::equal(many.begin(), many.end(), expected.begin()), "the same numbers as a set");

        std::map<NumberType, std::size_t> positions;
        for (std::size_t index = 0; index < many.size(); ++index) {
            positions.emplace(many[index], index);
        }
        for (std::size_t index = 0; index < many.size(); ++index) {
            Testing::expectEqual(positions.at(many[index]), index);
        }
    });
}

TEST_CASE(functionsNestedTooDeeplyAreRefused)
{
    // Each step adds a level to the exact form; the last ones hold the level below twice, so that the text of the
    // form doubles at each step.
    using Step = Real (*)(const Real&);
    static constexpr Step steps[] = {
        [](const Real& x) { return Math::sqrt(x + 1); },
        [](const Real& x) { return Math::ln(x + 3); },
        [](const Real& x) { return Math::power(x + 1, Real(Rational("1/7"))) + Math::pi(); },
        [](const Real& x) { return 1 / (Math::sin(x) + 3); },
        [](const Real& x) { return Math::cosh(x / 5) / 2; },
        [](const Real& x) { const Real angle = Math::atan(x); return angle + angle * angle / 3; },
    };
    for (const Step step : steps) {
        Real value = Math::pi();
        int levels = 0;
        try {
            for (; levels < 1000; ++levels) {
                value = step(value);
            }
        } catch (const std::length_error&) {
        }
        Testing::expectTrue(levels >= 100 && levels < 1000, "the levels are counted");
        // The deepest number still has its digits and a text, whole or refused.
        Testing::expectTrue(value > 0 && !value.toDecimal(Precision::significantDigits(30)).isZero(), "the digits");
        Testing::expectTrue(!Number(value).toReadableString().empty(), "a text to show");
        try {
            Testing::expectTrue(value.toExactString(100'000).size() <= 100'000, "a short text");
        } catch (const std::length_error&) {
        }
    }

    Calculator calculator;
    Testing::expectTrue(calculator.evaluateToText("f(n) = if(n < 1, 1, sqrt(1 + f(n - 1))); f(199)").find("1.61803398874989484820458683436563811772030917980576...") != std::string::npos, "199 square roots");
    Testing::expectEqual(calculator.evaluateToText(std::string(20'000, '(') + "7" + std::string(20'000, ')')), std::string("7"));
    Testing::expectEqual(calculator.evaluateToText(std::string(20'000, '-') + "7"), std::string("7"));
    std::string roots;
    for (int level = 0; level < 3000; ++level) {
        roots += "sqrt(";
    }
    Testing::expectEqual(calculator.evaluateToText(roots + "1" + std::string(3000, ')')), std::string("1"));
}

TEST_CASE(memoryThatRunsOutLeavesTheOperandsAsTheyWere)
{
    const std::uint64_t previousBudget = memoryBudget();
    std::mt19937_64 random(1);
    const auto digits = [&](std::size_t count) {
        std::string text(1, static_cast<char>('1' + random() % 9));
        while (text.size() < count) {
            text += static_cast<char>('0' + (random() % 5 == 0 ? 9 : random() % 10));
        }
        return text;
    };
    std::size_t failures = 0;
    for (int round = 0; round < 60; ++round) {
        setMemoryBudget(unlimitedMemoryBudget);
        const std::size_t size = 1 + random() % 6000;
        const Integer left(digits(size));
        const Integer right(digits(1 + random() % size));
        const Decimal decimal(digits(size) + "." + digits(100));
        const Rational fraction(left, right);
        const std::array<std::string, 4> before{left.toString(), right.toString(), decimal.toString(), fraction.toString()};
        const std::function<std::string()> operations[] = {
            [&] { return (left * right).toString(); },
            [&] { return (left / right).toString(); },
            [&] { return (decimal - Decimal(left)).toString(); },
            [&] {
                Integer accumulator = left;
                accumulator += right;
                accumulator *= accumulator;
                accumulator -= left;
                return accumulator.toString();
            },
            [&] { return (fraction + fraction * fraction).toString(); },
            [&] { return Math::divide(decimal, Decimal(right), Precision::significantDigits(500)).toString(); },
            [&] { return Math::sqrt(decimal, 1000).toString(); },
            [&] { return (Real(fraction) * Math::sqrt(Real(2))).toString(Precision::significantDigits(700)); },
            [&] { return integerFromHexadecimal(toHexadecimal(left)).toString(); },
        };
        const std::function<std::string()>& operation = operations[random() % std::size(operations)];
        const std::string expected = operation();
        for (int attempt = 0; attempt < 5; ++attempt) {
            setMemoryBudget(memoryInUse() + 1 + random() % (std::uint64_t{1} << (4 + random() % 14)));
            try {
                Testing::expectEqual(operation(), expected);
            } catch (const MemoryBudgetExceeded&) {
                ++failures;
            }
            setMemoryBudget(unlimitedMemoryBudget);
            const std::array<std::string, 4> after{left.toString(), right.toString(), decimal.toString(), fraction.toString()};
            Testing::expectTrue(after == before, "the operands keep their values");
        }
        Testing::expectEqual(operation(), expected);
    }
    setMemoryBudget(previousBudget);
    Testing::expectTrue(failures > 50, "the budget runs out in many places");
}

namespace {

// Runs left (operation)= right under budgets that run out anywhere: the number has its new value or its old one, never
// something between the two. Returns the number of times the memory ran out.
template <class NumberType>
std::size_t failuresOfOperationsInPlace(const std::string& leftText, const std::string& rightText, std::mt19937_64& random)
{
    const auto numberOf = [](const std::string& text) {
        if constexpr (std::is_same_v<NumberType, Real>) {
            return Number(text).toReal();
        } else {
            return NumberType(text);
        }
    };
    const std::function<void(NumberType&, const NumberType&)> operations[] = {
        [](NumberType& left, const NumberType& right) { left += right; },
        [](NumberType& left, const NumberType& right) { left -= right; },
        [](NumberType& left, const NumberType& right) { left *= right; },
        [](NumberType& left, const NumberType& right) { left /= right; },
        [](NumberType& left, const NumberType& right) {
            if constexpr (requires { left %= right; }) {
                left %= right;
            }
        },
        [](NumberType& left, const NumberType&) { ++left; },
        [](NumberType& left, const NumberType&) { (void)left--; },
        [](NumberType& left, const NumberType&) { left *= left; },
        [](NumberType& left, const NumberType&) { left += left; },
        [](NumberType& left, const NumberType&) { left -= left; },
    };
    const std::string before = exactTextOf(numberOf(leftText));
    const NumberType right = numberOf(rightText);
    std::size_t failures = 0;
    for (const auto& operation : operations) {
        std::string expected;
        try {
            NumberType left = numberOf(leftText);
            operation(left, right);
            expected = exactTextOf(left);
        } catch (const std::invalid_argument&) {
            expected = before;
        }
        for (int attempt = 0; attempt < 6; ++attempt) {
            NumberType left = numberOf(leftText);
            bool ranOut = false;
            setMemoryBudget(memoryInUse() + 1 + random() % (std::uint64_t{1} << (3 + random() % 14)));
            try {
                operation(left, right);
            } catch (const MemoryBudgetExceeded&) {
                ranOut = true;
            } catch (const std::invalid_argument&) {
            }
            setMemoryBudget(unlimitedMemoryBudget);
            Testing::expectEqual(exactTextOf(left), ranOut ? before : expected);
            failures += ranOut ? 1 : 0;
        }
    }
    return failures;
}

}

TEST_CASE(operationsInPlaceThatFailChangeNothing)
{
    const std::uint64_t previousBudget = memoryBudget();
    setMemoryBudget(unlimitedMemoryBudget);
    std::mt19937_64 random(2);
    const auto digits = [&](std::size_t longest) {
        std::string text(1, static_cast<char>('1' + random() % 9));
        for (std::size_t count = random() % longest; count != 0; --count) {
            text += static_cast<char>('0' + (random() % 4 == 0 ? 9 : random() % 10));
        }
        return text;
    };
    const auto sign = [&] { return random() % 2 == 0 ? "-" : ""; };
    std::size_t failures[6] = {};
    for (int round = 0; round < 25; ++round) {
        const auto integer = [&] { return sign() + digits(1500); };
        const auto decimal = [&] { return sign() + digits(900) + "." + digits(900); };
        const auto fractional = [&] { return std::string(sign()) + "0." + digits(1500); };
        const auto fraction = [&] { return sign() + digits(700) + "/" + digits(700); };
        const auto real = [&] { return sign() + digits(300) + "/" + digits(300) + " + sqrt(2) * " + digits(300); };
        failures[0] += failuresOfOperationsInPlace<Integer>(integer(), integer(), random);
        failures[1] += failuresOfOperationsInPlace<Decimal>(decimal(), decimal(), random);
        failures[2] += failuresOfOperationsInPlace<Fractional>(fractional(), fractional(), random);
        failures[3] += failuresOfOperationsInPlace<Rational>(fraction(), fraction(), random);
        failures[4] += failuresOfOperationsInPlace<Real>(real(), real(), random);
        const std::string numbers[] = {integer(), fraction(), real(), "10^10^20 * " + integer() + " + " + fraction()};
        failures[5] += failuresOfOperationsInPlace<Number>(numbers[random() % 4], numbers[random() % 4], random);
    }
    setMemoryBudget(previousBudget);
    for (const std::size_t count : failures) {
        Testing::expectTrue(count > 100, "the budget runs out in many places: " + std::to_string(count));
    }
}

// The last texts are known by their place and by their characters: a buffer that changes gives other numbers.
TEST_CASE(aTextReadAgainGivesTheNumberThatItHolds)
{
    for (int round = 0; round < 3; ++round) {
        Integer counted("41");
        Rational fraction("1/3");
        Number number("0.5 + 1");
        ++counted;
        fraction *= 3;
        number += 1;
        Testing::expectTrue(counted == 42 && fraction == 1 && number == Number(5) / 2, "a number changes, not its text");
        Testing::expectTrue(Integer("1.75") == 1 && Decimal("1.75") > 1 && Fractional("1.75") == Fractional("0.75"), "each type reads a text its way");
        Testing::expectThrows<std::invalid_argument>([] { (void)Integer("4 1"); }, "a text that is no number, again");
        Testing::expectThrows<std::domain_error>([] { (void)Rational("1/0"); }, "a fraction that is no number, again");
    }
    std::mt19937_64 random(8);
    std::array<char, 40> buffer{};
    for (int round = 0; round < 40'000; ++round) {
        const auto value = static_cast<std::int64_t>(random() >> (random() % 64)) * (random() % 2 == 0 ? 1 : -1);
        const auto denominator = static_cast<std::int64_t>(1 + random() % 9);
        const std::string integerText = std::to_string(value);
        const std::string text = random() % 2 == 0 ? integerText : integerText + "/" + std::to_string(denominator);
        const std::size_t offset = random() % 3;
        std::copy(text.begin(), text.end(), buffer.begin() + static_cast<std::ptrdiff_t>(offset));
        const std::string_view view(buffer.data() + offset, text.size());
        const Rational expected = text.size() == integerText.size() ? Rational(value) : Rational(value, denominator);
        const bool isRight = random() % 2 == 0 ? Rational(view) == expected : Number(view) == Number(expected);
        const std::string_view digits(buffer.data() + offset, integerText.size());
        if (!isRight || Integer(digits) != value || Decimal(digits) != value) {
            Testing::expectEqual(text, std::string("a text read right"));
        }
    }
    // Short decimals against the general reader, which an exponent calls.
    for (int round = 0; round < 40'000; ++round) {
        std::string text = std::to_string(random() >> (4 + random() % 60));
        text.resize(std::min<std::size_t>(text.size(), 1 + random() % 20));
        if (random() % 3 != 0) {
            text.insert(random() % (text.size() + 1), ".");
        }
        if (random() % 3 == 0) {
            text.insert(0, random() % 2 == 0 ? "-" : "-0");
        }
        if (Decimal(text) != Decimal(text + "e0")) {
            Testing::expectEqual(text, std::string("a decimal read right"));
        }
    }
    for (const char* text : {"", ".", "-", "-.", "+.", "1.2.3", "--1", "1-", "1..", "0x1", "\t"}) {
        Testing::expectThrows<std::invalid_argument>([&] { (void)Decimal(text); }, text);
    }
}

namespace {

// The places where a computation may stop that are left before it does.
std::atomic<std::int64_t> placesLeft{0};

void stopAfterThePlacesLeft()
{
    if (placesLeft.fetch_sub(1) == 0) {
        throw Interrupted();
    }
}

}

TEST_CASE(interruptedComputationsLeaveEverythingAsItWas)
{
    const Integer left = Math::power(Integer(7), 4000) + 1;
    const Rational fraction(left, Math::power(Integer(3), 5000));
    const Real root = Math::sqrt(Real(fraction)) + 1;
    Calculator calculator;
    (void)calculator.evaluateToText("fib(n) = if(n < 2, n, fib(n - 1) + fib(n - 2)); x = 7");
    const std::function<std::string()> computations[] = {
        [&] { return (left * left / 13).toString(); },
        [&] { return (fraction * fraction - fraction).toString(); },
        [&] { return root.toString(Precision::significantDigits(5000)); },
        [&] { return Math::exp(Decimal("1.25"), 4000).toString(); },
        [&] { return Number("sqrt(3 + 2 sqrt(2)) == 1 + sqrt(2)").toString(); },
        [&] { return calculator.evaluateToText("fib(15) + x"); },
        [&] {
            std::ostringstream output;
            const std::unique_ptr<TextStream> stream = Math::pi().openDigitStream();
            (void)copyTextStream(*stream, output, 200'000);
            return output.str();
        },
    };
    std::mt19937_64 random(3);
    std::size_t interruptions = 0;
    for (const auto& computation : computations) {
        const auto textOrError = [&] {
            try {
                return computation();
            } catch (const Expressions::ExpressionError& error) {
                return std::string(error.what());
            }
        };
        placesLeft = std::numeric_limits<std::int64_t>::max();
        setInterruptionCheck(stopAfterThePlacesLeft);
        const std::string expected = textOrError();
        const auto places = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max() - placesLeft);
        for (int attempt = 0; attempt < 30 && places != 0; ++attempt) {
            placesLeft = static_cast<std::int64_t>(random() % places);
            try {
                Testing::expectEqual(textOrError(), expected);
            } catch (const Interrupted&) {
                ++interruptions;
            }
        }
        setInterruptionCheck(nullptr);
        Testing::expectEqual(textOrError(), expected);
    }
    Testing::expectTrue(interruptions > 100, std::to_string(interruptions) + " interruptions");
    Testing::expectEqual(calculator.evaluateToText("x"), std::string("7"));
}

// A number of digits that no memory holds is refused before the computation, not after hours of it.
TEST_CASE(absurdNumbersOfDigitsAreRefusedAtOnce)
{
    constexpr std::int64_t absurd = 1'000'000'000'000'000;
    const std::function<void()> requests[] = {
        [] { (void)Math::pi(absurd); },
        [] { (void)Math::e(absurd); },
        [] { (void)Math::sqrt(Decimal(2), absurd); },
        [] { (void)Math::cbrt(Decimal(2), absurd); },
        [] { (void)Math::root(Decimal(2), 1'000'000, absurd); },
        [] { (void)Math::exp(Decimal("1.5"), absurd); },
        [] { (void)Math::ln(Decimal("1.5"), absurd); },
        [] { (void)Math::sin(Decimal("1.5"), absurd); },
        [] { (void)Math::atan(Decimal("1.5"), absurd); },
        [] { (void)Math::power(Decimal("1.5"), Decimal("0.3"), absurd); },
        [] { (void)Math::divide(Decimal(Math::power(Integer(3), 300)), Decimal(Math::power(Integer(7), 401)), Precision::significantDigits(absurd)); },
        [] { (void)Math::divide(Decimal(1), Decimal(1'000'000'007), Precision::significantDigits(std::numeric_limits<std::int64_t>::max() - 1)); },
        [] { (void)(Math::sqrt(Real(2)) + Math::pi()).toDecimal(Precision::decimalPlaces(absurd)); },
        [] { (void)Number("floor(exp(10^15))"); },
        [] { (void)Number("(exp(10^15) + 1) % 2"); },
        [] { (void)Number("exp(exp(35)) - floor(exp(exp(35)))"); },
        [] { (void)Number("round(pi, 10^15)"); },
        [] { (void)Math::power(Integer(3), absurd); },
    };
    const std::uint64_t previousBudget = memoryBudget();
    for (const std::uint64_t budget : {unlimitedMemoryBudget, std::uint64_t{1} << 30}) {
        setMemoryBudget(budget);
        for (const std::function<void()>& request : requests) {
            Testing::expectThrows<std::length_error>([&] { request(); }, "request " + std::to_string(&request - requests));
        }
    }
    setMemoryBudget(previousBudget);
}

// The largest and the smallest numbers of digits that a Precision can hold, and those around the largest exponents.
TEST_CASE(longNumbersMostlyMadeOfZerosCostLittle)
{
    // 10^(10^16) + 1, whose remainders are those of pow(10, 10**16, m) + 1 in Python.
    const Integer sparse = Integer("1e10000000000000000") + 1;
    Testing::expectEqual((sparse % 97).toString(), std::string("36"));
    Testing::expectEqual((sparse % Integer(1'000'000'007)).toString(), std::string("293281400"));
    Testing::expectEqual((sparse % Integer("18446744073709551557")).toString(), std::string("18203584389029396291"));
    Testing::expectEqual((-sparse % 97).toString(), std::string("-36"));
    Testing::expectEqual(std::hash<Integer>()(sparse), std::size_t{1317316511808373522});
    Testing::expectEqual(std::hash<Rational>()(Rational(sparse, 9)), std::size_t{1427392395319649253});
    Testing::expectTrue(Math::gcd(sparse, Integer(1234567890)) == 1, "gcd with a short number");

    const Integer tenToThe19(std::uint64_t{10'000'000'000'000'000'000u});
    Testing::expectTrue(sparse / tenToThe19 == Integer("1e9999999999999981"), "divided by 10^19");
    Testing::expectTrue(sparse % tenToThe19 == 1, "the last nineteen digits");

    const Precision precision = Precision::significantDigits(20);
    Testing::expectEqual(Rational(sparse, 9).toDecimal(precision).toString(true), std::string("1.1111111111111111111e9999999999999999"));
    Testing::expectEqual(Math::sqrt(Decimal(sparse), precision).toString(true), std::string("1e5000000000000000"));
    Testing::expectEqual(Math::sqrt(Real(sparse)).toDecimal(precision).toString(true), std::string("1e5000000000000000"));
    Testing::expectTrue(Math::sqrt(Real(sparse)) * Math::sqrt(Real(sparse)) == Real(sparse), "sqrt(x) sqrt(x) = x");
    Testing::expectTrue(Math::sqrt(Real(Integer("4e10000000000000000"))) == Real(Integer("2e5000000000000000")), "sqrt(4 10^(2 n)) = 2 10^n");
    Testing::expectTrue(Math::power(Rational("0.5e4000000000000000"), -3) == Rational("8e-12000000000000000"), "a power of a number that ends with zeros");
    Testing::expectThrows<std::length_error>([&] { (void)sparse.toString(true); }, "ten million billion digits");
}

TEST_CASE(anyPrecisionGivesAResultOrAnError)
{
    constexpr std::int64_t lowest = std::numeric_limits<std::int64_t>::min();
    constexpr std::int64_t highest = std::numeric_limits<std::int64_t>::max();
    constexpr std::int64_t largestExponent = std::int64_t{1} << 56;
    std::vector<Precision> precisions;
    for (const std::int64_t count : {lowest, lowest + 1, lowest / 2, -largestExponent - 1, -largestExponent, std::int64_t{-1000}, std::int64_t{-1}, std::int64_t{0}, std::int64_t{1}, largestExponent, largestExponent + 1, highest / 2, highest - 8, highest - 4, highest - 1, highest}) {
        for (const RoundingMode mode : {RoundingMode::HalfEven, RoundingMode::Floor, RoundingMode::AwayFromZero}) {
            precisions.push_back(Precision::decimalPlaces(count, mode));
            if (count > 0) {
                precisions.push_back(Precision::significantDigits(count, mode));
            }
        }
    }
    using Function = Decimal (*)(const Decimal&, const Precision&);
    const Function functions[] = {
        [](const Decimal& x, const Precision& precision) { return x.rounded(precision); },
        [](const Decimal& x, const Precision& precision) { return Math::divide(x, Decimal(3), precision); },
        [](const Decimal& x, const Precision& precision) { return Math::sqrt(x, precision); },
        [](const Decimal& x, const Precision& precision) { return Math::cbrt(x, precision); },
        [](const Decimal& x, const Precision& precision) { return Math::root(x, 12, precision); },
        [](const Decimal& x, const Precision& precision) { return Math::power(x, Decimal("0.3"), precision); },
        [](const Decimal& x, const Precision& precision) { return Math::power(x, -3, precision); },
        [](const Decimal& x, const Precision& precision) { return Math::exp(x, precision); },
        [](const Decimal& x, const Precision& precision) { return Math::ln(x, precision); },
        [](const Decimal& x, const Precision& precision) { return Math::log2(x, precision); },
        [](const Decimal& x, const Precision& precision) { return Math::sin(x, precision); },
        [](const Decimal& x, const Precision& precision) { return Math::tan(x, precision); },
        [](const Decimal& x, const Precision& precision) { return Math::atan(x, precision); },
        [](const Decimal& x, const Precision& precision) { return Math::sinh(x, precision); },
        [](const Decimal& x, const Precision& precision) { return Math::tanh(x, precision); },
        [](const Decimal& x, const Precision& precision) { return Rational(Integer(1), Integer(x)).toDecimal(precision); },
        [](const Decimal& x, const Precision& precision) { return (Math::sqrt(Real(x)) + Math::pi()).toDecimal(precision); },
        [](const Decimal& x, const Precision& precision) { return (Number("10^10^30 / 7") + Number(x)).toDecimal(precision); },
        [](const Decimal& x, const Precision& precision) { return (Number("10^(-10^30)") * Number(x)).toDecimal(precision); },
    };
    std::size_t answers = 0;
    std::size_t errors = 0;
    for (const Precision& precision : precisions) {
        for (const char* text : {"2", "4", "0.25", "1e-40", "1.5e300", "1e72057594037927900", "1e-72057594037927900"}) {
            const Decimal argument(text);
            for (const Function& function : functions) {
                try {
                    (void)function(argument, precision);
                    ++answers;
                } catch (const std::exception&) {
                    ++errors;
                }
            }
        }
    }
    Testing::expectTrue(answers > 1'000 && errors > 1'000, "some of these precisions have an answer, others none");
}

TEST_CASE(randomLinesGiveValuesOrDocumentedErrors)
{
    static constexpr std::string_view tokens[] = {"0", "1", "2", "3", "7", "10", "0.5", "1/3", "0.(3)", "1e5", "1e-7", "40", "99999999999999999999", "+", "-", "*", "/", "%", "^", "**", "(", ")", "(", ")", ",", ";", "=", "==", "!=", "<", ">=",
        "and", "or", "not", "&&", "||", "!", "&", "true", "false", "if(", "if", "pi", "e", "ans", "x", "f", "f(", "sqrt(", "cbrt(", "root(", "pow(", "exp(", "ln(", "log(", "sin(", "cos(", "tan(", "atan(", "tanh(", "abs(", "floor(", "round(", "min(", "max(",
        " ", "\t", "π", "×", "−", "≤", "√", "é", ".", "..", "1e", "e5", "1.2.3", "_", "'", "#", "[", "{", "\\", "\x80", "\xff", "10**40", "1e999999999", "1e-999999999"};
    static constexpr std::string_view programs[] = {"x = 1/3; y = x^2 + 1; x*y", "f(a, b) = if(a < b, a^2, b - a); f(2, 3) + f(3, 2)", "fact(n) = if(n <= 1, 1, n*fact(n-1)); fact(20)", "sqrt(2)*sqrt(8) == 4 and not (pi < 3)", "sin(pi/6) + cos(pi/3) - tan(pi/4)",
        "10**40**40 - 1 > pi", "(10**40**40 - 1) % 97", "round(ln(1 + sqrt(2)), 10)", "max(1, 2, 3)/min(4, 5) + abs(-7) % 3", "log(8, 2) + root(27, 3) + pow(2, 0.5)^2", "x = 5; g(x) = x + 1; g(x) - x"};
    const std::int64_t previousDecisionDigits = Real::decisionDigits();
    Real::setDecisionDigits(200);
    std::mt19937_64 random(3);
    Calculator calculator({.digits = 20});
    std::size_t valueCount = 0;
    std::size_t errorCount = 0;
    for (int round = 0; round < 6000; ++round) {
        std::string line;
        if (random() % 2 == 0) {
            for (std::size_t length = 1 + random() % 8; length > 0; --length) {
                line += tokens[random() % std::size(tokens)];
            }
        } else {
            line = programs[random() % std::size(programs)];
            for (std::size_t changes = 1 + random() % 3; changes > 0; --changes) {
                const std::size_t position = random() % line.size();
                if (random() % 2 == 0 && line.size() > 3) {
                    line.erase(position, 1 + random() % 2);
                } else {
                    line.insert(position, tokens[random() % std::size(tokens)]);
                }
            }
        }
        // More than one tower of powers can ask for millions of digits, legitimately.
        if (std::count(line.begin(), line.end(), '^') + std::count(line.begin(), line.end(), '*') > 6) {
            continue;
        }
        calculator.setDecimalMode(random() % 4 == 0);
        if (round % 100 == 0) {
            calculator.clearNames();
        }
        try {
            (void)calculator.evaluateToText(line);
            ++valueCount;
        } catch (const Expressions::ExpressionError& error) {
            ++errorCount;
            Testing::expectTrue(error.position() <= line.size(), "the error is inside the line: " + line);
        } catch (const std::exception& error) {
            ++errorCount;
            const bool isDocumented = dynamic_cast<const std::domain_error*>(&error) != nullptr || dynamic_cast<const std::invalid_argument*>(&error) != nullptr || dynamic_cast<const std::length_error*>(&error) != nullptr
                || dynamic_cast<const std::overflow_error*>(&error) != nullptr || dynamic_cast<const Undecidable*>(&error) != nullptr || dynamic_cast<const MemoryBudgetExceeded*>(&error) != nullptr;
            Testing::expectTrue(isDocumented, std::string(error.what()) + " for: " + line);
        }
    }
    Real::setDecisionDigits(previousDecisionDigits);
    Testing::expectTrue(valueCount > 300 && errorCount > 2000, "values and errors");
}

TEST_CASE(longLoopsStayExact)
{
    constexpr std::uint64_t iterations = 100'000'000;
    Integer sum;
    const Integer two(2);
    for (std::uint64_t index = 0; index < iterations; ++index) {
        sum += two;
    }
    Testing::expectEqual(sum, 2 * iterations);

    // Through 10^18, 10^36, 10^54 and 10^72, where a number gets one limb more, up and down.
    for (const std::int64_t exponent : {18, 36, 54, 72, 90}) {
        const Integer boundary = Math::power(Integer(10), exponent);
        Integer counter = boundary - 1'000'000;
        for (int index = 0; index < 1'000'000; ++index) {
            counter += 2;
        }
        Testing::expectEqual(counter, boundary + 1'000'000);
        for (Integer index = 0; index < 1'000'000; ++index) {
            counter -= two;
        }
        Testing::expectEqual(counter, boundary - 1'000'000);
    }

    Integer squares;
    for (Integer index = 0; index < 1'000'000; ++index) {
        squares += index * index;
    }
    Testing::expectEqual(squares.toString(), std::string("333332833333500000"));

    // Ten million times 0.1: exactly one million.
    Decimal tenths;
    const Decimal tenth("0.1");
    for (int index = 0; index < 10'000'000; ++index) {
        tenths += tenth;
    }
    Testing::expectEqual(tenths.toString(), std::string("1000000"));

    // 1/3 + 1/3 + ... and the sum 1/(1*2) + 1/(2*3) + ... + 1/(n (n+1)) = n/(n+1).
    Rational thirds;
    const Rational third("1/3");
    for (int index = 0; index < 3'000'000; ++index) {
        thirds += third;
    }
    Testing::expectEqual(thirds.toString(), std::string("1000000"));
    Rational telescope;
    for (std::int64_t index = 1; index <= 200'000; ++index) {
        telescope += Rational(Integer(1), Integer(index) * (index + 1));
    }
    Testing::expectEqual(telescope.toString(), std::string("200000/200001"));

    // Whatever way it is written, the same loop on the most general type.
    Number general;
    for (int index = 0; index < 1'000'000; ++index) {
        general += 2;
    }
    Testing::expectEqual(general, Number(2'000'000));
}

TEST_CASE(threadsShareNumbersAndTheirDigits)
{
    const Real irrational = Math::sqrt(Real(3) + Math::sin(Real(1))) + Math::ln(Real(7)) * Math::pi();
    const Number giant("10^10^20 / 7 - 1/3");
    const Integer large = Math::power(Integer(7), 4000);
    const auto work = [&](int thread) {
        std::string text;
        for (int round = 0; round < 6; ++round) {
            const std::int64_t digits = 40 + 60 * ((round + thread) % 4);
            text += irrational.toString(Precision::significantDigits(digits)).substr(0, 30);
            text += Math::exp(Real(Rational(Integer(round + 1), Integer(9)))).toString(Precision::significantDigits(digits)).substr(0, 20);
            text += (giant + round).preview(10);
            Integer own = large;
            own += round;
            text += (own * large - large * large).toString();
            text += irrational == Math::sqrt(Real(3) + Math::sin(Real(1))) + Math::pi() * Math::ln(Real(7)) ? "=" : "!";
        }
        return text;
    };
    const auto expectedOf = [&](int thread) { return work(thread); };
    std::array<std::string, 4> results;
    {
        std::vector<std::thread> threads;
        for (int thread = 0; thread < 4; ++thread) {
            threads.emplace_back([&, thread] { results[static_cast<std::size_t>(thread)] = work(thread); });
        }
        for (std::thread& thread : threads) {
            thread.join();
        }
    }
    for (int thread = 0; thread < 4; ++thread) {
        Testing::expectEqual(results[static_cast<std::size_t>(thread)], expectedOf(thread));
    }
}
