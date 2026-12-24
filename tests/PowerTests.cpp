// Math::power(base, exponent) for every pair of types: the type of the result, its value against repeated products and
// against the exact real numbers, the exponents at the ends of their types, and what cannot be raised.

#include "NewType/NewMath.hpp"

#include "tools/Testing.hpp"

#include <cstdint>
#include <limits>
#include <random>
#include <string>
#include <type_traits>

using namespace NewType;

namespace {

const std::string twoToTheTwoHundredth = "1606938044258990275541962092341162602522202993782792835301376";

template <class Expected, class Base, class Exponent>
constexpr bool powerIs = std::is_same_v<decltype(Math::power(std::declval<Base>(), std::declval<Exponent>())), Expected>;

template <class Expected, class Base, class... Exponents>
constexpr bool powersAre = (powerIs<Expected, Base, Exponents> && ...);

template <class NumberType>
NumberType productOf(const NumberType& factor, int count)
{
    NumberType product(1);
    for (int index = 0; index < count; ++index) {
        product *= factor;
    }
    return product;
}

}

TEST_CASE(powerHasTheTypeOfItsBase)
{
    static_assert(powersAre<Integer, Integer, int, unsigned long long, short, Integer> && powersAre<Integer, int, int, Integer> && powersAre<Integer, std::uint64_t, Integer>);
    static_assert(powersAre<Decimal, Decimal, int, Integer, Decimal, Fractional, double, float> && powersAre<Decimal, double, int, Integer, Decimal, double> && powersAre<Decimal, Fractional, int, Fractional>);
    static_assert(powersAre<Decimal, Integer, Decimal, Fractional, double, long double> && powersAre<Decimal, int, Decimal, Fractional, double>);
    static_assert(powersAre<Rational, Rational, int, long, Integer> && powersAre<Real, Rational, Rational, Decimal, Fractional, double>);
    static_assert(powersAre<Real, Integer, Rational, Real> && powersAre<Real, Decimal, Rational, Real> && powersAre<Real, int, Rational, Real> && powersAre<Real, double, Rational, Real>);
    static_assert(powersAre<Real, Real, int, double, Integer, Decimal, Fractional, Rational, Real>);
    static_assert(powersAre<Giant, Giant, int, Integer> && powersAre<Number, Giant, double, Decimal, Rational, Real, Giant, Number>);
    static_assert(powersAre<Number, Number, int, double, Integer, Decimal, Fractional, Rational, Real, Giant, Number>);
    static_assert(powersAre<Number, int, Giant, Number> && powersAre<Number, double, Number> && powersAre<Number, Integer, Giant, Number> && powersAre<Number, Decimal, Number> && powersAre<Number, Rational, Number> && powersAre<Number, Real, Giant, Number>);
    static_assert(std::is_same_v<decltype(Math::power(2, 200, 50)), Decimal> && std::is_same_v<decltype(Math::power(Rational(1, 3), Real(2), 50)), Decimal> && std::is_same_v<decltype(Math::power(Number(2), 0.5, Precision::decimalPlaces(3))), Decimal>);
}

TEST_CASE(powerKeepsEveryDigitInEveryType)
{
    const auto expectEveryDigit = [](const auto& power) { Testing::expectEqual(power.toString(), twoToTheTwoHundredth); };
    expectEveryDigit(Math::power(2, 200));
    expectEveryDigit(Math::power(2.0, 200));
    expectEveryDigit(Math::power(Integer(2), 200));
    expectEveryDigit(Math::power(Decimal(2), 200));
    expectEveryDigit(Math::power(Rational(2), 200));
    expectEveryDigit(Math::power(Real(2), 200));
    expectEveryDigit(Math::power(Giant(2), 200));
    expectEveryDigit(Math::power(Number(2), 200));
    expectEveryDigit(Math::power(Integer(2), Integer(200)));
    expectEveryDigit(Math::power(Decimal(2), Decimal(200)));
    expectEveryDigit(Math::power(Integer(2), Number(200)));
}

TEST_CASE(powerIsARepeatedProduct)
{
    std::mt19937_64 random(200);
    for (int round = 0; round < 300; ++round) {
        const int count = static_cast<int>(random() % 40);
        const Integer integer = Integer(static_cast<std::int64_t>(random())) / static_cast<std::int64_t>(1 + random() % 1'000'000'000);
        const Decimal decimal = Decimal(integer) * Decimal("1e-7");
        const Rational fraction(integer, Integer(1 + random() % 100'000));
        Testing::expectEqual(Math::power(integer, count), productOf(integer, count));
        Testing::expectEqual(Math::power(integer, Integer(count)), productOf(integer, count));
        Testing::expectEqual(Math::power(decimal, count), productOf(decimal, count));
        Testing::expectEqual(Math::power(decimal, Decimal(count)), productOf(decimal, count));
        Testing::expectEqual(Math::power(fraction, count), productOf(fraction, count));
        Testing::expectEqual(Math::power(Real(fraction), count), Real(productOf(fraction, count)));
        Testing::expectEqual(Math::power(Number(fraction), count), Number(productOf(fraction, count)));
        if (!integer.isZero()) {
            Testing::expectEqual(Math::power(fraction, -count), productOf(fraction, count).reciprocal());
            Testing::expectEqual(Math::power(decimal, -count), Math::divide(1, productOf(decimal, count), Precision::significantDigits(50)));
            Testing::expectEqual(Math::power(Number(fraction), -count), Number(productOf(fraction, count).reciprocal()));
        }
    }
    // A decimal keeps every digit of a natural power, as it does of a product.
    Testing::expectEqual(Math::power(Decimal("1.1"), 100).significantDigitCount(), std::uint64_t{105});
    Testing::expectEqual(Math::power(Decimal("1.05"), 30), productOf(Decimal("1.05"), 30));
    Testing::expectEqual(Math::power(0.1, 3), Decimal("0.001"));
    Testing::expectEqual(Math::power(Fractional(0.5), 3), Decimal("0.125"));
}

TEST_CASE(powerThatIsIrrational)
{
    const std::string rootOfTwo = "1.4142135623730950488016887242096980785696718753769";
    Testing::expectEqual(Math::power(Integer(2), 0.5).toString(), rootOfTwo);
    Testing::expectEqual(Math::power(2, 0.5).toString(), rootOfTwo);
    Testing::expectEqual(Math::power(Decimal(2), Decimal("0.5"), 10).toString(), std::string("1.414213562"));
    Testing::expectEqual(Math::power(Integer(2), Rational(1, 2)).toExactString(), std::string("sqrt(2)"));
    Testing::expectEqual(Math::power(Rational(8, 27), 1.0 / 3).toString().substr(0, 12), std::string("0.6666666666"));
    Testing::expectEqual(Math::power(Rational(8, 27), Rational(2, 3)), Real(Rational(4, 9)));
    Testing::expectEqual(Math::power(Integer(2), Math::pi()).toExactString(), std::string("exp(pi*ln(2))"));
    Testing::expectEqual(Math::power(Giant(4), 0.5), Number(2));
    Testing::expectEqual(Math::power(Decimal(3), -1).toString(), "0." + std::string(50, '3'));
    Testing::expectEqual(Math::power(Decimal(3), -1, 5).toString(), std::string("0.33333"));
}

TEST_CASE(powerWithDigitsIsRoundedOnce)
{
    std::mt19937_64 random(50);
    const RoundingMode modes[] = {RoundingMode::HalfEven, RoundingMode::HalfAwayFromZero, RoundingMode::HalfTowardZero, RoundingMode::TowardZero, RoundingMode::AwayFromZero, RoundingMode::Floor, RoundingMode::Ceiling};
    for (int round = 0; round < 200; ++round) {
        const Decimal base = Decimal(1 + random() % 100'000) * Decimal("0.001");
        const Decimal exponent = Decimal(static_cast<std::int64_t>(random() % 4'000) - 2'000) * Decimal("0.05");
        const RoundingMode mode = modes[round % std::size(modes)];
        const std::int64_t digits = 1 + static_cast<std::int64_t>(random() % 60);
        const Precision precision = Precision::significantDigits(digits, mode);
        const Real exact = Math::power(Real(base), exponent);
        Testing::expectEqual(Math::power(base, exponent, precision), exact.toDecimal(precision));
        Testing::expectEqual(Math::power(Rational(base), exponent, precision), exact.toDecimal(precision));
        Testing::expectEqual(Math::power(Real(base), exponent, precision), exact.toDecimal(precision));
        Testing::expectEqual(Math::power(Number(base), exponent, precision), exact.toDecimal(precision));
        Testing::expectEqual(Math::power(base, exponent, digits), exact.toDecimal(Precision::significantDigits(digits)));
        Testing::expectEqual(Math::power(Rational(base), exponent, digits), exact.toDecimal(Precision::significantDigits(digits)));
    }
    Testing::expectEqual(Math::power(Integer(2), 200, 10), Decimal("1.606938044e60"));
    Testing::expectEqual(Math::power(Decimal("1.0000001"), 1'000'000'000, 30), Decimal("26881037012649238105056003014800000000000000"));
    Testing::expectThrows<std::invalid_argument>([] { (void)Math::power(2, 3, 0); }, "a power to 0 digits");
}

TEST_CASE(powerWithExponentsBeyondTheirTypes)
{
    const Integer huge("10^30");
    constexpr std::int64_t lowest = std::numeric_limits<std::int64_t>::min();
    constexpr std::uint64_t largest = std::numeric_limits<std::uint64_t>::max();
    for (const Integer& exponent : {Integer(largest), Integer(lowest) + 1, huge + 1, -huge - 1, Integer(-7)}) {
        Testing::expectEqual(Math::power(Integer(-1), exponent), Integer(-1));
        Testing::expectEqual(Math::power(Integer(-1), exponent + 1), Integer(1));
        Testing::expectEqual(Math::power(Integer(1), exponent), Integer(1));
        Testing::expectEqual(Math::power(Rational(-1), exponent), Rational(-1));
        Testing::expectEqual(Math::power(Decimal(-1), exponent), Decimal(-1));
        Testing::expectEqual(Math::power(Real(-1), exponent), Real(-1));
        Testing::expectEqual(Math::power(Number(-1), exponent), Number(-1));
        Testing::expectEqual(Math::power(Giant(-1), exponent), Giant(-1));
        Testing::expectEqual(Math::power(Real(1), exponent), Real(1));
        if (!exponent.isNegative()) {
            Testing::expectTrue(Math::power(Integer(0), exponent).isZero() && Math::power(Decimal(0), exponent).isZero() && Math::power(Rational(0), exponent).isZero() && Math::power(Real(0), exponent).isZero() && Math::power(Number(0), exponent).isZero() && Math::power(Giant(0), exponent).isZero(), "a power of zero");
        }
        Testing::expectThrows<std::length_error>([&] { (void)Math::power(Rational(2, 3), exponent * huge); }, "a fraction to a huge power");
    }
    Testing::expectEqual(Math::power(Integer(-1), lowest), Integer(1));
    Testing::expectEqual(Math::power(Rational(-1), lowest), Rational(1));
    Testing::expectEqual(Math::power(Integer(-1), largest), Integer(-1));
    Testing::expectEqual(Math::power(Integer(0), 0), Integer(1));
    Testing::expectTrue(Math::power(Decimal(0), 0) == 1 && Math::power(Rational(0), 0) == 1 && Math::power(Real(0), 0) == 1 && Math::power(Number(0), 0) == 1 && Math::power(Giant(0), 0) == Giant(1), "0^0 is 1");
    Testing::expectThrows<std::length_error>([&] { (void)Math::power(Integer(2), huge); }, "2^(10^30)");
    Testing::expectThrows<std::length_error>([&] { (void)Math::power(Decimal("1.5"), huge); }, "1.5^(10^30)");
    Testing::expectThrows<std::length_error>([&] { (void)Math::power(Rational(1, 3), -huge); }, "3^(10^30)");
    Testing::expectThrows<std::overflow_error>([&] { (void)Math::power(Integer(10), huge); }, "10^(10^30) in an Integer");
    Testing::expectTrue(Math::power(Giant(10), huge) == Giant::powerOfTen(huge) && Math::power(Number(10), huge) == Number("10^10^30"), "10^(10^30)");
}

TEST_CASE(powerThatDoesNotExist)
{
    Testing::expectThrows<std::domain_error>([] { (void)Math::power(Integer(2), -1); }, "2^-1 in an Integer");
    Testing::expectThrows<std::domain_error>([] { (void)Math::power(2, -1); }, "2^-1 of two int");
    Testing::expectThrows<std::domain_error>([] { (void)Math::power(Integer(-3), std::numeric_limits<std::int64_t>::min()); }, "(-3)^(-2^63) in an Integer");
    Testing::expectTrue(Math::power(2.0, -1) == Decimal("0.5") && Math::power(Rational(2), -1) == Rational(1, 2) && Math::power(Number(2), -1) == Number(0.5), "2^-1 in the types that hold it");
    Testing::expectThrows<DivisionByZero>([] { (void)Math::power(Integer(0), -1); }, "0^-1 in an Integer");
    Testing::expectThrows<DivisionByZero>([] { (void)Math::power(Decimal(0), -1); }, "0^-1 in a Decimal");
    Testing::expectThrows<DivisionByZero>([] { (void)Math::power(Decimal(0), -0.5); }, "0^-0.5 in a Decimal");
    Testing::expectThrows<DivisionByZero>([] { (void)Math::power(Rational(0), -1); }, "0^-1 in a Rational");
    Testing::expectThrows<DivisionByZero>([] { (void)Math::power(Real(0), -1); }, "0^-1 in a Real");
    Testing::expectThrows<DivisionByZero>([] { (void)Math::power(Giant(0), -1); }, "0^-1 in a Giant");
    Testing::expectThrows<DivisionByZero>([] { (void)Math::power(Number(0), -1); }, "0^-1 in a Number");
    Testing::expectThrows<std::domain_error>([] { (void)Math::power(Integer(-2), 0.5); }, "the root of -2 in a Decimal");
    Testing::expectThrows<std::domain_error>([] { (void)Math::power(Integer(-2), Rational(1, 2)); }, "the root of -2 in a Real");
    // The message says what to write instead.
    try {
        (void)Math::power(Integer(2), -1);
    } catch (const std::domain_error& error) {
        Testing::expectTrue(std::string(error.what()).contains("Math::power(Rational(2), -1)"), error.what());
    }
}
