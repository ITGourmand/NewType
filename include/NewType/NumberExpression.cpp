#include "NewType/NumberExpression.hpp"

#include "NewType/Codec.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/RecentTexts.hpp"

#include <algorithm>
#include <array>
#include <vector>

namespace NewType::Expressions {

namespace {

void requireArgumentCount(std::string_view functionName, std::size_t actual, std::size_t minimum, std::size_t maximum,
    const char* expectedDescription, std::size_t position)
{
    if (actual < minimum || actual > maximum) {
        throw ExpressionError("'" + std::string(functionName) + "' expects " + expectedDescription, position);
    }
}

std::uint64_t degreeOf(const Number& degree, std::size_t position)
{
    if (!degree.isRational() || !degree.rational().isInteger() || degree.rational().signum() <= 0) {
        throw ExpressionError("the degree of a root is a positive integer", position);
    }
    try {
        return degree.rational().numerator().toUint64();
    } catch (const std::out_of_range&) {
        throw ExpressionError("the degree of a root is too large", position);
    }
}

// x rounded to a number of places, half away from zero as the usual calculators do.
Number roundedToPlaces(const Number& value, const Number& places, std::size_t position)
{
    if (!places.isRational() || !places.rational().isInteger()) {
        throw ExpressionError("the places of 'round' are an integer", position);
    }
    const Integer placeCount = places.rational().numerator();
    constexpr std::int64_t largestExponent = 18;
    if (!placeCount.isZero() && placeCount.leadingDigitExponent() >= largestExponent) {
        throw ExpressionError("the places of 'round' are below 10^18", position);
    }
    return value.rounded(Precision::decimalPlaces(placeCount.toInt64(), RoundingMode::HalfAwayFromZero));
}

using NumberFunction = Number (*)(const Number&);

struct NamedFunction {
    std::string_view name;
    NumberFunction function;
};

constexpr std::array<NamedFunction, 20> functionsOfOneNumber{{
    {"abs", [](const Number& value) { return Math::abs(value); }},
    {"sign", [](const Number& value) { return Number(value.signum()); }},
    {"floor", [](const Number& value) { return Math::floor(value); }},
    {"ceil", [](const Number& value) { return Math::ceil(value); }},
    {"trunc", [](const Number& value) { return Math::trunc(value); }},
    {"sqrt", [](const Number& value) { return Math::sqrt(value); }},
    {"cbrt", [](const Number& value) { return Math::cbrt(value); }},
    {"exp", [](const Number& value) { return Math::exp(value); }},
    {"ln", [](const Number& value) { return Math::ln(value); }},
    {"log10", [](const Number& value) { return Math::log10(value); }},
    {"log2", [](const Number& value) { return Math::log2(value); }},
    {"sin", [](const Number& value) { return Math::sin(value); }},
    {"cos", [](const Number& value) { return Math::cos(value); }},
    {"tan", [](const Number& value) { return Math::tan(value); }},
    {"asin", [](const Number& value) { return Math::asin(value); }},
    {"acos", [](const Number& value) { return Math::acos(value); }},
    {"atan", [](const Number& value) { return Math::atan(value); }},
    {"sinh", [](const Number& value) { return Math::sinh(value); }},
    {"cosh", [](const Number& value) { return Math::cosh(value); }},
    {"tanh", [](const Number& value) { return Math::tanh(value); }},
}};

const NamedFunction* functionOfOneNumber(std::string_view name)
{
    const auto position = std::find_if(functionsOfOneNumber.begin(), functionsOfOneNumber.end(), [&](const NamedFunction& named) { return named.name == name; });
    return position != functionsOfOneNumber.end() ? &*position : nullptr;
}

}

Number NumberTraits::parseNumber(std::string_view text, std::size_t position) const
{
    if (const std::optional<Internal::ShortDecimal> decimal = Internal::shortDecimalOf(text); decimal && decimal->fractionDigits == 0) {
        return decimal->digits;
    }
    try {
        return Number::fromDecimalLiteral(text);
    } catch (const std::out_of_range&) {
        throw ExpressionError("exponent out of range in '" + std::string(text) + "'", position);
    }
}

std::optional<Number> NumberTraits::symbol(std::string_view name) const
{
    if (name == "pi") {
        return Math::pi();
    }
    if (name == "e" || name == "euler") {
        return Math::e();
    }
    if (name == "tau") {
        return Math::pi() * 2;
    }
    return std::nullopt;
}

Number NumberTraits::unary(Op op, const Number& operand) const
{
    return op == Op::Negate ? -operand : operand;
}

Number NumberTraits::binary(Op op, const Number& left, const Number& right) const
{
    switch (op) {
    case Op::Add:
        return Number::add(left, right);
    case Op::Subtract:
        return Number::subtract(left, right);
    case Op::Multiply:
        return Number::multiply(left, right);
    case Op::Divide:
        return Number::divide(left, right);
    case Op::Modulo:
        return Number::remainder(left, right);
    case Op::Power:
        return Math::power(left, right);
    default:
        break;
    }
    throw std::logic_error("unexpected binary operator");
}

Number NumberTraits::call(std::string_view name, std::span<const Number> arguments, std::size_t position) const
{
    if (name == "min" || name == "max") {
        if (arguments.empty()) {
            throw ExpressionError("'" + std::string(name) + "' expects at least 1 argument", position);
        }
        Number best = arguments[0];
        for (const Number& candidate : arguments.subspan(1)) {
            const int order = Number::compare(candidate, best);
            if (name == "min" ? order < 0 : order > 0) {
                best = candidate;
            }
        }
        return best;
    }
    if (name == "pow") {
        requireArgumentCount(name, arguments.size(), 2, 2, "2 arguments", position);
        return Math::power(arguments[0], arguments[1]);
    }
    if (name == "root") {
        requireArgumentCount(name, arguments.size(), 2, 2, "2 arguments: root(x, degree)", position);
        return Math::root(arguments[0], degreeOf(arguments[1], position));
    }
    if (name == "round") {
        requireArgumentCount(name, arguments.size(), 1, 2, "1 to 2 arguments", position);
        return arguments.size() == 1 ? Math::round(arguments[0]) : roundedToPlaces(arguments[0], arguments[1], position);
    }
    if (name == "log") {
        requireArgumentCount(name, arguments.size(), 1, 2, "1 to 2 arguments", position);
        return arguments.size() == 1 ? Math::ln(arguments[0]) : Math::log(arguments[0], arguments[1]);
    }

    const NamedFunction* const named = functionOfOneNumber(name);
    if (named == nullptr) {
        throw ExpressionError("unknown function '" + std::string(name) + "'", position);
    }
    requireArgumentCount(name, arguments.size(), 1, 1, "1 argument", position);
    return named->function(arguments[0]);
}

bool NumberTraits::hasFunction(std::string_view name)
{
    static constexpr std::array<std::string_view, 6> otherNames{"min", "max", "pow", "root", "round", "log"};
    return functionOfOneNumber(name) != nullptr || std::find(otherNames.begin(), otherNames.end(), name) != otherNames.end();
}

Number evaluateToNumber(std::string_view expression)
{
    NumberTraits traits;
    return evaluate(expression, traits);
}

}

namespace NewType {

Number::Number(std::string_view expression)
{
    using RecentNumbers = Internal::RecentTexts<Number>;
    if (std::optional<Internal::ExactFraction> known = RecentNumbers::fractionOf(expression)) {
        representation_ = Rational::fromInternalFraction(std::move(*known));
        return;
    }
    *this = Expressions::evaluateToNumber(expression);
    if (isRational()) {
        RecentNumbers::keep(expression, rational().internalFraction());
    }
}

}
