#include "NewType/Calculator.hpp"
#include "NewType/Errors.hpp"
#include "NewType/MemoryBudget.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/Number.hpp"
#include "NewType/Preview.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <emscripten/bind.h>
#include <emscripten/val.h>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using emscripten::val;
using NewType::Calculator;
using NewType::Integer;
using NewType::Number;
using NewType::Precision;
using NewType::RoundingMode;

namespace {

constexpr std::uint64_t defaultMaximumCharacters = 1'000'000;
constexpr double largestSafeInteger = 9007199254740991.0;

// Turns the C++ errors into JavaScript ones: SyntaxError for an expression, TypeError for a value that is not a
// number, RangeError for a division by zero, a domain, a size or an invalid setting, Error otherwise.
struct NotANumber : std::exception {
    [[nodiscard]] const char* what() const noexcept override { return "a number, a bigint, a string or a Number is expected"; }
};

template <class Action>
auto runOrThrowJavaScriptError(Action&& action) -> decltype(action())
{
    const char* errorConstructor = "Error";
    std::string errorMessage;
    try {
        return action();
    } catch (const NewType::Expressions::ExpressionError& error) {
        errorConstructor = "SyntaxError";
        errorMessage = error.what();
    } catch (const NotANumber& error) {
        errorConstructor = "TypeError";
        errorMessage = error.what();
    } catch (const std::logic_error& error) {
        errorConstructor = "RangeError";
        errorMessage = error.what();
    } catch (const NewType::Undecidable& error) {
        errorConstructor = "RangeError";
        errorMessage = error.what();
    } catch (const std::overflow_error& error) {
        errorConstructor = "RangeError";
        errorMessage = error.what();
    } catch (const std::exception& error) {
        errorMessage = error.what();
    }
    val::global(errorConstructor).new_(errorMessage).throw_();
}

// ─── Numbers ─────────────────────────────────────────────────────────────────

// The number of a JavaScript number (as it is written: 0.1 is 1/10), of a bigint, of the text of an expression or of
// a Number.
Number numberOf(const val& value)
{
    const std::string type = value.typeOf().as<std::string>();
    if (type == "number") {
        const double number = value.as<double>();
        if (!std::isfinite(number)) {
            throw std::out_of_range("the number is not finite");
        }
        return NewType::Decimal(number);
    }
    if (type == "bigint") {
        return Integer(value.call<std::string>("toString"));
    }
    if (type == "string") {
        return Number(value.as<std::string>());
    }
    if (type == "object" && !value.isNull() && value.instanceof (val::module_property("Number"))) {
        return value.as<Number>();
    }
    throw NotANumber();
}

// JavaScript lets go of the numbers it holds this way by itself: delete() only makes it happen sooner.
using SharedNumber = std::shared_ptr<Number>;

template <class Computation>
SharedNumber sharedResultOf(Computation&& computation)
{
    return runOrThrowJavaScriptError([&] { return std::make_shared<Number>(computation()); });
}

SharedNumber createNumber(const val& value)
{
    return sharedResultOf([&] { return numberOf(value); });
}

template <Number (*operation)(const Number&, const Number&)>
SharedNumber operationWith(const Number& self, const val& other)
{
    return sharedResultOf([&] { return operation(self, numberOf(other)); });
}

Number oppositeOf(const Number& number) { return -number; }
Number absoluteValueOf(const Number& number) { return NewType::Math::abs(number); }

int compareWith(const Number& self, const val& other)
{
    return runOrThrowJavaScriptError([&] { return Number::compare(self, numberOf(other)); });
}

bool equalsWith(const Number& self, const val& other) { return compareWith(self, other) == 0; }

RoundingMode roundingModeOf(const std::string& name)
{
    static constexpr std::pair<std::string_view, RoundingMode> modes[] = {
        {"half-even", RoundingMode::HalfEven},
        {"half-away-from-zero", RoundingMode::HalfAwayFromZero},
        {"half-toward-zero", RoundingMode::HalfTowardZero},
        {"toward-zero", RoundingMode::TowardZero},
        {"away-from-zero", RoundingMode::AwayFromZero},
        {"floor", RoundingMode::Floor},
        {"ceiling", RoundingMode::Ceiling},
    };
    for (const auto& [modeName, mode] : modes) {
        if (modeName == name) {
            return mode;
        }
    }
    throw std::invalid_argument("unknown rounding '" + name + "': half-even, half-away-from-zero, half-toward-zero, toward-zero, away-from-zero, floor or ceiling");
}

std::optional<std::int64_t> wholeOption(const val& options, const char* name)
{
    const val value = options[name];
    if (value.isUndefined()) {
        return std::nullopt;
    }
    if (!value.isNumber() || value.as<double>() != std::floor(value.as<double>()) || std::fabs(value.as<double>()) > largestSafeInteger) {
        throw std::invalid_argument(std::string(name) + " must be a whole number");
    }
    return static_cast<std::int64_t>(value.as<double>());
}

// { digits: 10 } or { places: 2 }, with an optional rounding: "floor".
Precision precisionOf(const val& options)
{
    if (options.typeOf().as<std::string>() != "object" || options.isNull()) {
        throw std::invalid_argument("{ digits } or { places } is expected");
    }
    const std::optional<std::int64_t> digits = wholeOption(options, "digits");
    const std::optional<std::int64_t> places = wholeOption(options, "places");
    if (digits.has_value() == places.has_value()) {
        throw std::invalid_argument("one of digits and places is expected");
    }
    const val rounding = options["rounding"];
    const RoundingMode mode = rounding.isUndefined() ? RoundingMode::HalfEven : roundingModeOf(rounding.as<std::string>());
    return digits ? Precision::significantDigits(*digits, mode) : Precision::decimalPlaces(*places, mode);
}

// Reading the options may run a function of JavaScript, which may delete the number: these functions keep one of
// their own.
SharedNumber roundedNumber(const Number& number, const val& options)
{
    return sharedResultOf([&, kept = number] { return kept.rounded(precisionOf(options)); });
}

// The decimal text rounded as the options say.
std::string roundedTextOf(const Number& number, const val& options)
{
    return runOrThrowJavaScriptError([&, kept = number] {
        const Precision precision = precisionOf(options);
        const Number rounded = kept.rounded(precision);
        if (!rounded.isRational()) {
            return rounded.toExactString();
        }
        const std::string text = rounded.toDecimal(precision).toString();
        // Exactly the places asked for: "2.50".
        return precision.kind() == Precision::Kind::DecimalPlaces ? NewType::Internal::withPlaces(text, precision.count()) : text;
    });
}

val bigIntOf(const Number& number)
{
    return runOrThrowJavaScriptError([&] {
        const Number whole = NewType::Math::trunc(number);
        if (!whole.isRational()) {
            throw std::length_error("the integer has too many digits to be stored");
        }
        return val::global("BigInt")(whole.rational().numerator().toString());
    });
}

bool isIntegerNumber(const Number& number) { return number.isRational() ? number.rational().isInteger() : number.isGiant() && number.giant().isInteger(); }

template <Number (*operation)(const Number&)>
SharedNumber unaryResult(const Number& number)
{
    return sharedResultOf([&] { return operation(number); });
}

template <RoundingMode mode>
SharedNumber roundedToInteger(const Number& number)
{
    return sharedResultOf([&] { return number.rounded(mode); });
}

// A number of characters or of digits, which embind would take modulo 2^32.
std::int64_t requireWhole(double count, double largest)
{
    if (!(count >= 0 && count <= largest) || count != std::floor(count)) {
        throw std::invalid_argument("a whole number between 0 and " + std::to_string(static_cast<std::int64_t>(largest)) + " is expected");
    }
    return static_cast<std::int64_t>(count);
}

std::size_t requireCount(double count)
{
    constexpr double largestCount = 1e9;
    return static_cast<std::size_t>(requireWhole(count, largestCount));
}

std::string previewWith(const Number& number, double edgeDigits)
{
    return runOrThrowJavaScriptError([&] { return number.preview(requireCount(edgeDigits)); });
}
std::string previewOf(const Number& number) { return previewWith(number, 20); }

SharedNumber called(std::string_view function, const std::vector<val>& arguments)
{
    return sharedResultOf([&] {
        std::vector<Number> numbers;
        numbers.reserve(arguments.size());
        for (const val& argument : arguments) {
            numbers.push_back(numberOf(argument));
        }
        try {
            return NewType::Expressions::NumberTraits().call(function, numbers, 0);
        } catch (const NewType::Expressions::ExpressionError& error) {
            // There is no expression here, where the error would have a position.
            throw std::invalid_argument(error.reason());
        }
    });
}

template <std::size_t length>
struct FunctionName {
    char text[length];
    consteval FunctionName(const char (&name)[length]) { std::copy_n(name, length, text); } // NOLINT: implicit on purpose
};

template <FunctionName name>
SharedNumber functionOf(const val& argument)
{
    return called(name.text, {argument});
}
template <FunctionName name>
SharedNumber functionOfTwo(const val& first, const val& second)
{
    return called(name.text, {first, second});
}

template <FunctionName... names>
void bindFunctions()
{
    (emscripten::function(names.text, &functionOf<names>), ...);
}

// The decimal text of a number, read as far as wanted.
class DigitStream {
public:
    explicit DigitStream(const Number& number)
        : reader_(number.openDigitStream())
    {
    }

    [[nodiscard]] std::string read(double count)
    {
        return runOrThrowJavaScriptError([&] { return reader_.read(requireCount(count)); });
    }

private:
    NewType::Internal::TextStreamReader reader_;
};

std::shared_ptr<DigitStream> digitStreamOf(const Number& number)
{
    return runOrThrowJavaScriptError([&] { return std::make_shared<DigitStream>(number); });
}

// ─── The calculator ──────────────────────────────────────────────────────────

NewType::CalculatorSettings defaultSettings()
{
    NewType::CalculatorSettings settings;
    settings.maximumCharacters = defaultMaximumCharacters;
    return settings;
}

std::shared_ptr<Calculator> createCalculator() { return std::make_shared<Calculator>(defaultSettings()); }

std::string evaluateWith(Calculator& calculator, const std::string& statements)
{
    return runOrThrowJavaScriptError([&] { return calculator.evaluateToText(statements); });
}

std::string evaluateInNewCalculator(const std::string& statements)
{
    Calculator calculator(defaultSettings());
    return evaluateWith(calculator, statements);
}

val valueOrUndefined(const std::optional<std::variant<Number, bool>>& value)
{
    if (!value) {
        return val::undefined();
    }
    if (const bool* condition = std::get_if<bool>(&*value)) {
        return val(*condition);
    }
    return val(std::make_shared<Number>(std::get<Number>(*value)));
}

val computeWith(Calculator& calculator, const std::string& statements)
{
    return runOrThrowJavaScriptError([&] { return valueOrUndefined(calculator.compute(statements)); });
}

val valueOfName(const Calculator& calculator, const std::string& name)
{
    return runOrThrowJavaScriptError([&] { return valueOrUndefined(calculator.valueOf(name)); });
}

void setValueOfName(Calculator& calculator, const std::string& name, const val& value)
{
    runOrThrowJavaScriptError([&] { calculator.setValue(name, numberOf(value)); });
}

double digitsOf(const Calculator& calculator) { return static_cast<double>(calculator.settings().digits); }

void setDigitsOf(Calculator& calculator, double digits)
{
    runOrThrowJavaScriptError([&] { calculator.setDigits(requireWhole(digits, largestSafeInteger)); });
}

bool scientificNotationOf(const Calculator& calculator) { return calculator.settings().scientificNotation; }
bool decimalModeOf(const Calculator& calculator) { return calculator.settings().decimalMode; }
bool streamEverythingOf(const Calculator& calculator) { return calculator.settings().streamEverything; }

double maximumCharactersOf(const Calculator& calculator)
{
    const std::uint64_t maximumCharacters = calculator.settings().maximumCharacters;
    return maximumCharacters == NewType::unlimitedCharacters ? std::numeric_limits<double>::infinity() : static_cast<double>(maximumCharacters);
}

void setMaximumCharactersOf(Calculator& calculator, double maximumCharacters)
{
    runOrThrowJavaScriptError([&] {
        if (maximumCharacters == std::numeric_limits<double>::infinity()) {
            calculator.setMaximumCharacters(NewType::unlimitedCharacters);
            return;
        }
        if (!(maximumCharacters >= 1 && maximumCharacters <= largestSafeInteger) || maximumCharacters != std::floor(maximumCharacters)) {
            throw std::invalid_argument("NewType: the character limit must be a whole number of at least 1, or Infinity");
        }
        calculator.setMaximumCharacters(static_cast<std::uint64_t>(maximumCharacters));
    });
}

// ─── The settings of the module ──────────────────────────────────────────────

double memoryBudgetOf()
{
    const std::uint64_t budget = NewType::memoryBudget();
    return budget == NewType::unlimitedMemoryBudget ? std::numeric_limits<double>::infinity() : static_cast<double>(budget);
}

void setMemoryBudgetTo(double bytes)
{
    runOrThrowJavaScriptError([&] {
        if (bytes == std::numeric_limits<double>::infinity()) {
            NewType::setMemoryBudget(NewType::unlimitedMemoryBudget);
            return;
        }
        if (!(bytes >= 1 && bytes <= largestSafeInteger) || bytes != std::floor(bytes)) {
            throw std::invalid_argument("NewType: the memory budget must be a whole number of bytes, at least 1, or Infinity");
        }
        NewType::setMemoryBudget(static_cast<std::uint64_t>(bytes));
    });
}

void setDecisionDigitsTo(double digits)
{
    runOrThrowJavaScriptError([&] { NewType::Real::setDecisionDigits(requireWhole(digits, largestSafeInteger)); });
}

}

EMSCRIPTEN_BINDINGS(newtype)
{
    emscripten::function("version", +[] { return std::string(PROJECT_VERSION); });
    emscripten::function("helpText", +[] { return std::string(Calculator::helpText()); });
    emscripten::function("evaluate", &evaluateInNewCalculator);
    bindFunctions<"sqrt", "cbrt", "exp", "ln", "log", "log10", "log2", "sin", "cos", "tan", "asin", "acos", "atan", "sinh", "cosh", "tanh">();
    emscripten::function("log", &functionOfTwo<"log">);
    emscripten::function("root", &functionOfTwo<"root">);
    emscripten::function("power", &functionOfTwo<"pow">);
    emscripten::function("pi", +[] { return std::make_shared<Number>(NewType::Math::pi()); });
    emscripten::function("e", +[] { return std::make_shared<Number>(NewType::Math::e()); });
    emscripten::function("memoryBudget", &memoryBudgetOf);
    emscripten::function("setMemoryBudget", &setMemoryBudgetTo);
    emscripten::function("memoryInUse", +[] { return static_cast<double>(NewType::memoryInUse()); });
    emscripten::function("decisionDigits", +[] { return static_cast<double>(NewType::Real::decisionDigits()); });
    emscripten::function("setDecisionDigits", &setDecisionDigitsTo);

    emscripten::class_<DigitStream>("DigitStream")
        .smart_ptr<std::shared_ptr<DigitStream>>("SharedDigitStream")
        .function("read", &DigitStream::read);

    emscripten::class_<Number>("Number")
        .smart_ptr_constructor("SharedNumber", &createNumber)
        .function("add", &operationWith<&Number::add>)
        .function("subtract", &operationWith<&Number::subtract>)
        .function("multiply", &operationWith<&Number::multiply>)
        .function("divide", &operationWith<&Number::divide>)
        .function("remainder", &operationWith<&Number::remainder>)
        .function("negate", &unaryResult<&oppositeOf>)
        .function("absolute", &unaryResult<&absoluteValueOf>)
        .function("floor", &roundedToInteger<RoundingMode::Floor>)
        .function("ceil", &roundedToInteger<RoundingMode::Ceiling>)
        .function("truncate", &roundedToInteger<RoundingMode::TowardZero>)
        .function("rounded", &roundedNumber)
        .function("compare", &compareWith)
        .function("equals", &equalsWith)
        .function("sign", +[](const Number& number) { return runOrThrowJavaScriptError([&] { return number.signum(); }); })
        .function("isInteger", &isIntegerNumber)
        .function("isFraction", +[](const Number& number) { return number.isRational(); })
        .function("isIrrational", +[](const Number& number) { return number.isReal(); })
        .function("isGiant", +[](const Number& number) { return number.isGiant(); })
        .function("exactText", +[](const Number& number) { return runOrThrowJavaScriptError([&] { return number.toExactString(); }); })
        .function("text", +[](const Number& number) { return runOrThrowJavaScriptError([&] { return number.toReadableString(); }); })
        .function("text", &roundedTextOf)
        .function("preview", &previewOf)
        .function("preview", &previewWith)
        .function("digits", &digitStreamOf)
        .function("toBigInt", &bigIntOf)
        .function("toDouble", +[](const Number& number) { return runOrThrowJavaScriptError([&] { return number.toDouble(); }); });

    emscripten::class_<Calculator>("Calculator")
        .smart_ptr_constructor("SharedCalculator", &createCalculator)
        .function("evaluate", &evaluateWith)
        .function("compute", &computeWith)
        .function("valueOf", &valueOfName)
        .function("setValue", &setValueOfName)
        .function("clearNames", &Calculator::clearNames)
        .property("digits", &digitsOf, &setDigitsOf)
        .property("scientificNotation", &scientificNotationOf, &Calculator::setScientificNotation)
        .property("decimalMode", &decimalModeOf, &Calculator::setDecimalMode)
        .property("streamEverything", &streamEverythingOf, &Calculator::setStreamEverything)
        .property("maximumCharacters", &maximumCharactersOf, &setMaximumCharactersOf);
}
