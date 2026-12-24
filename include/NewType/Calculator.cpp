#include "NewType/Calculator.hpp"

#include "NewType/Codec.hpp"
#include "NewType/Interruption.hpp"
#include "NewType/MemoryBudget.hpp"
#include "NewType/Preview.hpp"
#include "NewType/Real.hpp"

#include <algorithm>
#include <charconv>
#include <memory>
#include <new>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <type_traits>

namespace NewType {

namespace {

constexpr std::uint64_t longestRepeatingBlockShownInParentheses = 200;
constexpr std::uint64_t longestRepeatingBlockSearched = 100'000;
constexpr std::size_t longestExactFormShown = 400;
constexpr std::size_t longestValueShownInAList = 60;
// A longer text is shown by its first and last digits unless every digit is asked for.
constexpr std::int64_t longestTextWrittenWhole = 1'000'000;
// A finite decimal with more zeros than this after the point is written with an exponent, and so is an irrational
// number with more digits than this before the point.
constexpr std::int64_t mostZerosAfterThePoint = 1000;
constexpr std::int64_t mostDigitsBeforeThePoint = 1000;
constexpr std::int64_t largestCharacterLimit = std::int64_t{1} << 62;

void requireDigitsInRange(std::int64_t digits)
{
    if (digits < 1 || digits > Calculator::maximumDigits) {
        throw std::invalid_argument("NewType: the number of digits must be between 1 and " + std::to_string(Calculator::maximumDigits));
    }
}

void requirePositiveCharacterLimit(std::uint64_t maximumCharacters)
{
    if (maximumCharacters == 0) {
        throw std::invalid_argument("NewType: the character limit must be at least 1");
    }
}

CalculatorSettings validated(CalculatorSettings settings)
{
    requireDigitsInRange(settings.digits);
    requirePositiveCharacterLimit(settings.maximumCharacters);
    return settings;
}

struct CharacterLimitReached { };

// Passes characters on until the limit, then throws CharacterLimitReached, which stops the writer of a long text.
class CharacterLimitedBuffer final : public std::streambuf {
public:
    CharacterLimitedBuffer(std::streambuf& destination, std::uint64_t maximumCharacters)
        : destination_(destination)
        , remainingCharacters_(maximumCharacters)
    {
    }

protected:
    std::streamsize xsputn(const char* characters, std::streamsize count) override
    {
        const auto acceptedCount = static_cast<std::streamsize>(std::min(static_cast<std::uint64_t>(count), remainingCharacters_));
        if (const std::streamsize writtenCount = destination_.sputn(characters, acceptedCount); writtenCount < acceptedCount) {
            return writtenCount;
        }
        remainingCharacters_ -= static_cast<std::uint64_t>(acceptedCount);
        if (acceptedCount < count) {
            throw CharacterLimitReached{};
        }
        return count;
    }

    int_type overflow(int_type character) override
    {
        if (traits_type::eq_int_type(character, traits_type::eof())) {
            return traits_type::not_eof(character);
        }
        const char text = traits_type::to_char_type(character);
        xsputn(&text, 1);
        return character;
    }

    int sync() override { return destination_.pubsync(); }

private:
    std::streambuf& destination_;
    std::uint64_t remainingCharacters_;
};

template <class Writer>
void writeLineWithinCharacterLimit(std::ostream& output, std::uint64_t maximumCharacters, Writer&& write)
{
    if (maximumCharacters == unlimitedCharacters) {
        write(output);
        output << '\n';
        return;
    }
    CharacterLimitedBuffer limitedBuffer(*output.rdbuf(), maximumCharacters);
    std::ostream limitedOutput(&limitedBuffer);
    limitedOutput.exceptions(std::ios::badbit);
    try {
        write(limitedOutput);
        output << '\n';
    } catch (const CharacterLimitReached&) {
        output << "...\n";
    } catch (const std::ios_base::failure&) {
        output.setstate(std::ios::badbit);
    }
}

void announceStreamedOutput(std::ostream& notices, const std::string& description)
{
    notices << "[" << description << "; streaming, press Ctrl-C to stop or use :limit N / --max-characters N]\n";
}

std::size_t edgeDigitsFor(const CalculatorSettings& settings)
{
    return static_cast<std::size_t>(std::max<std::int64_t>(10, settings.digits / 2));
}

void notePreview(std::ostream& notices)
{
    notices << "[first and last digits; :stream on or --stream writes every digit]\n";
}

// `digits` digits of a number that has more of them: "3.3333...e-1".
std::string firstDigitsWithExponent(const Decimal& truncated, std::int64_t digits)
{
    const std::string text = truncated.toString(true);
    const std::size_t marker = text.find('e');
    std::string mantissa = text.substr(0, marker);
    const std::size_t signLength = truncated.isNegative() ? 1 : 0;
    if (digits > 1) {
        if (mantissa.find('.') == std::string::npos) {
            mantissa += '.';
        }
        mantissa.resize(std::max(mantissa.size(), signLength + static_cast<std::size_t>(digits) + 1), '0');
    }
    return mantissa + "..." + text.substr(marker);
}

// A finite decimal: whole when its text is short, its first and last digits beyond that, every digit on demand.
void writeDecimal(const Decimal& value, const CalculatorSettings& settings, bool scientificNotation, std::ostream& output, std::ostream& notices)
{
    if (value.isZero()) {
        output << '0';
        return;
    }
    const auto digits = static_cast<std::int64_t>(value.significantDigitCount());
    const std::int64_t exponent = value.leadingDigitExponent();
    const std::int64_t length = scientificNotation ? digits : std::max<std::int64_t>(exponent, 0) + std::max<std::int64_t>(digits - exponent - 1, 0) + 1;
    if (length > longestTextWrittenWhole || (!scientificNotation && exponent < -mostZerosAfterThePoint)) {
        if (settings.streamEverything) {
            announceStreamedOutput(notices, "the text has about " + std::to_string(length) + " characters");
        } else {
            notePreview(notices);
            if (scientificNotation) {
                output << firstDigitsWithExponent(value.rounded(Precision::significantDigits(settings.digits, RoundingMode::TowardZero)), settings.digits);
            } else {
                output << value.preview(edgeDigitsFor(settings));
            }
            return;
        }
    }
    value.writeTo(output, scientificNotation);
}

bool startsWith(std::string_view text, std::string_view prefix) { return text.substr(0, prefix.size()) == prefix; }

// The first digits of a number whose digits never end, cut and not rounded: `digits` places after the point, or
// `digits` digits and an exponent when these places would all be zeros or come after too many digits.
template <class EndlessNumber>
std::string firstDigitsOf(const EndlessNumber& value, const CalculatorSettings& settings)
{
    const auto cut = [&](Precision precision) { return value.toDecimal(precision.with(RoundingMode::TowardZero)); };
    const bool isTooLong = std::is_same_v<EndlessNumber, Real> && cut(Precision::significantDigits(1)).leadingDigitExponent() >= mostDigitsBeforeThePoint;
    if (!settings.scientificNotation && !isTooLong) {
        const Decimal places = cut(Precision::decimalPlaces(settings.digits));
        if (!places.isZero()) {
            return Internal::withPlaces(places.toString(), settings.digits) + "...";
        }
    }
    return firstDigitsWithExponent(cut(Precision::significantDigits(settings.digits)), settings.digits);
}

// "f(x, y)".
std::string headerOf(const std::string& name, const std::vector<std::string>& parameters)
{
    std::string header = name + "(";
    for (std::size_t index = 0; index < parameters.size(); ++index) {
        header += (index == 0 ? "" : ", ") + parameters[index];
    }
    return header + ")";
}

std::optional<std::string> exactFormWithin(std::size_t maximumLength, const auto& value)
{
    if constexpr (std::is_same_v<std::remove_cvref_t<decltype(value)>, Giant>) {
        std::string text = value.toExactString();
        return text.size() <= maximumLength ? std::optional(std::move(text)) : std::nullopt;
    } else {
        try {
            return value.toExactString(maximumLength);
        } catch (const MemoryBudgetExceeded&) {
            throw;
        } catch (const std::length_error&) {
            return std::nullopt;
        }
    }
}

void writeExactForm(const auto& value, std::ostream& output)
{
    if (const std::optional<std::string> exactForm = exactFormWithin(longestExactFormShown, value)) {
        output << "\n= " << *exactForm;
    }
}

std::string shortText(const Number& value)
{
    const std::optional<std::string> exactForm = exactFormWithin(longestValueShownInAList, value);
    return exactForm ? *exactForm : value.preview();
}

std::string shortText(const Decimal& value)
{
    const bool isLong = !value.isZero() && (value.significantDigitCount() > longestValueShownInAList || value.leadingDigitExponent() > static_cast<std::int64_t>(longestValueShownInAList) || value.leadingDigitExponent() < -static_cast<std::int64_t>(longestValueShownInAList));
    return isLong ? value.rounded(Precision::significantDigits(20)).toString(true) + "..." : value.toString();
}

// A value whose digits cannot be told says why, and the names that follow it are still listed.
template <class Value>
std::string listedText(const Expressions::Result<Value>& value)
{
    if (const bool* const condition = std::get_if<bool>(&value)) {
        return *condition ? "true" : "false";
    }
    // Out of range or undecidable; too long.
    try {
        return shortText(std::get<Value>(value));
    } catch (const std::runtime_error& error) {
        return "(" + std::string(error.what()) + ")";
    } catch (const std::logic_error& error) {
        return "(" + std::string(error.what()) + ")";
    }
}

template <class Value>
void writeNamesOf(const Expressions::Environment<Value>& names, std::ostream& output)
{
    bool any = false;
    for (const auto& [name, value] : names.variables) {
        if (name == "ans") {
            continue;
        }
        output << name << " = " << listedText<Value>(value) << '\n';
        any = true;
    }
    for (const auto& [name, function] : names.functions) {
        output << headerOf(name, function.parameters) << " = " << function.text << '\n';
        any = true;
    }
    if (!any) {
        output << "No name is defined: x = 1/3 gives a name to a value, f(x) = x^2 + 1 defines a function.\n";
    }
}

}

std::optional<std::int64_t> Internal::parsePositiveInteger(std::string_view text, std::int64_t largestAccepted) noexcept
{
    constexpr std::string_view blanks = " \t\r";
    const std::size_t first = text.find_first_not_of(blanks);
    if (first == std::string_view::npos) {
        return std::nullopt;
    }
    const char* const end = text.data() + text.find_last_not_of(blanks) + 1;
    std::int64_t value = 0;
    const auto [readEnd, error] = std::from_chars(text.data() + first, end, value);
    return error == std::errc() && readEnd == end && value >= 1 && value <= largestAccepted ? std::optional(value) : std::nullopt;
}

Calculator::Calculator(CalculatorSettings settings)
    : settings_(validated(settings))
    , decimalTraits_(settings.digits)
{
    clearNames();
}

void Calculator::setDigits(std::int64_t digits)
{
    requireDigitsInRange(digits);
    settings_.digits = digits;
    decimalTraits_ = Expressions::DecimalTraits(digits);
}

void Calculator::setMaximumCharacters(std::uint64_t maximumCharacters)
{
    requirePositiveCharacterLimit(maximumCharacters);
    settings_.maximumCharacters = maximumCharacters;
}

void Calculator::clearNames()
{
    exactNames_ = {};
    decimalNames_ = {};
    exactNames_.variables.emplace("ans", Number());
    decimalNames_.variables.emplace("ans", Decimal());
}

void Calculator::writeNames(std::ostream& output) const
{
    if (settings_.decimalMode) {
        writeNamesOf(decimalNames_, output);
    } else {
        writeNamesOf(exactNames_, output);
    }
}

std::optional<std::variant<Number, bool>> Calculator::valueOf(std::string_view name) const
{
    const auto find = [&](const auto& names) -> std::optional<std::variant<Number, bool>> {
        const auto position = names.variables.find(std::string(name));
        if (position == names.variables.end()) {
            return std::nullopt;
        }
        if (std::holds_alternative<bool>(position->second)) {
            return std::get<bool>(position->second);
        }
        return Number(std::get<0>(position->second));
    };
    return settings_.decimalMode ? find(decimalNames_) : find(exactNames_);
}

void Calculator::setValue(std::string_view name, const Number& value)
{
    // The compiler knows which names can be given.
    const Expressions::Statement statement = [&] {
        try {
            if (Expressions::Statement parsed = Expressions::parseStatement(std::string(name) + " = 0"); parsed.kind == Expressions::Statement::Kind::Assignment) {
                return parsed;
            }
        } catch (const Expressions::ExpressionError&) {
        }
        throw Expressions::ExpressionError(Internal::quoted(name) + " is not a name that a value can have", 0);
    }();
    if (settings_.decimalMode) {
        requireFreeName(statement.name, decimalTraits_);
        decimalNames_.functions.erase(statement.name);
        decimalNames_.variables.insert_or_assign(statement.name, value.toDecimal(Precision::significantDigits(settings_.digits, RoundingMode::TowardZero)));
    } else {
        requireFreeName(statement.name, exactTraits_);
        exactNames_.functions.erase(statement.name);
        exactNames_.variables.insert_or_assign(statement.name, value);
    }
}

template <class Traits>
void Calculator::requireFreeName(const std::string& name, const Traits& traits) const
{
    if (name == "ans" || traits.symbol(name).has_value()) {
        throw Expressions::ExpressionError("'" + name + "' is a constant", 0);
    }
}

template <class Traits>
std::optional<Expressions::Result<typename Traits::Value>> Calculator::run(const Expressions::Statement& statement, Traits& traits, Expressions::Environment<typename Traits::Value>& names)
{
    using Value = typename Traits::Value;
    using Expressions::Statement;
    if (statement.kind != Statement::Kind::Expression) {
        requireFreeName(statement.name, traits);
    }
    if (statement.kind == Statement::Kind::FunctionDefinition) {
        if (Traits::hasFunction(statement.name)) {
            throw Expressions::ExpressionError("'" + statement.name + "' is a function of the calculator", 0);
        }
        names.variables.erase(statement.name);
        names.functions.insert_or_assign(statement.name, Expressions::UserFunction<Value>{statement.parameters, statement.program, statement.text});
        return std::nullopt;
    }
    const Expressions::Result<Value> result = Expressions::runProgram(statement.program, traits, names);
    if (std::holds_alternative<Value>(result)) {
        names.variables.insert_or_assign("ans", result);
    }
    if (statement.kind == Statement::Kind::Assignment) {
        names.functions.erase(statement.name);
        names.variables.insert_or_assign(statement.name, result);
    }
    return result;
}

// action(statement, result) after each statement, the result being the one of the current mode.
template <class Action>
void Calculator::forEachStatement(std::string_view statements, Action&& action)
{
    for (const Expressions::Statement& statement : Expressions::parseStatements(statements)) {
        if (settings_.decimalMode) {
            action(statement, run(statement, decimalTraits_, decimalNames_));
        } else {
            action(statement, run(statement, exactTraits_, exactNames_));
        }
    }
}

void Calculator::evaluate(std::string_view statements, std::ostream& output, std::ostream& notices)
{
    forEachStatement(statements, [&](const Expressions::Statement& statement, const auto& result) {
        if (!result) {
            output << headerOf(statement.name, statement.parameters) << " = " << statement.text << '\n';
        } else if (const bool* condition = std::get_if<bool>(&*result)) {
            output << (*condition ? "true\n" : "false\n");
        } else {
            writeLineWithinCharacterLimit(output, settings_.maximumCharacters, [&](std::ostream& limitedOutput) { writeResult(std::get<0>(*result), limitedOutput, notices); });
        }
    });
}

std::optional<std::variant<Number, bool>> Calculator::compute(std::string_view statements)
{
    std::optional<std::variant<Number, bool>> last;
    forEachStatement(statements, [&](const Expressions::Statement&, const auto& result) {
        last.reset();
        if (result) {
            last = std::visit([](const auto& value) -> std::variant<Number, bool> { return value; }, *result);
        }
    });
    return last;
}

std::string Calculator::evaluateToText(std::string_view statements)
{
    std::ostringstream output;
    std::ostringstream notices;
    // Without it, a stream that finds no memory for the text cuts it and says nothing. Some libraries say then that the
    // stream failed: memory is all that a text can lack.
    output.exceptions(std::ios::badbit);
    try {
        evaluate(statements, output, notices);
    } catch (const std::ios_base::failure&) {
        throw std::bad_alloc();
    }
    std::string text = std::move(output).str();
    if (!text.empty() && text.back() == '\n') {
        text.pop_back();
    }
    return text;
}

CommandOutcome Calculator::execute(std::string_view line, std::ostream& output, std::ostream& errors)
{
    try {
        return executeOrThrow(line, output, errors);
    } catch (const Expressions::ExpressionError& error) {
        errors << "Syntax error, " << error.what() << '\n';
    } catch (const Interrupted&) {
        output << '\n';
        errors << "Interrupted\n";
    } catch (const std::exception& error) {
        errors << "Error: " << error.what() << '\n';
    }
    return CommandOutcome::Continue;
}

CommandOutcome Calculator::executeOrThrow(std::string_view line, std::ostream& output, std::ostream& errors)
{
    const std::size_t firstNonBlank = line.find_first_not_of(" \t\r");
    if (firstNonBlank == std::string_view::npos) {
        return CommandOutcome::Continue;
    }
    std::string_view command = line.substr(firstNonBlank);
    command = command.substr(0, command.find_last_not_of(" \t\r") + 1);

    if (command == "exit" || command == "quit" || command == ":quit" || command == ":q") {
        return CommandOutcome::Quit;
    }
    if (command == ":help") {
        output << helpText();
        return CommandOutcome::Continue;
    }
    if (command == ":sci") {
        settings_.scientificNotation = true;
        return CommandOutcome::Continue;
    }
    if (command == ":std") {
        settings_.scientificNotation = false;
        return CommandOutcome::Continue;
    }
    if (command == ":vars") {
        writeNames(output);
        return CommandOutcome::Continue;
    }
    if (command == ":clear") {
        clearNames();
        return CommandOutcome::Continue;
    }
    if (startsWith(command, ":stream")) {
        const std::string_view argument = command.substr(7);
        const std::size_t start = argument.find_first_not_of(" \t");
        const std::string_view choice = start == std::string_view::npos ? std::string_view() : argument.substr(start);
        if (choice == "on" || choice == "off") {
            settings_.streamEverything = choice == "on";
        } else {
            errors << "Usage: :stream on|off   (every digit of the numbers that do not end, or their first and last ones)\n";
        }
        return CommandOutcome::Continue;
    }
    if (startsWith(command, ":limit")) {
        if (const std::optional<std::int64_t> limit = Internal::parsePositiveInteger(command.substr(6), largestCharacterLimit)) {
            settings_.maximumCharacters = static_cast<std::uint64_t>(*limit);
        } else {
            errors << "Usage: :limit N   (N >= 1)\n";
        }
        return CommandOutcome::Continue;
    }
    if (startsWith(command, ":memory")) {
        const std::string_view size = command.substr(7);
        if (size.find_first_not_of(" \t") == std::string_view::npos) {
            output << "Memory: " << memorySizeText(memoryInUse()) << " in use, budget " << memoryBudgetText(memoryBudget()) << '\n';
        } else if (const std::optional<std::uint64_t> bytes = parseMemorySize(size)) {
            setMemoryBudget(*bytes);
        } else {
            errors << "Usage: :memory SIZE   (512M, 2G, unlimited; the budget is shared by the whole program)\n";
        }
        return CommandOutcome::Continue;
    }
    if (startsWith(command, ":digits")) {
        if (const std::optional<std::int64_t> digits = Internal::parsePositiveInteger(command.substr(7), maximumDigits)) {
            setDigits(*digits);
        } else {
            errors << "Usage: :digits N   (1 <= N <= " << std::to_string(maximumDigits) << ")\n";
        }
        return CommandOutcome::Continue;
    }
    if (command.front() == ':') {
        errors << "Unknown command " << command.substr(0, command.find_first_of(" \t")) << "; :help lists the commands\n";
        return CommandOutcome::Continue;
    }

    evaluate(command, output, errors);
    return CommandOutcome::Continue;
}

std::string_view Calculator::helpText()
{
    return "Operators : + - * / % ^ (**)   comparisons < <= > >= == !=   conditions and or not\n"
           "Constants : pi e tau ans true false\n"
           "Functions : sqrt cbrt root(x, n) pow exp ln log(x[, base]) log10 log2 sin cos tan asin acos atan\n"
           "            sinh cosh tanh abs sign floor ceil trunc round(x[, places]) min max if(condition, then, else)\n"
           "Names     : x = 1/3 gives a name to a value; f(x, y) = x^2 + y defines a function, which may call itself:\n"
           "            fact(n) = if(n <= 1, 1, n * fact(n - 1)). Several statements fit on a line: x = 2; x^10\n"
           "Examples  : 1/3    1/7 + 1/14    2^100    sqrt(8)    sin(pi/6)    2pi    log(8, 2)    10**40**40 - 1\n"
           "Exact mode: every result is exact. Fractions show their repeating block (1/7 = 0.(142857)); roots, pi, e\n"
           "            and the functions keep their exact form (sqrt(8) = 2*sqrt(2), exp(ln(3)) = 3) and show as many\n"
           "            digits as asked; numbers too long to store show their first and last digits.\n"
           "Commands  : :digits N (digits shown)  :sci / :std (notation)  :stream on|off (every digit, without end)\n"
           "            :limit N (cut results after N characters)  :memory [SIZE] (memory budget: 512M, 2G, unlimited)\n"
           "            :vars (the names defined)  :clear (forget them)  :help  :quit\n";
}

void Calculator::writeResult(const Number& value, std::ostream& output, std::ostream& notices) const
{
    if (value.isGiant()) {
        writeGiant(value.giant(), output, notices);
    } else if (value.isReal()) {
        writeReal(value.real(), output, notices);
    } else {
        writeRational(value.rational(), output, notices);
    }
}

void Calculator::writeResult(const Decimal& value, std::ostream& output, std::ostream& notices) const
{
    writeDecimal(value, settings_, settings_.scientificNotation, output, notices);
}

void Calculator::writeRational(const Rational& value, std::ostream& output, std::ostream& notices) const
{
    if (value.isInteger()) {
        writeDecimal(Decimal(value.numerator()), settings_, false, output, notices);
        return;
    }
    if (const std::optional<Decimal> exactDecimal = value.toExactDecimal()) {
        writeDecimal(*exactDecimal, settings_, settings_.scientificNotation, output, notices);
        return;
    }
    if (settings_.streamEverything) {
        announceStreamedOutput(notices, "the number has infinitely many digits");
        const std::unique_ptr<TextStream> stream = Real(value).openDigitStream();
        copyTextStream(*stream, output);
        return;
    }
    if (value.numerator().significantDigitCount() + value.denominator().significantDigitCount() > static_cast<std::uint64_t>(longestTextWrittenWhole)) {
        notePreview(notices);
        output << value.preview(edgeDigitsFor(settings_));
        return;
    }

    output << firstDigitsOf(value, settings_) << "\n= ";
    try {
        output << value.toRepeatingNotation(longestRepeatingBlockShownInParentheses) << " = ";
    } catch (const std::length_error&) {
        if (const std::optional<std::uint64_t> period = value.repeatingBlockLength(longestRepeatingBlockSearched)) {
            output << "[repeating block of " << std::to_string(*period) << " digits] = ";
        }
    }
    output << value.toString();
}

void Calculator::writeGiant(const Giant& value, std::ostream& output, std::ostream& notices) const
{
    if (settings_.streamEverything) {
        announceStreamedOutput(notices, value.hasFiniteExpansion() ? "the number has " + value.integerDigitCount().toString() + " digits before the point" : "the number has infinitely many digits");
        const std::unique_ptr<TextStream> stream = value.openTextStream();
        copyTextStream(*stream, output);
        return;
    }
    notePreview(notices);
    output << value.preview(edgeDigitsFor(settings_));
    writeExactForm(value, output);
}

void Calculator::writeReal(const Real& value, std::ostream& output, std::ostream& notices) const
{
    if (settings_.streamEverything) {
        announceStreamedOutput(notices, "the number has infinitely many digits");
        const std::unique_ptr<TextStream> stream = value.openDigitStream();
        copyTextStream(*stream, output);
        return;
    }
    try {
        output << firstDigitsOf(value, settings_);
    } catch (const Undecidable&) {
        output << value.toDecimal(Precision::significantDigits(settings_.digits)).toString(settings_.scientificNotation) << " (rounded: " << std::to_string(Real::decisionDigits())
               << " digits do not tell on which side of it the number is)";
    }
    writeExactForm(value, output);
}

}
