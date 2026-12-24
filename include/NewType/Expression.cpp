#include "NewType/Expression.hpp"

#include "NewType/Codec.hpp"
#include "NewType/Errors.hpp"
#include "NewType/Rational.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <numbers>

namespace NewType::Expressions {

namespace {

constexpr bool isDigit(char c) noexcept { return c >= '0' && c <= '9'; }
constexpr bool isAlpha(char c) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
constexpr bool isSpace(char c) noexcept { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

bool startsWith(std::string_view text, std::size_t offset, std::string_view prefix)
{
    return text.substr(offset, prefix.size()) == prefix;
}

// The length of a space that word processors and web pages put in texts (no-break, thin, narrow no-break), or 0.
std::size_t lengthOfUnicodeSpace(std::string_view text, std::size_t offset)
{
    for (const std::string_view space : {"\u00A0", "\u2009", "\u202F"}) {
        if (startsWith(text, offset, space)) {
            return space.size();
        }
    }
    return 0;
}

// The end of "(142857)", the digits that repeat, or `offset` when something else is written there.
std::size_t endOfRepeatingBlock(std::string_view text, std::size_t offset)
{
    if (offset >= text.size() || text[offset] != '(') {
        return offset;
    }
    std::size_t end = offset + 1;
    while (end < text.size() && isDigit(text[end])) {
        ++end;
    }
    const bool isBlock = end > offset + 1 && end < text.size() && text[end] == ')';
    return isBlock ? end + 1 : offset;
}

std::string lowercase(std::string_view text)
{
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

}

std::vector<Token> tokenize(std::string_view source)
{
    std::vector<Token> out;
    const std::size_t sourceLength = source.size();
    std::size_t cursor = 0;

    auto emit = [&](TokenKind kind, std::string text, std::size_t tokenStart, std::size_t length) {
        out.push_back({kind, std::move(text), tokenStart});
        cursor = tokenStart + length;
    };
    auto followedBy = [&](char next) { return cursor + 1 < sourceLength && source[cursor + 1] == next; };

    while (cursor < sourceLength) {
        const char character = source[cursor];
        if (isSpace(character)) {
            ++cursor;
            continue;
        }
        if (const std::size_t spaceLength = lengthOfUnicodeSpace(source, cursor); spaceLength != 0) {
            cursor += spaceLength;
            continue;
        }
        const std::size_t tokenStart = cursor;

        const bool startsWithPoint = character == '.' && cursor + 1 < sourceLength
            && (isDigit(source[cursor + 1]) || endOfRepeatingBlock(source, cursor + 1) != cursor + 1);
        if (isDigit(character) || startsWithPoint) {
            std::size_t tokenEnd = cursor;
            while (tokenEnd < sourceLength && isDigit(source[tokenEnd])) {
                ++tokenEnd;
            }
            if (tokenEnd < sourceLength && source[tokenEnd] == '.') {
                ++tokenEnd;
                while (tokenEnd < sourceLength && isDigit(source[tokenEnd])) {
                    ++tokenEnd;
                }
                tokenEnd = endOfRepeatingBlock(source, tokenEnd);
            }
            if (tokenEnd < sourceLength && source[tokenEnd - 1] != ')' && (source[tokenEnd] == 'e' || source[tokenEnd] == 'E')) { // an exponent only when complete
                std::size_t exponentEnd = tokenEnd + 1;
                if (exponentEnd < sourceLength && (source[exponentEnd] == '+' || source[exponentEnd] == '-')) {
                    ++exponentEnd;
                }
                if (exponentEnd < sourceLength && isDigit(source[exponentEnd])) {
                    while (exponentEnd < sourceLength && isDigit(source[exponentEnd])) {
                        ++exponentEnd;
                    }
                    tokenEnd = exponentEnd;
                }
            }
            if (tokenEnd < sourceLength && source[tokenEnd] == '.') {
                throw ExpressionError("malformed number", tokenStart);
            }
            emit(TokenKind::Number, std::string(source.substr(tokenStart, tokenEnd - tokenStart)), tokenStart, tokenEnd - tokenStart);
            continue;
        }
        if (isAlpha(character)) {
            std::size_t tokenEnd = cursor;
            while (tokenEnd < sourceLength && (isAlpha(source[tokenEnd]) || isDigit(source[tokenEnd]))) {
                ++tokenEnd;
            }
            std::string name = lowercase(source.substr(tokenStart, tokenEnd - tokenStart));
            const bool isWordOperator = name == "and" || name == "or" || name == "not";
            emit(isWordOperator ? TokenKind::Operator : TokenKind::Identifier, std::move(name), tokenStart, tokenEnd - tokenStart);
            continue;
        }

        switch (character) {
        case '+':
        case '-':
        case '/':
        case '%':
        case '^':
            emit(TokenKind::Operator, std::string(1, character), tokenStart, 1);
            continue;
        case '*':
            if (followedBy('*')) {
                emit(TokenKind::Operator, "^", tokenStart, 2);
            } else {
                emit(TokenKind::Operator, "*", tokenStart, 1);
            }
            continue;
        case '<':
        case '>':
            if (followedBy('=')) {
                emit(TokenKind::Operator, std::string(1, character) + "=", tokenStart, 2);
            } else {
                emit(TokenKind::Operator, std::string(1, character), tokenStart, 1);
            }
            continue;
        case '=':
            if (followedBy('=')) {
                emit(TokenKind::Operator, "==", tokenStart, 2);
            } else {
                emit(TokenKind::Assign, "=", tokenStart, 1);
            }
            continue;
        case '!':
            if (followedBy('=')) {
                emit(TokenKind::Operator, "!=", tokenStart, 2);
            } else {
                emit(TokenKind::Operator, "not", tokenStart, 1);
            }
            continue;
        case '&':
        case '|':
            if (followedBy(character)) {
                emit(TokenKind::Operator, character == '&' ? "and" : "or", tokenStart, 2);
                continue;
            }
            break;
        case '(':
            emit(TokenKind::LeftParen, "(", tokenStart, 1);
            continue;
        case ')':
            emit(TokenKind::RightParen, ")", tokenStart, 1);
            continue;
        case ',':
            emit(TokenKind::Comma, ",", tokenStart, 1);
            continue;
        case ';':
            emit(TokenKind::Separator, ";", tokenStart, 1);
            continue;
        default:
            break;
        }

        // UTF-8 aliases.
        struct Alias {
            std::string_view symbol;
            TokenKind kind;
            const char* text;
        };
        static constexpr Alias aliases[] = {
            {"×", TokenKind::Operator, "*"},
            {"÷", TokenKind::Operator, "/"},
            {"−", TokenKind::Operator, "-"},
            {"≤", TokenKind::Operator, "<="},
            {"≥", TokenKind::Operator, ">="},
            {"≠", TokenKind::Operator, "!="},
            {"π", TokenKind::Identifier, "pi"},
        };
        bool matched = false;
        for (const Alias& alias : aliases) {
            if (startsWith(source, cursor, alias.symbol)) {
                emit(alias.kind, alias.text, tokenStart, alias.symbol.size());
                matched = true;
                break;
            }
        }
        if (matched) {
            continue;
        }

        // The whole character, whose other bytes follow the first one in UTF-8.
        constexpr std::size_t mostBytesOfACharacter = 4;
        std::size_t characterEnd = tokenStart + 1;
        while (characterEnd < source.size() && characterEnd < tokenStart + mostBytesOfACharacter && (static_cast<unsigned char>(source[characterEnd]) & 0xC0) == 0x80) {
            ++characterEnd;
        }
        throw ExpressionError("unexpected character '" + Internal::readable(source.substr(tokenStart, characterEnd - tokenStart)) + "'", tokenStart);
    }
    return out;
}

namespace {

struct Frame {
    enum class Kind {
        Operator,
        Paren,
        Function,
        Conditional, // if(condition, then, else)
    } kind;
    Op op = Op::Add;
    std::string name;
    std::size_t position = 0;
    std::size_t argc = 0; // commas met by a function
    // The jump to patch: of an "and" or an "or", of the condition then of the first branch of an "if".
    std::size_t jumpIndex = 0;
};

int precedence(Op op) noexcept
{
    switch (op) {
    case Op::Or:
        return 1;
    case Op::And:
        return 2;
    case Op::Not:
        return 3;
    case Op::Less:
    case Op::LessOrEqual:
    case Op::Greater:
    case Op::GreaterOrEqual:
    case Op::Equal:
    case Op::NotEqual:
        return 4;
    case Op::Add:
    case Op::Subtract:
        return 5;
    case Op::Multiply:
    case Op::Divide:
    case Op::Modulo:
        return 6;
    case Op::Negate:
    case Op::Plus:
        return 7;
    case Op::Power:
        return 8;
    }
    return 0;
}

bool isUnary(Op op) noexcept { return op == Op::Negate || op == Op::Plus || op == Op::Not; }
bool rightAssociative(Op op) noexcept { return op == Op::Power || isUnary(op); }

Op binaryOp(std::string_view text) noexcept
{
    struct Named {
        std::string_view text;
        Op op;
    };
    static constexpr Named operators[] = {
        {"+", Op::Add},
        {"-", Op::Subtract},
        {"*", Op::Multiply},
        {"/", Op::Divide},
        {"%", Op::Modulo},
        {"^", Op::Power},
        {"<", Op::Less},
        {"<=", Op::LessOrEqual},
        {">", Op::Greater},
        {">=", Op::GreaterOrEqual},
        {"==", Op::Equal},
        {"!=", Op::NotEqual},
        {"and", Op::And},
        {"or", Op::Or},
    };
    for (const Named& named : operators) {
        if (named.text == text) {
            return named.op;
        }
    }
    return Op::Add;
}

bool isReservedName(std::string_view name) { return name == "if" || name == "true" || name == "false"; }

// The program of the tokens, which hold no "=".
Program compileTokens(std::span<const Token> tokens, std::size_t endPosition)
{
    if (tokens.empty()) {
        throw ExpressionError("empty expression", endPosition);
    }

    Program program;
    std::vector<Frame> stack;
    bool expectOperand = true;
    bool justOpenedFunction = false;

    auto emitOperator = [&](const Frame& frame) {
        if (frame.op == Op::And || frame.op == Op::Or) {
            // The right side is there: the jump of the left side lands after it.
            program.push_back({Instruction::Kind::RequireCondition, "", frame.op, 0, frame.position, 0});
            program[frame.jumpIndex].target = program.size();
            return;
        }
        program.push_back({isUnary(frame.op) ? Instruction::Kind::Unary : Instruction::Kind::Binary, "", frame.op, 0, frame.position, 0});
    };
    auto pushBinary = [&](Op op, std::size_t position) {
        while (!stack.empty() && stack.back().kind == Frame::Kind::Operator) {
            const Op top = stack.back().op;
            if (precedence(top) > precedence(op) || (precedence(top) == precedence(op) && !rightAssociative(op))) {
                emitOperator(stack.back());
                stack.pop_back();
            } else {
                break;
            }
        }
        Frame frame{Frame::Kind::Operator, op, "", position, 0, 0};
        if (op == Op::And || op == Op::Or) {
            frame.jumpIndex = program.size();
            program.push_back({op == Op::And ? Instruction::Kind::AndJump : Instruction::Kind::OrJump, "", op, 0, position, 0});
        }
        stack.push_back(std::move(frame));
    };
    auto implicitMultiply = [&](std::size_t position) {
        if (!expectOperand) {
            pushBinary(Op::Multiply, position);
            expectOperand = true;
        }
    };
    auto flushOperators = [&] {
        while (!stack.empty() && stack.back().kind == Frame::Kind::Operator) {
            emitOperator(stack.back());
            stack.pop_back();
        }
    };
    const auto wrongConditional = [](std::size_t position) -> ExpressionError {
        return ExpressionError("'if' expects 3 arguments: if(condition, then, else)", position);
    };

    for (std::size_t tokenIndex = 0; tokenIndex < tokens.size(); ++tokenIndex) {
        const Token& token = tokens[tokenIndex];
        const bool wasJustOpened = justOpenedFunction;
        justOpenedFunction = false;

        switch (token.kind) {
        case TokenKind::Number:
            // "1 000" is a mistake, not a product.
            if (tokenIndex > 0 && tokens[tokenIndex - 1].kind == TokenKind::Number) {
                throw ExpressionError("an operator is expected before '" + token.text + "': the digits of a number are written without spaces", token.position);
            }
            implicitMultiply(token.position);
            program.push_back({Instruction::Kind::Number, token.text, Op::Add, 0, token.position, 0});
            expectOperand = false;
            break;

        case TokenKind::Identifier:
            implicitMultiply(token.position);
            if (tokenIndex + 1 < tokens.size() && tokens[tokenIndex + 1].kind == TokenKind::LeftParen) {
                stack.push_back({token.text == "if" ? Frame::Kind::Conditional : Frame::Kind::Function, Op::Add, token.text, token.position, 0, 0});
                ++tokenIndex;
                expectOperand = true;
                justOpenedFunction = true;
            } else {
                if (token.text == "if") {
                    throw wrongConditional(token.position);
                }
                program.push_back({Instruction::Kind::Symbol, token.text, Op::Add, 0, token.position, 0});
                expectOperand = false;
            }
            break;

        case TokenKind::LeftParen:
            implicitMultiply(token.position);
            stack.push_back({Frame::Kind::Paren, Op::Add, "", token.position, 0, 0});
            expectOperand = true;
            break;

        case TokenKind::RightParen: {
            if (expectOperand) {
                // Only a call f() allows a closing parenthesis right after the opening one.
                if (!wasJustOpened) {
                    throw ExpressionError("operand expected before ')'", token.position);
                }
                const Frame frame = stack.back();
                stack.pop_back();
                if (frame.kind == Frame::Kind::Conditional) {
                    throw wrongConditional(frame.position);
                }
                program.push_back({Instruction::Kind::Call, frame.name, Op::Add, 0, frame.position, 0});
            } else {
                flushOperators();
                if (stack.empty()) {
                    throw ExpressionError("closing parenthesis without an opening one", token.position);
                }
                const Frame frame = stack.back();
                stack.pop_back();
                if (frame.kind == Frame::Kind::Function) {
                    program.push_back({Instruction::Kind::Call, frame.name, Op::Add, frame.argc + 1, frame.position, 0});
                } else if (frame.kind == Frame::Kind::Conditional) {
                    if (frame.argc != 2) {
                        throw wrongConditional(frame.position);
                    }
                    // The first branch jumps over the second one to here.
                    program[frame.jumpIndex].target = program.size();
                }
            }
            expectOperand = false;
            break;
        }

        case TokenKind::Comma: {
            if (expectOperand) {
                throw ExpressionError("operand expected before ','", token.position);
            }
            flushOperators();
            if (stack.empty() || (stack.back().kind != Frame::Kind::Function && stack.back().kind != Frame::Kind::Conditional)) {
                throw ExpressionError("comma outside a function call: decimals are written with a point, 3.14", token.position);
            }
            Frame& frame = stack.back();
            if (frame.kind == Frame::Kind::Conditional) {
                if (frame.argc == 0) {
                    // After the condition: skip the first branch when it is false.
                    frame.jumpIndex = program.size();
                    program.push_back({Instruction::Kind::JumpIfFalse, "", Op::Add, 0, frame.position, 0});
                } else if (frame.argc == 1) {
                    // After the first branch: skip the second one, where the false condition lands.
                    const std::size_t conditionJump = frame.jumpIndex;
                    frame.jumpIndex = program.size();
                    program.push_back({Instruction::Kind::Jump, "", Op::Add, 0, frame.position, 0});
                    program[conditionJump].target = program.size();
                } else {
                    throw wrongConditional(frame.position);
                }
            }
            ++frame.argc;
            expectOperand = true;
            break;
        }

        case TokenKind::Operator:
            if (expectOperand) {
                if (token.text == "+" || token.text == "-") {
                    stack.push_back({Frame::Kind::Operator, token.text == "-" ? Op::Negate : Op::Plus, "", token.position, 0, 0});
                } else if (token.text == "not") {
                    stack.push_back({Frame::Kind::Operator, Op::Not, "", token.position, 0, 0});
                } else {
                    throw ExpressionError("operand expected before '" + token.text + "'", token.position);
                }
            } else {
                if (token.text == "not") {
                    throw ExpressionError("'not' comes before a condition, not after a value", token.position);
                }
                pushBinary(binaryOp(token.text), token.position);
                expectOperand = true;
            }
            break;

        case TokenKind::Assign:
            throw ExpressionError("'=' gives a name to a value at the start of a line (x = 1/3); use == to compare", token.position);

        case TokenKind::Separator:
            throw ExpressionError("';' separates the statements of a line: one expression is expected here", token.position);
        }
    }

    if (expectOperand) {
        throw ExpressionError("incomplete expression: operand expected", endPosition);
    }
    flushOperators();
    if (!stack.empty()) {
        throw ExpressionError("unclosed parenthesis", stack.back().position);
    }
    return program;
}

std::string_view trimmedView(std::string_view text)
{
    while (!text.empty() && isSpace(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && isSpace(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

}

Program compile(std::string_view source)
{
    const std::vector<Token> tokens = tokenize(source);
    return compileTokens(tokens, tokens.empty() ? 0 : source.size());
}

namespace {

// The statement of `tokens`, which hold no ';' and end at `endPosition` of the source.
Statement statementOf(std::span<const Token> tokens, std::string_view source, std::size_t endPosition)
{
    const auto assign = std::find_if(tokens.begin(), tokens.end(), [](const Token& token) { return token.kind == TokenKind::Assign; });
    Statement statement;
    if (assign == tokens.end()) {
        if (!tokens.empty()) {
            statement.text = std::string(trimmedView(source.substr(tokens.front().position, endPosition - tokens.front().position)));
        }
        statement.program = compileTokens(tokens, tokens.empty() ? 0 : endPosition);
        return statement;
    }

    // name = expression, or name(parameter, ...) = expression.
    const std::span<const Token> left(tokens.data(), static_cast<std::size_t>(assign - tokens.begin()));
    const std::span<const Token> right(tokens.data() + left.size() + 1, tokens.size() - left.size() - 1);
    const auto wrongLeftSide = [&]() -> ExpressionError {
        return ExpressionError("'=' needs a name (x = 1/3) or a function (f(x) = x^2) on its left; use == to compare", assign->position);
    };
    if (left.empty() || left.front().kind != TokenKind::Identifier) {
        throw wrongLeftSide();
    }
    statement.name = left.front().text;
    if (isReservedName(statement.name)) {
        throw ExpressionError("'" + statement.name + "' cannot be given a value", left.front().position);
    }
    if (left.size() == 1) {
        statement.kind = Statement::Kind::Assignment;
    } else {
        statement.kind = Statement::Kind::FunctionDefinition;
        if (left.size() < 3 || left[1].kind != TokenKind::LeftParen || left.back().kind != TokenKind::RightParen) {
            throw wrongLeftSide();
        }
        // Parameters between the parentheses, separated by commas.
        for (std::size_t index = 2; index + 1 < left.size(); ++index) {
            const bool wantsName = index % 2 == 0;
            if (left[index].kind != (wantsName ? TokenKind::Identifier : TokenKind::Comma)) {
                throw wrongLeftSide();
            }
            if (!wantsName) {
                continue;
            }
            if (isReservedName(left[index].text) || std::find(statement.parameters.begin(), statement.parameters.end(), left[index].text) != statement.parameters.end()) {
                throw ExpressionError("'" + left[index].text + "' cannot be a parameter here", left[index].position);
            }
            statement.parameters.push_back(left[index].text);
        }
        if (left.size() > 3 && left[left.size() - 2].kind != TokenKind::Identifier) {
            throw wrongLeftSide();
        }
    }
    if (right.empty()) {
        throw ExpressionError("a value is expected after '='", endPosition);
    }
    statement.text = std::string(trimmedView(source.substr(right.front().position, endPosition - right.front().position)));
    statement.program = compileTokens(right, endPosition);
    return statement;
}

}

Statement parseStatement(std::string_view source)
{
    const std::vector<Token> tokens = tokenize(source);
    const auto separator = std::find_if(tokens.begin(), tokens.end(), [](const Token& token) { return token.kind == TokenKind::Separator; });
    if (separator != tokens.end()) {
        throw ExpressionError("';' separates the statements of a line: one statement is expected here", separator->position);
    }
    return statementOf(tokens, source, source.size());
}

std::vector<Statement> parseStatements(std::string_view source)
{
    const std::vector<Token> tokens = tokenize(source);
    std::vector<Statement> statements;
    bool hasSeparator = false;
    std::size_t first = 0;
    for (std::size_t index = 0; index <= tokens.size(); ++index) {
        const bool atEnd = index == tokens.size();
        if (!atEnd && tokens[index].kind != TokenKind::Separator) {
            continue;
        }
        hasSeparator = hasSeparator || !atEnd;
        const std::span<const Token> part(tokens.data() + first, index - first);
        if (!part.empty() || !hasSeparator) {
            statements.push_back(statementOf(part, source, atEnd ? source.size() : tokens[index].position));
        }
        first = index + 1;
    }
    return statements;
}

double DoubleTraits::parseNumber(std::string_view text, std::size_t position) const
{
    if (text.ends_with(')')) {
        constexpr std::int64_t digits = 40;
        return Rational(text).toDecimal(Precision::significantDigits(digits)).toDouble();
    }
    const std::optional<double> value = Internal::parseDouble(text);
    if (!value) {
        throw ExpressionError("invalid number '" + std::string(text) + "'", position);
    }
    return *value;
}

std::optional<double> DoubleTraits::symbol(std::string_view name) const
{
    if (name == "pi") {
        return std::numbers::pi;
    }
    if (name == "e" || name == "euler") {
        return std::numbers::e;
    }
    if (name == "tau") {
        return 2 * std::numbers::pi;
    }
    return std::nullopt;
}

double DoubleTraits::unary(Op op, const double& operand) const { return op == Op::Negate ? -operand : operand; }

double DoubleTraits::binary(Op op, const double& left, const double& right) const
{
    switch (op) {
    case Op::Add:
        return left + right;
    case Op::Subtract:
        return left - right;
    case Op::Multiply:
        return left * right;
    case Op::Divide:
        if (right == 0) {
            throw DivisionByZero("division by zero");
        }
        return left / right;
    case Op::Modulo:
        if (right == 0) {
            throw DivisionByZero("division by zero");
        }
        return std::fmod(left, right);
    case Op::Power:
        return std::pow(left, right);
    default:
        break;
    }
    throw std::logic_error("unexpected binary operator");
}

namespace {

struct DoubleFunction {
    std::string_view name;
    double (*function)(double);
};

constexpr DoubleFunction doubleFunctions[] = {
    {"sqrt", [](double x) { return std::sqrt(x); }},
    {"cbrt", [](double x) { return std::cbrt(x); }},
    {"exp", [](double x) { return std::exp(x); }},
    {"ln", [](double x) { return std::log(x); }},
    {"log", [](double x) { return std::log(x); }},
    {"log10", [](double x) { return std::log10(x); }},
    {"log2", [](double x) { return std::log2(x); }},
    {"sin", [](double x) { return std::sin(x); }},
    {"cos", [](double x) { return std::cos(x); }},
    {"tan", [](double x) { return std::tan(x); }},
    {"asin", [](double x) { return std::asin(x); }},
    {"acos", [](double x) { return std::acos(x); }},
    {"atan", [](double x) { return std::atan(x); }},
    {"sinh", [](double x) { return std::sinh(x); }},
    {"cosh", [](double x) { return std::cosh(x); }},
    {"tanh", [](double x) { return std::tanh(x); }},
    {"abs", [](double x) { return std::fabs(x); }},
    {"sign", [](double x) { return static_cast<double>((x > 0) - (x < 0)); }},
    {"floor", [](double x) { return std::floor(x); }},
    {"ceil", [](double x) { return std::ceil(x); }},
    {"trunc", [](double x) { return std::trunc(x); }},
    {"round", [](double x) { return std::round(x); }},
};

}

bool DoubleTraits::hasFunction(std::string_view name)
{
    if (name == "min" || name == "max" || name == "pow") {
        return true;
    }
    return std::any_of(std::begin(doubleFunctions), std::end(doubleFunctions), [&](const DoubleFunction& entry) { return entry.name == name; });
}

double DoubleTraits::call(std::string_view name, std::span<const double> args, std::size_t position) const
{
    auto require = [&](std::size_t count) {
        if (args.size() != count) {
            throw ExpressionError("'" + std::string(name) + "' expects " + std::to_string(count) + " argument(s)", position);
        }
    };
    if (name == "min" || name == "max") {
        if (args.empty()) {
            throw ExpressionError("'" + std::string(name) + "' expects at least 1 argument", position);
        }
        return name == "min" ? *std::min_element(args.begin(), args.end()) : *std::max_element(args.begin(), args.end());
    }
    if (name == "log" && args.size() == 2) {
        return std::log(args[0]) / std::log(args[1]);
    }
    if (name == "pow") {
        require(2);
        return std::pow(args[0], args[1]);
    }

    for (const DoubleFunction& entry : doubleFunctions) {
        if (entry.name == name) {
            require(1);
            return entry.function(args[0]);
        }
    }
    throw ExpressionError("unknown function '" + std::string(name) + "'", position);
}

}
