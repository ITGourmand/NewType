#include "NewType/DecimalExpression.hpp"

#include "NewType/Codec.hpp"
#include "NewType/Errors.hpp"
#include "NewType/Immortal.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/Rational.hpp"

#include <algorithm>
#include <limits>
#include <unordered_map>

namespace NewType::Expressions {

namespace {

using Arguments = std::span<const Decimal>;

constexpr std::size_t variadicArgumentCount = std::numeric_limits<std::size_t>::max();

struct Function {
    std::size_t minArgs;
    std::size_t maxArgs;
    Decimal (*apply)(Arguments args, std::int64_t digits);
};

// An argument that a function cannot take, found where its position is not known.
class WrongArgument : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

std::int64_t integerArgument(const Decimal& argument, const std::string& meaning)
{
    if (Math::trunc(argument) != argument) {
        throw WrongArgument(meaning + " an integer");
    }
    constexpr std::int64_t largestExponent = 18;
    if (!argument.isZero() && argument.leadingDigitExponent() >= largestExponent) {
        throw WrongArgument(meaning + " below 10^18");
    }
    return argument.toInt64();
}

// The quotient cut to `digits` digits.
Decimal decimalQuotient(const Decimal& dividend, const Decimal& divisor, std::int64_t digits)
{
    return Math::divide(dividend, divisor, Precision::significantDigits(digits, RoundingMode::TowardZero));
}

// Exact for an exponent that is a natural number, a quotient for a negative integer, rounded like the functions otherwise.
Decimal decimalPower(const Decimal& base, const Decimal& exponent, std::int64_t digits)
{
    constexpr std::int64_t mostDigitsOfAnExponent = 18;
    if (Math::trunc(exponent) != exponent || (!exponent.isZero() && exponent.leadingDigitExponent() >= mostDigitsOfAnExponent)) {
        return Math::power(base, exponent, digits);
    }
    if (!exponent.isNegative()) {
        return Math::power(base, exponent);
    }
    if (base.isZero()) {
        throw DivisionByZero("NewType: zero raised to a negative power");
    }
    return decimalQuotient(1, Math::power(base, -exponent), digits);
}

const std::unordered_map<std::string_view, Function>& functions()
{
    static const Internal::Immortal table(std::unordered_map<std::string_view, Function>{
        {"sqrt", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::sqrt(arguments[0], digits); }}},
        {"exp", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::exp(arguments[0], digits); }}},
        {"ln", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::ln(arguments[0], digits); }}},
        {"log", {1, 2, [](Arguments arguments, std::int64_t digits) { return arguments.size() == 1 ? Math::ln(arguments[0], digits) : Math::log(arguments[0], arguments[1], digits); }}},
        {"log10", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::log10(arguments[0], digits); }}},
        {"log2", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::log2(arguments[0], digits); }}},
        {"sin", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::sin(arguments[0], digits); }}},
        {"cos", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::cos(arguments[0], digits); }}},
        {"tan", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::tan(arguments[0], digits); }}},
        {"atan", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::atan(arguments[0], digits); }}},
        {"asin", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::asin(arguments[0], digits); }}},
        {"acos", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::acos(arguments[0], digits); }}},
        {"sinh", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::sinh(arguments[0], digits); }}},
        {"cosh", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::cosh(arguments[0], digits); }}},
        {"tanh", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::tanh(arguments[0], digits); }}},
        {"cbrt", {1, 1, [](Arguments arguments, std::int64_t digits) { return Math::cbrt(arguments[0], digits); }}},
        {"root", {2, 2, [](Arguments arguments, std::int64_t digits) {
                      const std::int64_t degree = integerArgument(arguments[1], "the degree of a root is");
                      if (degree <= 0) {
                          throw WrongArgument("the degree of a root is a positive integer");
                      }
                      return Math::root(arguments[0], static_cast<std::uint64_t>(degree), digits);
                  }}},
        {"abs", {1, 1, [](Arguments arguments, std::int64_t) { return Math::abs(arguments[0]); }}},
        {"floor", {1, 1, [](Arguments arguments, std::int64_t) { return Math::floor(arguments[0]); }}},
        {"ceil", {1, 1, [](Arguments arguments, std::int64_t) { return Math::ceil(arguments[0]); }}},
        {"trunc", {1, 1, [](Arguments arguments, std::int64_t) { return Math::trunc(arguments[0]); }}},
        {"round", {1, 2, [](Arguments arguments, std::int64_t) {
                       Decimal rounded = arguments[0];
                       return rounded.roundAt(arguments.size() == 1 ? 0 : -integerArgument(arguments[1], "the places of 'round' are"));
                   }}},
        {"sign", {1, 1, [](Arguments arguments, std::int64_t) { return Decimal(arguments[0].signum()); }}},
        {"pow", {2, 2, [](Arguments arguments, std::int64_t digits) { return decimalPower(arguments[0], arguments[1], digits); }}},
        {"min", {1, variadicArgumentCount, [](Arguments arguments, std::int64_t) { return *std::min_element(arguments.begin(), arguments.end()); }}},
        {"max", {1, variadicArgumentCount, [](Arguments arguments, std::int64_t) { return *std::max_element(arguments.begin(), arguments.end()); }}},
    });
    return *table;
}

std::string describeArity(const Function& f)
{
    if (f.maxArgs == variadicArgumentCount) {
        return "at least " + std::to_string(f.minArgs) + " argument(s)";
    }
    if (f.minArgs == f.maxArgs) {
        return std::to_string(f.minArgs) + " argument(s)";
    }
    return std::to_string(f.minArgs) + " to " + std::to_string(f.maxArgs) + " arguments";
}

}

DecimalTraits::DecimalTraits(std::int64_t digits)
    : digits_(digits)
{
    if (digits < 1) {
        throw std::invalid_argument("NewType: the precision must be at least 1 digit");
    }
}

Decimal DecimalTraits::parseNumber(std::string_view text, std::size_t position) const
{
    if (const std::optional<Internal::ShortDecimal> decimal = Internal::shortDecimalOf(text); decimal && decimal->fractionDigits == 0) {
        return decimal->digits;
    }
    try {
        if (text.ends_with(')')) {
            return Rational(text).toDecimal(Precision::significantDigits(digits_));
        }
        return Decimal(text);
    } catch (const std::out_of_range&) {
        throw ExpressionError("exponent out of range in '" + std::string(text) + "'", position);
    }
}

std::optional<Decimal> DecimalTraits::symbol(std::string_view name) const
{
    if (name == "pi") {
        return Math::pi(digits_);
    }
    if (name == "e" || name == "euler") {
        return Math::e(digits_);
    }
    if (name == "tau") {
        return Math::pi(digits_ + 2) * Decimal(2);
    }
    return std::nullopt;
}

Decimal DecimalTraits::unary(Op op, const Decimal& operand) const
{
    return op == Op::Negate ? -operand : operand;
}

Decimal DecimalTraits::binary(Op op, const Decimal& left, const Decimal& right) const
{
    switch (op) {
    case Op::Add:
        return left + right;
    case Op::Subtract:
        return left - right;
    case Op::Multiply:
        return left * right;
    case Op::Divide:
        return decimalQuotient(left, right, digits_);
    case Op::Modulo:
        return left % right;
    case Op::Power:
        return decimalPower(left, right, digits_);
    default:
        break;
    }
    throw std::logic_error("unexpected binary operator");
}

Decimal DecimalTraits::call(std::string_view name, std::span<const Decimal> args, std::size_t position) const
{
    const auto it = functions().find(name);
    if (it == functions().end()) {
        throw ExpressionError("unknown function '" + std::string(name) + "'", position);
    }
    const Function& f = it->second;
    if (args.size() < f.minArgs || (f.maxArgs != variadicArgumentCount && args.size() > f.maxArgs)) {
        throw ExpressionError("'" + std::string(name) + "' expects " + describeArity(f), position);
    }
    try {
        return f.apply(args, digits_);
    } catch (const WrongArgument& error) {
        throw ExpressionError(error.what(), position);
    }
}

bool DecimalTraits::hasFunction(std::string_view name) { return functions().contains(name); }

Decimal evaluateToDecimal(std::string_view expression, std::int64_t digits)
{
    DecimalTraits traits(digits);
    return evaluate(expression, traits);
}

}
