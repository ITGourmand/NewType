// NewType.hpp brings the types, their texts and the calculator. The functions have their own header, NewMath.hpp: without it,
// a program may give the name Math to something else.

#include "NewType/NewType.hpp"

#include "tools/Testing.hpp"

#include <format>
#include <string>

namespace Math {
constexpr int nameOfTheProgram = 42;
}

using namespace NewType;

TEST_CASE(newTypeLeavesTheNameMathFree)
{
    static_assert(Math::nameOfTheProgram == 42);
}

TEST_CASE(newTypeWorksWithoutNewMath)
{
    Testing::expectEqual((Integer("10^30") / 7 + Decimal("0.5")).toString(), std::string("142857142857142857142857142857.5"));
    Testing::expectEqual((1_rational / 3 + 0.5).toString(), std::string("5/6"));
    Testing::expectEqual(std::format("{:.3f} {}", Decimal("2.0005"), Real(Rational(1, 4))), std::string("2.000 0.25"));
    Testing::expectEqual(Number("sqrt(8) / 2").toExactString(), std::string("sqrt(2)"));
    Testing::expectEqual(Calculator().evaluateToText("2^10 - 1"), std::string("1023"));
    int steps = 0;
    for (const Decimal& step : range(Decimal(0), Decimal(1), Decimal(0.1))) {
        steps += step < 1 ? 1 : 0;
    }
    Testing::expectEqual(steps, 10);
}
