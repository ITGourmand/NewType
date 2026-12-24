#include "NewType/Limits.hpp"
#include "NewType/Literals.hpp"
#include "NewType/NewMath.hpp"

#include "tools/Testing.hpp"

#include <limits>
#include <string>
#include <type_traits>

using namespace NewType;

TEST_CASE(literalsAreExactNumbersOfAnyLength)
{
    Testing::expectEqual((10'000'000'000'000'000'000_integer).toString(), std::string("10000000000000000000"));
    Testing::expectEqual((123456789012345678901234567890123456789012345678901234567890_integer).toString(), std::string("123456789012345678901234567890123456789012345678901234567890"));
    Testing::expectEqual((1e19_integer).toString(), std::string("10000000000000000000"));
    Testing::expectEqual((0xFFFF'FFFF'FFFF'FFFF'FFFF_integer).toString(), std::string("1208925819614629174706175"));
    Testing::expectEqual((0_integer).toString(), std::string("0"));
    Testing::expectEqual((0.1_decimal + 0.2_decimal).toString(), std::string("0.3"));
    Testing::expectEqual((1.000'000'000'000'000'000'000'001_decimal).toString(), std::string("1.000000000000000000000001"));
    Testing::expectEqual((-2.5e-3_decimal).toString(), std::string("-0.0025"));
    Testing::expectEqual((1_rational / 3).toString(), std::string("1/3"));
    Testing::expectEqual((0.25_rational).toString(), std::string("1/4"));
    Testing::expectEqual((1e999999999999_number).toExactString(), std::string("10^999999999999"));
    Testing::expectTrue(Math::sqrt(2_number) * Math::sqrt(2_number) == 2, "sqrt(2)^2");
    static_assert(std::is_same_v<decltype(1_integer + 1), Integer>);
}

TEST_CASE(aLiteralInALoopIsReadOnce)
{
    Decimal total;
    const Decimal* first = nullptr;
    bool isAlwaysTheSame = true;
    for (int step = 0; step < 1'000'000; ++step) {
        const Decimal& tenth = 0.1_decimal;
        isAlwaysTheSame = isAlwaysTheSame && (first == nullptr || first == &tenth);
        first = &tenth;
        total += tenth;
    }
    Testing::expectTrue(isAlwaysTheSame && total == 100'000, "a million times 0.1");
    int steps = 0;
    for (Integer index = 9'999'999'999'999'999'995_integer; index < 10'000'000'000'000'000'000_integer; ++index) {
        ++steps;
    }
    Testing::expectEqual(steps, 5);
}

TEST_CASE(genericCodeKnowsThatTheNumbersAreExact)
{
    static_assert(std::numeric_limits<Integer>::is_specialized && std::numeric_limits<Integer>::is_integer && std::numeric_limits<Integer>::is_exact);
    static_assert(!std::numeric_limits<Decimal>::is_integer && std::numeric_limits<Decimal>::is_signed && !std::numeric_limits<Decimal>::is_bounded);
    static_assert(std::numeric_limits<Rational>::is_exact && std::numeric_limits<Real>::is_exact && std::numeric_limits<Giant>::is_exact);
    static_assert(!std::numeric_limits<Number>::has_infinity && std::numeric_limits<Number>::radix == 10);
    static_assert(std::numeric_limits<const Number>::is_specialized);
    Testing::expectTrue(std::numeric_limits<Decimal>::epsilon() == 0 && std::numeric_limits<Number>::round_error() == 0, "nothing is rounded");
}
