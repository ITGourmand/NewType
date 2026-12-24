// Numbers of different types in the same operation, those of the language included: the type of the result, its value
// against exact fractions, and what does not compile. The functions of Math, for every type.

#include "NewType/NewMath.hpp"

#include "tools/Testing.hpp"

#include <cmath>
#include <compare>
#include <concepts>
#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace NewType;

namespace {

template <class Left, class Right>
using Sum = decltype(std::declval<Left>() + std::declval<Right>());

template <class Expected, class Left, class... Rights>
constexpr bool meetsIn = ((std::is_same_v<Sum<Left, Rights>, Expected> && std::is_same_v<Sum<Rights, Left>, Expected>) && ...);

template <class Left, class Right>
concept Assignable = requires(Left left, const Right right) {
    left = right;
    left += right;
    left -= right;
    left *= right;
};

template <class Left, class... Rights>
constexpr bool takesInPlace = (Assignable<Left, Rights> && ...);
template <class Left, class... Rights>
constexpr bool refusesInPlace = !(Assignable<Left, Rights> || ...);

template <class Left, class Right>
concept Addable = requires(Left left, Right right) { left + right; };

// left OPERATOR right for the types that have it, against the same operation on fractions.
template <class Left, class Right>
void expectExactOperations(const Left& left, const Right& right, const Rational& exactLeft, const Rational& exactRight)
{
    Testing::expectTrue(left + right == exactLeft + exactRight, "a sum");
    Testing::expectTrue(left - right == exactLeft - exactRight, "a difference");
    Testing::expectTrue(left * right == exactLeft * exactRight, "a product");
    Testing::expectTrue((left == right) == (exactLeft == exactRight) && (left != right) == (exactLeft != exactRight), "an equality");
    Testing::expectTrue((left < right) == (exactLeft < exactRight) && (left <= right) == (exactLeft <= exactRight) && (left > right) == (exactLeft > exactRight) && (left >= right) == (exactLeft >= exactRight), "an order");
    using Result = Sum<Left, Right>;
    if constexpr (requires { left / right; }) {
        if (!exactRight.isZero()) {
            const auto quotient = left / right;
            if constexpr (std::is_same_v<Result, Integer>) {
                Testing::expectTrue(quotient == Integer(exactLeft / exactRight), "a quotient of integers");
            } else if constexpr (std::is_same_v<Result, Decimal>) {
                Testing::expectTrue(quotient == (exactLeft / exactRight).toDecimal(50), "a quotient of decimals");
            } else {
                Testing::expectTrue(quotient == exactLeft / exactRight, "a quotient");
            }
        }
    }
    if constexpr (requires { left % right; }) {
        if (!exactRight.isZero()) {
            Testing::expectTrue(left % right == exactLeft % exactRight, "a remainder");
        }
    }
    if constexpr (Assignable<Left, Right>) {
        Left assigned = left;
        assigned += right;
        Testing::expectTrue(assigned == exactLeft + exactRight, "a sum in place");
        assigned -= right;
        Testing::expectTrue(assigned == exactLeft, "a difference in place");
        assigned *= right;
        Testing::expectTrue(assigned == exactLeft * exactRight, "a product in place");
        assigned = right;
        Testing::expectTrue(assigned == exactRight, "an assignment");
    }
}

// Every type that holds the number.
template <class Action>
void withEveryType(const Rational& value, Action&& action)
{
    const std::optional<Decimal> decimal = value.toExactDecimal();
    if (value.isInteger()) {
        action(value.numerator());
        action(value.numerator().toInt64());
    }
    if (decimal) {
        action(*decimal);
        action(decimal->toDouble());
        action(static_cast<float>(decimal->toDouble()));
    }
    action(value);
    action(Real(value));
    action(Number(value));
    action(Giant(value));
}

}

TEST_CASE(mixedTypesMeetInTheOneThatHoldsBoth)
{
    static_assert(meetsIn<Integer, Integer, int, unsigned long long, char, Integer>);
    static_assert(meetsIn<Decimal, Integer, double, float, long double, Decimal, Fractional> && meetsIn<Decimal, Decimal, int, double, Decimal, Fractional> && meetsIn<Decimal, Fractional, int, double>);
    static_assert(meetsIn<Rational, Rational, int, double, float, Integer, Decimal, Fractional, Rational>);
    static_assert(meetsIn<Real, Real, int, double, float, Integer, Decimal, Fractional, Rational, Real>);
    static_assert(meetsIn<Giant, Giant, int, double, float, Integer, Decimal, Fractional, Rational, Giant>);
    static_assert(meetsIn<Number, Number, int, double, float, Integer, Decimal, Fractional, Rational, Real, Giant, Number>);
    static_assert(std::is_same_v<Sum<Fractional, Fractional>, Fractional>);
    static_assert(!Addable<Real, Giant>, "a Number holds either, but not their sum");

    static_assert(takesInPlace<Integer, int, Integer> && takesInPlace<Decimal, int, double, Integer, Decimal, Fractional> && takesInPlace<Rational, int, double, Integer, Decimal, Fractional, Rational>);
    static_assert(takesInPlace<Real, int, double, Integer, Decimal, Fractional, Rational, Real> && takesInPlace<Number, int, double, Integer, Decimal, Fractional, Rational, Real, Giant, Number>);
}

TEST_CASE(mixedTypesNeverLoseDigitsSilently)
{
    // A conversion that would lose something is written out: Integer(2.5).
    static_assert(refusesInPlace<Integer, double, float, Decimal, Fractional, Rational, Real, Giant, Number> && refusesInPlace<Fractional, int, double, Integer, Decimal, Rational>);
    static_assert(refusesInPlace<Decimal, Rational, Real, Giant, Number> && refusesInPlace<Rational, Real, Giant, Number> && refusesInPlace<Real, Giant, Number>);
    static_assert(!std::is_convertible_v<double, Integer> && !std::is_convertible_v<Decimal, Integer> && !std::is_convertible_v<Rational, Decimal> && !std::is_convertible_v<Real, Rational> && !std::is_convertible_v<Number, Rational> && !std::is_convertible_v<Integer, double>);
    static_assert(!std::is_convertible_v<Rational, Integer> && !std::is_convertible_v<Real, Integer> && !std::is_convertible_v<Giant, Integer> && !std::is_convertible_v<Number, Integer> && !std::is_convertible_v<Fractional, Integer>);
    // A Decimal of a third needs a number of digits: third.toDecimal(20).
    static_assert(!std::is_constructible_v<Decimal, Rational> && !std::is_constructible_v<Decimal, Real> && !std::is_constructible_v<Decimal, Number>);
    static_assert(std::is_constructible_v<Fractional, Decimal>);
}

TEST_CASE(mixedTypesAreCutToAnIntegerWhenAsked)
{
    Testing::expectEqual(Integer(2.5), Integer(2));
    Testing::expectEqual(Integer(Decimal("-2.5")), Integer(-2));
    Testing::expectEqual(Integer(Fractional(-0.5)), Integer(0));
    Testing::expectEqual(Integer(Rational(-7, 2)), Integer(-3));
    Testing::expectEqual(Integer(Rational("10^40") / 3), Integer(std::string(40, '3')));
    Testing::expectEqual(Integer(-Math::pi() * 1000), Integer(-3141));
    Testing::expectEqual(Integer(Math::sqrt(16)), Integer(4));
    Testing::expectEqual(Integer(Number(Rational(-7, 2))), Integer(-3));
    Testing::expectEqual(Integer(Number("sqrt(2) * 10^30")), Integer("1414213562373095048801688724209"));
    Testing::expectEqual(static_cast<Integer>(Number("10^100000")), Integer("10^100000"));
    Testing::expectEqual(Integer(Giant(Rational(-5, 2))), Integer(-2));
    // Digits that repeat or are zeros take no place.
    const Integer powerOfTen("1e1000000000000000");
    Testing::expectEqual(Integer(Number("10^(10^15)")), powerOfTen);
    Testing::expectEqual(Integer(Number("-10^(10^15) / 7")), -powerOfTen / 7);
    Testing::expectEqual(Integer(Number("1/2 - 10^(10^15) + 10^(-10^30)")), 1 - powerOfTen);
    Testing::expectThrows<std::length_error>([] { (void)Integer(Number("10^10^30 + 1/2")); }, "more digits than an Integer has");
    Testing::expectThrows<std::length_error>([] { (void)Integer(Number("10^(10^15) / 1234567891")); }, "more digits than memory holds");
}

TEST_CASE(mixedTypesGiveTheExactResult)
{
    std::mt19937_64 random(1);
    // Sixteenths and multiples of them are floats, doubles and decimals too.
    const auto randomValue = [&]() -> Rational {
        const std::int64_t numerator = static_cast<std::int64_t>(random() % 4001) - 2000;
        switch (random() % 3) {
        case 0:
            return Rational(numerator);
        case 1:
            return Rational(numerator, 16);
        default:
            return Rational(numerator, Integer(1 + random() % 60));
        }
    };
    for (int round = 0; round < 150; ++round) {
        const Rational left = randomValue();
        const Rational right = randomValue();
        withEveryType(left, [&](const auto& typedLeft) {
            withEveryType(right, [&](const auto& typedRight) {
                using Left = std::remove_cvref_t<decltype(typedLeft)>;
                using Right = std::remove_cvref_t<decltype(typedRight)>;
                if constexpr ((!std::is_arithmetic_v<Left> || !std::is_arithmetic_v<Right>) && Addable<Left, Right>) {
                    expectExactOperations(typedLeft, typedRight, left, right);
                }
            });
        });
    }
}

TEST_CASE(mixedFractionalsMeetInADecimal)
{
    const Fractional most("0.75");
    Testing::expectEqual(most + most, Fractional("0.5"));
    Testing::expectEqual(most + 0.75, Decimal("1.5"));
    Testing::expectEqual(1 + most, Decimal("1.75"));
    Testing::expectEqual(most * 4, Decimal(3));
    Testing::expectEqual(1 - most, Decimal("0.25"));
    Testing::expectTrue(most < 1 && most > 0 && most == 0.75 && most != 1 && 0.8 > most, "comparisons");
    Testing::expectTrue(Rational(most) == Rational(3, 4) && Real(most) == Rational(3, 4) && Number(most) == Number(0.75) && Giant(most) == Rational(3, 4), "conversions");
}

TEST_CASE(mixedDoublesCountForTheDecimalTheyPrint)
{
    Testing::expectTrue(Rational(0.1) == Rational(1, 10) && Real(0.1) == Rational(1, 10) && Number(0.1) == Rational(1, 10) && Giant(0.1) == Rational(1, 10) && Decimal(0.1) == Rational(1, 10), "0.1");
    Testing::expectTrue(Rational(0.1f) == Rational(1, 10) && Real(0.1f) == Rational(1, 10) && Number(0.1f) == Rational(1, 10) && Rational(0.1L) == Rational(1, 10), "0.1 as a float and as a long double");
    Testing::expectTrue(Rational(1, 10) + 0.2 == 0.3 && Real(0.1) + 0.2 == 0.3 && Number(0.1) + 0.2 == 0.3 && Integer(1) + 0.1 == 1.1, "0.1 + 0.2 is 0.3");
    Testing::expectEqual((Rational(1, 3) + 0.5).toString(), std::string("5/6"));
    Testing::expectEqual((Math::sqrt(Real(2)) * 0.5).toExactString(), std::string("sqrt(2)/2"));
    Testing::expectTrue(Rational(-0.0).isZero() && !Rational(-0.0).isNegative() && Number(-0.0) == 0, "-0.0");
    Testing::expectEqual(Rational(std::numeric_limits<double>::denorm_min()), Rational("5e-324"));
    Testing::expectEqual(Number(std::numeric_limits<double>::max()), Number("1.7976931348623157e308"));

    const double notNumbers[] = {std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()};
    for (const double value : notNumbers) {
        Testing::expectThrows<std::domain_error>([&] { (void)Rational(value); }, "a Rational");
        Testing::expectThrows<std::domain_error>([&] { (void)Real(value); }, "a Real");
        Testing::expectThrows<std::domain_error>([&] { (void)Number(value); }, "a Number");
        Testing::expectThrows<std::domain_error>([&] { (void)Giant(value); }, "a Giant");
        Testing::expectThrows<std::domain_error>([&] { (void)(Integer(1) + value); }, "a sum");
        Testing::expectThrows<std::domain_error>([&] { (void)(Rational(1) < value); }, "a comparison");
        Testing::expectThrows<std::domain_error>([&] { (void)Math::power(Integer(2), value); }, "a power");
        Number kept(7);
        Testing::expectThrows<std::domain_error>([&] { kept += value; }, "a sum in place");
        Testing::expectEqual(kept, Number(7));
    }
}

TEST_CASE(mixedTypesInTheStandardLibrary)
{
    static_assert(std::is_same_v<std::common_type_t<Integer, Decimal>, Decimal> && std::is_same_v<std::common_type_t<Integer, Rational, double>, Rational> && std::is_same_v<std::common_type_t<Rational, Number>, Number>);
    static_assert(std::three_way_comparable_with<Integer, Decimal> && std::totally_ordered_with<Rational, Decimal> && std::totally_ordered_with<Number, Real>);
    const std::vector<Number> numbers{1, 0.5, Integer(3), Decimal("0.1"), Rational(1, 3), Math::sqrt(Real(2)), Giant::powerOfTen(3)};
    Number total;
    for (const Number& number : numbers) {
        total += number;
    }
    Testing::expectEqual(total.toExactString(), std::string("15074/15 + sqrt(2)"));
}

namespace {

// Only Math has the functions: neither the types nor NewType give them another name.
#define EXPECT_NO_OTHER_NAME(FUNCTION) \
    static_assert(!requires(Type x) { FUNCTION(x); } && !requires(Type x) { FUNCTION(x, 50); } && !requires(Type x) { FUNCTION(x, x); } && !requires(Type x) { x.FUNCTION(); } && !requires(Type x) { Type::FUNCTION(x, x); }, #FUNCTION)

template <class Type>
void expectNoOtherNames()
{
    EXPECT_NO_OTHER_NAME(power);
    EXPECT_NO_OTHER_NAME(pow);
    EXPECT_NO_OTHER_NAME(sqrt);
    EXPECT_NO_OTHER_NAME(cbrt);
    EXPECT_NO_OTHER_NAME(root);
    EXPECT_NO_OTHER_NAME(exp);
    EXPECT_NO_OTHER_NAME(ln);
    EXPECT_NO_OTHER_NAME(log);
    EXPECT_NO_OTHER_NAME(sin);
    EXPECT_NO_OTHER_NAME(cos);
    EXPECT_NO_OTHER_NAME(tan);
    EXPECT_NO_OTHER_NAME(atan);
    EXPECT_NO_OTHER_NAME(tanh);
    EXPECT_NO_OTHER_NAME(abs);
    EXPECT_NO_OTHER_NAME(floor);
    EXPECT_NO_OTHER_NAME(ceil);
    EXPECT_NO_OTHER_NAME(trunc);
    EXPECT_NO_OTHER_NAME(round);
    EXPECT_NO_OTHER_NAME(gcd);
    EXPECT_NO_OTHER_NAME(lcm);
}

template <class Type, class Result>
void expectFunctions()
{
    const Real exact(0.5);
    const Type x(0.5);
    const Precision downToThousandths = Precision::decimalPlaces(3, RoundingMode::Floor);
    const auto digitsOf = [](const auto& number) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(number)>, Decimal>) {
            return number;
        } else {
            return number.toDecimal(Precision::significantDigits(50));
        }
    };
#define EXPECT_FUNCTION(FUNCTION)                                                                                                   \
    static_assert(std::is_same_v<decltype(Math::FUNCTION(x)), Result> && std::is_same_v<decltype(Math::FUNCTION(x, 50)), Decimal>); \
    Testing::expectEqual(digitsOf(Math::FUNCTION(x)), digitsOf(Math::FUNCTION(exact)));                                             \
    Testing::expectEqual(Math::FUNCTION(x, 50), digitsOf(Math::FUNCTION(exact)));                                                   \
    Testing::expectEqual(Math::FUNCTION(x, downToThousandths), Math::FUNCTION(exact).toDecimal(downToThousandths));
    EXPECT_FUNCTION(sqrt)
    EXPECT_FUNCTION(cbrt)
    EXPECT_FUNCTION(exp)
    EXPECT_FUNCTION(ln)
    EXPECT_FUNCTION(log10)
    EXPECT_FUNCTION(log2)
    EXPECT_FUNCTION(sin)
    EXPECT_FUNCTION(cos)
    EXPECT_FUNCTION(tan)
    EXPECT_FUNCTION(asin)
    EXPECT_FUNCTION(acos)
    EXPECT_FUNCTION(atan)
    EXPECT_FUNCTION(sinh)
    EXPECT_FUNCTION(cosh)
    EXPECT_FUNCTION(tanh)
#undef EXPECT_FUNCTION
    static_assert(std::is_same_v<decltype(Math::root(x, 5)), Result> && std::is_same_v<decltype(Math::log(x, 3)), Result>);
    Testing::expectTrue(Math::root(x, 1) == x && Math::log(x, 2) == -1, "a root and a logarithm");
    Testing::expectEqual(Math::root(x, 5, 50), digitsOf(Math::root(exact, 5)));
    Testing::expectEqual(Math::root(x, 5, downToThousandths), Math::root(exact, 5).toDecimal(downToThousandths));
    Testing::expectEqual(Math::log(x, 3, 50), digitsOf(Math::ln(exact) / Math::ln(3)));
    Testing::expectEqual(Math::log(x, 3, downToThousandths), Math::log(exact, 3).toDecimal(downToThousandths));
    Testing::expectEqual(Math::power(x, 0.25, 50), digitsOf(Math::root(exact, 4)));
}

}

TEST_CASE(mathIsTheOnlyNameOfTheFunctions)
{
    expectNoOtherNames<Integer>();
    expectNoOtherNames<Decimal>();
    expectNoOtherNames<Fractional>();
    expectNoOtherNames<Rational>();
    expectNoOtherNames<Real>();
    expectNoOtherNames<Giant>();
    expectNoOtherNames<Number>();
}

TEST_CASE(mathTakesEveryType)
{
    expectFunctions<double, Decimal>();
    expectFunctions<float, Decimal>();
    expectFunctions<Decimal, Decimal>();
    expectFunctions<Fractional, Decimal>();
    expectFunctions<Rational, Real>();
    expectFunctions<Real, Real>();
    expectFunctions<Giant, Number>();
    expectFunctions<Number, Number>();

    static_assert(std::is_same_v<decltype(Math::sqrt(8)), Real> && std::is_same_v<decltype(Math::sqrt(Integer(8))), Real> && std::is_same_v<decltype(Math::sqrt(8, 50)), Decimal> && std::is_same_v<decltype(Math::sqrt(Integer(8), 50)), Decimal>);
    Testing::expectEqual(Math::sqrt(8).toExactString(), std::string("2*sqrt(2)"));
    Testing::expectEqual(Math::sqrt(Integer(8)).toExactString(), std::string("2*sqrt(2)"));
    Testing::expectEqual(Math::sqrt(2, 20).toString(), std::string("1.4142135623730950488"));
    Testing::expectEqual(Math::sqrt(Giant::powerOfTen(Integer("10^20"))), Number("10^(10^20 / 2)"));
    Testing::expectEqual(Math::exp(1), Math::e());
    Testing::expectTrue(Math::log(8, 2) == 3 && Math::log(Integer(8), 0.5) == -3 && Math::log(Rational(1, 8), 2.0) == -3 && Math::log(Giant::powerOfTen(Integer("10^30")), 10) == Integer("10^30"), "logarithms in any base");
    static_assert(std::is_same_v<decltype(Math::log(8, 2)), Real> && std::is_same_v<decltype(Math::log(8, 0.5)), Decimal> && std::is_same_v<decltype(Math::log(Rational(8), 0.5)), Real> && std::is_same_v<decltype(Math::log(8, Number(2))), Number>);
}

TEST_CASE(mathConstantsAreExact)
{
    static_assert(std::is_same_v<decltype(Math::pi()), Real> && std::is_same_v<decltype(Math::pi(50)), Decimal> && std::is_same_v<decltype(Math::e(Precision::decimalPlaces(3))), Decimal>);
    Testing::expectEqual(Math::sin(Math::pi() / 6), Real(0.5));
    Testing::expectEqual(Math::ln(Math::e()), Real(1));
    Testing::expectEqual(Math::exp(Math::ln2()), Real(2));
    Testing::expectEqual(Math::exp(Math::ln10()), Real(10));
    Testing::expectEqual(Math::pi(30).toString(), std::string("3.14159265358979323846264338328"));
    Testing::expectEqual(Math::e(Precision::decimalPlaces(10, RoundingMode::Floor)).toString(), std::string("2.7182818284"));
    Testing::expectEqual(Math::ln2(20).toString(), std::string("0.69314718055994530942"));
    Testing::expectEqual(Math::ln10(20).toString(), std::string("2.302585092994045684"));
}

TEST_CASE(mathOnIntegersAndQuotients)
{
    Testing::expectTrue(Math::gcd(12, 18) == 6 && Math::gcd(Integer(12), 18u) == 6 && Math::gcd(-12, Integer(18)) == 6 && Math::gcd(0, -5) == 5, "gcd");
    Testing::expectTrue(Math::lcm(12, 18) == 36 && Math::lcm(Integer(-12), 18) == 36 && Math::lcm(0, 5) == 0, "lcm");
    Testing::expectEqual(Math::divide(Integer(2), Integer(3), Precision::significantDigits(5)), Decimal("0.66667"));
    Testing::expectEqual(Math::divide(2, 3, 5), Decimal("0.66667"));

    const auto expectAround = []<class Type>(const Type& value) {
        static_assert(std::is_same_v<decltype(Math::floor(value)), Type> && std::is_same_v<decltype(Math::ceil(value)), Type> && std::is_same_v<decltype(Math::trunc(value)), Type> && std::is_same_v<decltype(Math::round(value)), Type> && std::is_same_v<decltype(Math::abs(value)), Type>);
        if constexpr (requires { value / 100; }) {
            Testing::expectTrue(Math::round(value * 11) / 100 == -0.39, "a rounded number is divided as the others of its type");
        }
        Testing::expectTrue(Math::floor(value) == -4 && Math::ceil(value) == -3 && Math::trunc(value) == -3 && Math::round(value) == -4, "the integers around -3.5");
        Testing::expectTrue(Math::floor(-value) == 3 && Math::ceil(-value) == 4 && Math::trunc(-value) == 3 && Math::round(-value) == 4, "the integers around 3.5");
        Testing::expectTrue(Math::abs(value) == 3.5 && Math::abs(-value) == 3.5, "|-3.5|");
    };
    expectAround(Decimal(-3.5));
    expectAround(Rational(-3.5));
    expectAround(Real(-3.5));
    expectAround(Giant(-3.5));
    expectAround(Number(-3.5));
    Testing::expectTrue(Math::floor(Math::pi()) == 3 && Math::ceil(Math::pi()) == 4 && Math::round(-Math::e()) == -3 && Math::floor(-5) == -5 && Math::abs(-Math::pi()) == Math::pi(), "irrational numbers and integers");
    static_assert(std::is_same_v<decltype(Math::floor(3)), Integer> && std::is_same_v<decltype(Math::round(Integer(3))), Integer> && std::is_same_v<decltype(Math::ceil(3.5)), Decimal> && std::is_same_v<decltype(Math::trunc(Fractional(0.5))), Decimal>);
    static_assert(std::is_same_v<decltype(Math::abs(-5)), Integer> && std::is_same_v<decltype(Math::abs(Integer(-5))), Integer> && std::is_same_v<decltype(Math::abs(-0.5)), Decimal> && std::is_same_v<decltype(Math::abs(Fractional(-0.5))), Decimal>);
    Testing::expectTrue(Math::floor(-3.5) == -4 && Math::ceil(-3.5) == -3 && Math::trunc(-3.5) == -3 && Math::round(-3.5) == -4 && Math::ceil(Fractional(0.5)) == 1, "the integers around a double");
    Testing::expectTrue(Math::round(2.675 * 100) / 100 == 2.68 && Math::round(Math::sqrt(2) * 100) / 100 == 1.41, "round(x * 100) / 100");
    Testing::expectTrue(Math::abs(-5) == 5 && Math::abs(-0.5) == 0.5 && Math::abs(Fractional(-0.5)) == 0.5 && Math::abs(std::numeric_limits<std::int64_t>::min()) == Integer("2^63"), "absolute values");
}
