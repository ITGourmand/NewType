#pragma once

#include "NewType/Interruption.hpp"

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace NewType::Expressions {

// The language of the calculator, independent of the number type: source -> tokens -> program in reverse Polish
// notation -> value through a Traits type (see NumericTraits).
//   numbers 12 3.5 .5 1e-3 2.5E+10, and 0.1(6) = 0.1666... whose digits in parentheses repeat; operators
//   + - * / % ^ (** too), unary minus and plus; parentheses; functions f(a, b, ...); constants; implicit
//   multiplication 2pi, 3(4+5), (1+2)(3+4), 2 sin(1), but never between two numbers: "1 000" is an error;
//   Unicode aliases (× ÷ − ≤ ≥ ≠ π);
//   comparisons < <= > >= == != and the conditions built from them with and, or, not (&& || !), true, false;
//   if(condition, then, else), which only computes the branch it takes;
//   statements: x = 1/3 gives a name to a value, f(x, y) = x^2 + y defines a function, which may call itself;
//   several statements on a line are separated by ';'.
// From the loosest to the tightest: or, and, not, comparisons, + -, * / %, unary - and +, ^ (to the right):
// -2^2 = -4, 2^3^2 = 512, not 1 < 2 and 3 < 4 is (not (1 < 2)) and (3 < 4).

// A syntax or evaluation error, with its byte position in the source.
class ExpressionError : public std::invalid_argument {
public:
    ExpressionError(const std::string& reason, std::size_t position)
        : std::invalid_argument("position " + std::to_string(position) + ": " + reason)
        , reason_(reason)
        , position_(position)
    {
    }
    [[nodiscard]] const std::string& reason() const noexcept { return reason_; }
    [[nodiscard]] std::size_t position() const noexcept { return position_; }

    // An error inside the body of a function, at the place of the statement that led to it: "in f(): ...".
    [[nodiscard]] ExpressionError raisedInside(const std::string& function, std::size_t callPosition) const
    {
        return ExpressionError("in " + function + "(): " + reason_, callPosition);
    }

private:
    std::string reason_;
    std::size_t position_;
};

enum class TokenKind {
    Number,
    Identifier,
    Operator,
    LeftParen,
    RightParen,
    Comma,
    Assign,
    Separator,
};

struct Token {
    TokenKind kind;
    // Operators are normalized to + - * / % ^ < <= > >= == != and or not.
    std::string text;
    std::size_t position;
};

[[nodiscard]] std::vector<Token> tokenize(std::string_view source);

enum class Op {
    Add,
    Subtract,
    Multiply,
    Divide,
    Modulo,
    Power,
    Negate,
    Plus,
    Less,
    LessOrEqual,
    Greater,
    GreaterOrEqual,
    Equal,
    NotEqual,
    And,
    Or,
    Not,
};

struct Instruction {
    enum class Kind {
        Number,
        Symbol,
        Unary,
        Binary,
        Call,
        // Takes a condition off the stack and goes to `target` when it is false.
        JumpIfFalse,
        Jump,
        // The left side of "and" / "or": when it settles the result it stays on the stack and the right side is
        // skipped, otherwise it is taken off.
        AndJump,
        OrJump,
        // The right side of "and" / "or" must be a condition.
        RequireCondition,
    };
    Kind kind;
    std::string text; // the literal of a Number, the lowercase name of a Symbol or a Call
    Op op = Op::Add;
    std::size_t argc = 0;
    std::size_t position = 0;
    std::size_t target = 0;
};
using Program = std::vector<Instruction>;

// An expression. Throws ExpressionError for a syntax error, and for a statement with "=".
[[nodiscard]] Program compile(std::string_view source);

struct Statement {
    enum class Kind {
        Expression,
        Assignment, // name = expression
        FunctionDefinition, // name(parameters) = expression
    };
    Kind kind = Kind::Expression;
    std::string name;
    std::vector<std::string> parameters;
    // The source of the expression, as typed.
    std::string text;
    Program program;
};

[[nodiscard]] Statement parseStatement(std::string_view source);

// The statements of a line, separated by ';'. The empty ones between two separators are left out.
[[nodiscard]] std::vector<Statement> parseStatements(std::string_view source);

template <typename T>
concept NumericTraits = requires(T& traits, std::string_view text, std::size_t position, Op op,
    const typename T::Value& a, std::span<const typename T::Value> args) {
    typename T::Value;
    { traits.parseNumber(text, position) } -> std::same_as<typename T::Value>;
    { traits.symbol(text) } -> std::same_as<std::optional<typename T::Value>>;
    { traits.unary(op, a) } -> std::same_as<typename T::Value>;
    { traits.binary(op, a, a) } -> std::same_as<typename T::Value>;
    { traits.compare(a, a) } -> std::same_as<int>;
    { traits.call(text, args, position) } -> std::same_as<typename T::Value>;
    { T::hasFunction(text) } -> std::same_as<bool>;
};

// What an expression gives: a number or a condition.
template <class Value>
using Result = std::variant<Value, bool>;

template <class Value>
struct UserFunction {
    std::vector<std::string> parameters;
    Program body;
    std::string text;
};

// The names that the statements have defined.
template <class Value>
struct Environment {
    std::map<std::string, Result<Value>, std::less<>> variables;
    std::map<std::string, UserFunction<Value>, std::less<>> functions;
};

// The calls of user functions that may be in progress at once.
inline constexpr std::size_t deepestRecursion = 10'000;

// Runs one program. The functions in progress lie on a stack of its own, with their arguments: a function may call
// itself very deep.
template <NumericTraits Traits>
class ProgramRun {
public:
    using Value = typename Traits::Value;

    ProgramRun(Traits& traits, const Environment<Value>& environment)
        : traits_(traits)
        , environment_(environment)
    {
        stack_.reserve(16);
    }

    [[nodiscard]] Result<Value> resultOf(const Program& program)
    {
        frames_.push_back({&program, nullptr, nullptr, 0, 0, 0});
        try {
            runToTheEnd();
        } catch (const ExpressionError& error) {
            if (frames_.size() == 1) {
                throw;
            }
            throw error.raisedInside(frames_.back().call->text, frames_[1].call->position);
        }
        return std::move(stack_.back());
    }

private:
    // The statement, or a function in progress: its arguments are on the stack just below its own operands.
    struct Frame {
        const Program* program;
        const UserFunction<Value>* function;
        const Instruction* call;
        std::size_t firstArgument;
        std::size_t firstOperand;
        std::size_t next;
    };

    Traits& traits_;
    const Environment<Value>& environment_;
    std::vector<Result<Value>> stack_;
    std::vector<Frame> frames_;

    void runToTheEnd()
    {
        while (true) {
            Frame& frame = frames_.back();
            if (frame.next < frame.program->size()) {
                const Instruction& instruction = (*frame.program)[frame.next];
                ++frame.next;
                run(instruction);
                continue;
            }
            if (stack_.size() != frame.firstOperand + 1) {
                throw ExpressionError("invalid expression", 0);
            }
            if (frames_.size() == 1) {
                return;
            }
            replaceArguments(frame.firstArgument, std::move(stack_.back()));
            frames_.pop_back();
        }
    }

    void run(const Instruction& instruction)
    {
        switch (instruction.kind) {
        case Instruction::Kind::Number:
            stack_.emplace_back(traits_.parseNumber(instruction.text, instruction.position));
            break;
        case Instruction::Kind::Symbol:
            pushValueOf(instruction);
            break;
        case Instruction::Kind::Unary:
            if (instruction.op == Op::Not) {
                const bool condition = topCondition(instruction.position);
                stack_.back() = !condition;
            } else {
                const Value operand = popNumber(instruction.position);
                stack_.emplace_back(traits_.unary(instruction.op, operand));
            }
            break;
        case Instruction::Kind::Binary:
            combine(instruction);
            break;
        case Instruction::Kind::Call:
            call(instruction);
            break;
        case Instruction::Kind::JumpIfFalse: {
            const bool condition = topCondition(instruction.position);
            stack_.pop_back();
            if (!condition) {
                frames_.back().next = instruction.target;
            }
            break;
        }
        case Instruction::Kind::Jump:
            frames_.back().next = instruction.target;
            break;
        case Instruction::Kind::AndJump:
        case Instruction::Kind::OrJump:
            if (topCondition(instruction.position) == (instruction.kind == Instruction::Kind::OrJump)) {
                frames_.back().next = instruction.target;
            } else {
                stack_.pop_back();
            }
            break;
        case Instruction::Kind::RequireCondition:
            (void)topCondition(instruction.position);
            break;
        }
    }

    void requireOperands(std::size_t count, std::size_t position) const
    {
        if (stack_.size() < frames_.back().firstOperand + count) {
            throw ExpressionError("invalid expression", position);
        }
    }
    [[nodiscard]] Value popNumber(std::size_t position)
    {
        requireOperands(1, position);
        if (!std::holds_alternative<Value>(stack_.back())) {
            throw ExpressionError("a number is expected here, not a condition", position);
        }
        Value value = std::move(std::get<Value>(stack_.back()));
        stack_.pop_back();
        return value;
    }
    [[nodiscard]] bool topCondition(std::size_t position) const
    {
        requireOperands(1, position);
        if (!std::holds_alternative<bool>(stack_.back())) {
            throw ExpressionError("a condition is expected here, not a number", position);
        }
        return std::get<bool>(stack_.back());
    }
    void replaceArguments(std::size_t firstArgument, Result<Value> result)
    {
        stack_.erase(stack_.begin() + static_cast<std::ptrdiff_t>(firstArgument), stack_.end());
        stack_.push_back(std::move(result));
    }

    // The argument that the function in progress calls by this name, null when there is none.
    [[nodiscard]] const Result<Value>* argumentNamed(const std::string& name) const
    {
        const Frame& frame = frames_.back();
        if (frame.function == nullptr) {
            return nullptr;
        }
        const std::vector<std::string>& parameters = frame.function->parameters;
        const auto parameter = std::find(parameters.begin(), parameters.end(), name);
        return parameter != parameters.end() ? &stack_[frame.firstArgument + static_cast<std::size_t>(parameter - parameters.begin())] : nullptr;
    }

    void pushValueOf(const Instruction& instruction)
    {
        const std::string& name = instruction.text;
        if (const Result<Value>* const argument = argumentNamed(name)) {
            stack_.push_back(*argument);
        } else if (const auto variable = environment_.variables.find(name); variable != environment_.variables.end()) {
            stack_.push_back(variable->second);
        } else if (name == "true" || name == "false") {
            stack_.emplace_back(name == "true");
        } else if (std::optional<Value> value = traits_.symbol(name)) {
            stack_.emplace_back(std::move(*value));
        } else {
            throw ExpressionError("unknown symbol '" + name + "'", instruction.position);
        }
    }

    void combine(const Instruction& instruction)
    {
        requireOperands(2, instruction.position);
        const bool bothConditions = std::holds_alternative<bool>(stack_.back()) && std::holds_alternative<bool>(stack_[stack_.size() - 2]);
        if (bothConditions && (instruction.op == Op::Equal || instruction.op == Op::NotEqual)) {
            const bool right = std::get<bool>(stack_.back());
            stack_.pop_back();
            const bool left = std::get<bool>(stack_.back());
            stack_.back() = (left == right) == (instruction.op == Op::Equal);
            return;
        }
        const Value right = popNumber(instruction.position);
        const Value left = popNumber(instruction.position);
        switch (instruction.op) {
        case Op::Less:
            stack_.emplace_back(traits_.compare(left, right) < 0);
            break;
        case Op::LessOrEqual:
            stack_.emplace_back(traits_.compare(left, right) <= 0);
            break;
        case Op::Greater:
            stack_.emplace_back(traits_.compare(left, right) > 0);
            break;
        case Op::GreaterOrEqual:
            stack_.emplace_back(traits_.compare(left, right) >= 0);
            break;
        case Op::Equal:
            stack_.emplace_back(traits_.compare(left, right) == 0);
            break;
        case Op::NotEqual:
            stack_.emplace_back(traits_.compare(left, right) != 0);
            break;
        default:
            stack_.emplace_back(traits_.binary(instruction.op, left, right));
            break;
        }
    }

    void call(const Instruction& instruction)
    {
        const std::string& name = instruction.text;
        requireOperands(instruction.argc, instruction.position);
        const std::size_t firstArgument = stack_.size() - instruction.argc;
        if (const auto function = environment_.functions.find(name); function != environment_.functions.end()) {
            const UserFunction<Value>& definition = function->second;
            if (definition.parameters.size() != instruction.argc) {
                throw ExpressionError("'" + name + "' expects " + std::to_string(definition.parameters.size()) + " argument(s)", instruction.position);
            }
            Internal::stopIfInterrupted();
            if (frames_.size() > deepestRecursion) {
                throw ExpressionError("'" + name + "' is called inside " + std::to_string(deepestRecursion) + " calls that wait for it: a function that calls itself without end?", instruction.position);
            }
            frames_.push_back({&definition.body, &definition, &instruction, firstArgument, stack_.size(), 0});
            return;
        }
        if (!Traits::hasFunction(name) && (argumentNamed(name) != nullptr || environment_.variables.contains(name) || traits_.symbol(name).has_value())) {
            throw ExpressionError("'" + name + "' is a value, not a function: write " + name + " * (...) to multiply", instruction.position);
        }
        std::vector<Value> arguments;
        arguments.reserve(instruction.argc);
        for (std::size_t argument = firstArgument; argument < stack_.size(); ++argument) {
            if (!std::holds_alternative<Value>(stack_[argument])) {
                throw ExpressionError("'" + name + "' takes numbers, not conditions", instruction.position);
            }
            arguments.push_back(std::move(std::get<Value>(stack_[argument])));
        }
        replaceArguments(firstArgument, traits_.call(name, arguments, instruction.position));
    }
};

// The value of a program. The arithmetic errors of the number type (division by zero, domain) pass through unchanged.
template <NumericTraits Traits>
[[nodiscard]] Result<typename Traits::Value> runProgram(const Program& program, Traits& traits, const Environment<typename Traits::Value>& environment)
{
    return ProgramRun<Traits>(traits, environment).resultOf(program);
}

// A numeric expression without names of its own. Throws ExpressionError when the expression is a condition.
template <NumericTraits Traits>
[[nodiscard]] typename Traits::Value run(const Program& program, Traits& traits)
{
    const Environment<typename Traits::Value> noNames;
    Result<typename Traits::Value> result = runProgram(program, traits, noNames);
    if (!std::holds_alternative<typename Traits::Value>(result)) {
        throw ExpressionError("the expression is a condition, not a number", 0);
    }
    return std::move(std::get<typename Traits::Value>(result));
}

template <NumericTraits Traits>
[[nodiscard]] typename Traits::Value evaluate(std::string_view source, Traits& traits)
{
    return run(compile(source), traits);
}

struct DoubleTraits {
    using Value = double;

    Value parseNumber(std::string_view text, std::size_t position) const;
    std::optional<Value> symbol(std::string_view name) const;
    Value unary(Op op, const Value& a) const;
    Value binary(Op op, const Value& a, const Value& b) const;
    int compare(const Value& a, const Value& b) const { return (a > b) - (a < b); }
    Value call(std::string_view name, std::span<const Value> args, std::size_t position) const;
    [[nodiscard]] static bool hasFunction(std::string_view name);
};

}
