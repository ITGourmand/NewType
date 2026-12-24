#pragma once

#include "NewType/DecimalExpression.hpp"
#include "NewType/NumberExpression.hpp"
#include "NewType/TextStream.hpp"

#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace NewType {

struct CalculatorSettings {
    // Decimals shown for an expansion that does not end, and significant digits of the decimal mode.
    std::int64_t digits = 50;
    bool scientificNotation = false;
    // Truncated Decimal arithmetic instead of exact numbers.
    bool decimalMode = false;
    // Every digit of the numbers that do not end or are too long to store, instead of their first and last ones.
    bool streamEverything = false;
    // Length of the text of a result, beyond which it is cut and ends with "...".
    std::uint64_t maximumCharacters = unlimitedCharacters;
};

enum class CommandOutcome {
    Continue,
    Quit,
};

// The calculator of the NewType program, of the Python module and of the WebAssembly module: exact by default
// (1/7 + 1/14 gives 0.2(142857) = 3/14, sqrt(8) gives its digits and 2*sqrt(2)), with names for values and
// functions, conditions, and the last result kept as `ans`.
class Calculator {
public:
    static constexpr std::int64_t maximumDigits = 1'000'000;

    explicit Calculator(CalculatorSettings settings = {});

    [[nodiscard]] const CalculatorSettings& settings() const noexcept { return settings_; }
    void setDigits(std::int64_t digits);
    void setScientificNotation(bool scientificNotation) { settings_.scientificNotation = scientificNotation; }
    void setDecimalMode(bool decimalMode) { settings_.decimalMode = decimalMode; }
    void setStreamEverything(bool streamEverything) { settings_.streamEverything = streamEverything; }
    void setMaximumCharacters(std::uint64_t maximumCharacters);

    // An expression ("1/3 + sqrt(2)"), a value given a name ("x = 1/3") or a function ("f(x) = x^2 + 1"), or
    // several of them separated by ';' ("x = 2; x^10"). Writes one result per line to `output` and says on
    // `notices` when a long text is cut or streamed. Throws Expressions::ExpressionError for a syntax error, and
    // the errors of the numbers otherwise; the statements before the one that fails keep their effect.
    void evaluate(std::string_view statements, std::ostream& output, std::ostream& notices);
    [[nodiscard]] std::string evaluateToText(std::string_view statements);
    // The result of the last statement as a value, nothing for a function: compute("x = 2; x^10") is 1024.
    std::optional<std::variant<Number, bool>> compute(std::string_view statements);

    // A line of the interactive mode: a statement or one of :digits N, :sci, :std, :stream on|off, :limit N,
    // :memory [SIZE], :vars, :clear, :help, :quit. Errors go to `errors`, as "Syntax error, ..." or "Error: ...".
    CommandOutcome execute(std::string_view line, std::ostream& output, std::ostream& errors);

    // The names defined so far, one per line: "x = 1/3", "f(x) = x^2 + 1".
    void writeNames(std::ostream& output) const;
    void clearNames();
    // The value of a name in the current mode, "ans" for the last result; nothing for a name without a value.
    [[nodiscard]] std::optional<std::variant<Number, bool>> valueOf(std::string_view name) const;
    // Gives a name to a value, as "x = ..." does. Throws Expressions::ExpressionError for a name that cannot be used.
    void setValue(std::string_view name, const Number& value);

    [[nodiscard]] static std::string_view helpText();

private:
    CalculatorSettings settings_;
    Expressions::NumberTraits exactTraits_;
    Expressions::DecimalTraits decimalTraits_;
    Expressions::Environment<Number> exactNames_;
    Expressions::Environment<Decimal> decimalNames_;

    template <class Traits>
    void requireFreeName(const std::string& name, const Traits& traits) const;
    // Runs a statement and keeps its result, which is nothing for the definition of a function.
    template <class Traits>
    std::optional<Expressions::Result<typename Traits::Value>> run(const Expressions::Statement& statement, Traits& traits, Expressions::Environment<typename Traits::Value>& names);
    template <class Action>
    void forEachStatement(std::string_view statements, Action&& action);
    CommandOutcome executeOrThrow(std::string_view line, std::ostream& output, std::ostream& errors);

    void writeResult(const Number& value, std::ostream& output, std::ostream& notices) const;
    void writeResult(const Decimal& value, std::ostream& output, std::ostream& notices) const;
    void writeRational(const Rational& value, std::ostream& output, std::ostream& notices) const;
    void writeGiant(const Giant& value, std::ostream& output, std::ostream& notices) const;
    void writeReal(const Real& value, std::ostream& output, std::ostream& notices) const;
};

}

namespace NewType::Internal {

// The digits of an integer from 1 to largestAccepted, with blanks around them or none; nothing for another text.
[[nodiscard]] std::optional<std::int64_t> parsePositiveInteger(std::string_view text, std::int64_t largestAccepted) noexcept;

}
