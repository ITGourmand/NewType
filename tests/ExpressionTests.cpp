#include "NewType/DecimalExpression.hpp"
#include "NewType/NewMath.hpp"

#include "tools/TestData.hpp"
#include "tools/Testing.hpp"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <string>

using namespace NewType;
using namespace NewType::Expressions;

namespace {

double doubleValueOf(std::string_view source)
{
    DoubleTraits traits;
    return evaluate(source, traits);
}

Decimal decimalValueOf(std::string_view source, std::int64_t digits = 50) { return evaluateToDecimal(source, digits); }

// The error message and its position, or "" when the expression is accepted.
std::string syntaxError(std::string_view source, std::size_t* position = nullptr)
{
    try {
        (void)compile(source);
    } catch (const ExpressionError& e) {
        if (position != nullptr) {
            *position = e.position();
        }
        return e.what();
    }
    return "";
}

}

TEST_CASE(expressionPrecedenceAndAssociativity)
{
    Testing::expectEqual(doubleValueOf("1+2*3"), 7.0);
    Testing::expectEqual(doubleValueOf("(1+2)*3"), 9.0);
    Testing::expectEqual(doubleValueOf("10-4-3"), 3.0); // left associative
    Testing::expectEqual(doubleValueOf("100/10/5"), 2.0);
    Testing::expectEqual(doubleValueOf("2^3^2"), 512.0); // right associative
    Testing::expectEqual(doubleValueOf("2**3"), 8.0);
    Testing::expectEqual(doubleValueOf("7%4"), 3.0);
    Testing::expectEqual(doubleValueOf("2+3*4^2/8"), 8.0);
    Testing::expectEqual(doubleValueOf("-2^2"), -4.0); // unary minus binds less than ^
    Testing::expectEqual(doubleValueOf("2^-3"), 0.125);
    Testing::expectEqual(doubleValueOf("2*-3"), -6.0);
    Testing::expectEqual(doubleValueOf("-(-3)"), 3.0);
    Testing::expectEqual(doubleValueOf("--3"), 3.0);
    Testing::expectEqual(doubleValueOf("+5"), 5.0);
    Testing::expectEqual(doubleValueOf("1 - -1"), 2.0);
    Testing::expectEqual(doubleValueOf("-2*-2"), 4.0);
    Testing::expectEqual(doubleValueOf("  3 +   4  "), 7.0);
}

TEST_CASE(expressionNumbersAndExponents)
{
    Testing::expectEqual(doubleValueOf("1.5e3"), 1500.0);
    Testing::expectEqual(doubleValueOf("2.5E+2"), 250.0);
    Testing::expectEqual(doubleValueOf("1e-2"), 0.01);
    Testing::expectEqual(doubleValueOf(".5"), 0.5);
    Testing::expectEqual(doubleValueOf("5."), 5.0);
    Testing::expectEqual(doubleValueOf("1e2+1"), 101.0);
}

TEST_CASE(expressionFunctions)
{
    Testing::expectEqual(doubleValueOf("sqrt(16)"), 4.0);
    Testing::expectEqual(doubleValueOf("max(1,5,3)"), 5.0);
    Testing::expectEqual(doubleValueOf("min(4, 2)"), 2.0);
    Testing::expectEqual(doubleValueOf("pow(2,10)"), 1024.0);
    Testing::expectEqual(doubleValueOf("max(min(1,2),sqrt(9))"), 3.0);
    Testing::expectNear(doubleValueOf("log(8,2)"), 3.0, 1e-12);
    Testing::expectNear(doubleValueOf("sin(pi/2)"), 1.0, 1e-12);
    Testing::expectEqual(doubleValueOf("abs(-3)*2"), 6.0);
    Testing::expectEqual(doubleValueOf("floor(2.7)+ceil(2.1)"), 5.0);
    Testing::expectEqual(doubleValueOf("SQRT(16)"), 4.0); // case insensitive
    Testing::expectNear(doubleValueOf("PI"), 3.14159265358979, 1e-12);
}

TEST_CASE(expressionImplicitMultiplication)
{
    Testing::expectNear(doubleValueOf("2pi"), 6.283185307179586, 1e-12);
    Testing::expectEqual(doubleValueOf("3(4+5)"), 27.0);
    Testing::expectEqual(doubleValueOf("(1+2)(3+4)"), 21.0);
    Testing::expectEqual(doubleValueOf("2sqrt(9)"), 6.0);
    Testing::expectEqual(doubleValueOf("2 (3)"), 6.0);
    Testing::expectNear(doubleValueOf("2e"), 5.43656365691809, 1e-12); // 2 e, not an incomplete exponent
    Testing::expectNear(doubleValueOf("1/2pi"), 1.5707963267948966, 1e-12); // (1/2) pi: same precedence as *
    Testing::expectEqual(doubleValueOf("-2(3)"), -6.0);
}

TEST_CASE(expressionUnicodeAliases)
{
    Testing::expectEqual(doubleValueOf("6×7"), 42.0);
    Testing::expectEqual(doubleValueOf("8÷2"), 4.0);
    Testing::expectEqual(doubleValueOf("5−2"), 3.0);
    Testing::expectNear(doubleValueOf("2π"), 6.283185307179586, 1e-12);
}

TEST_CASE(expressionCompilesToReversePolishNotation)
{
    const Program p = compile("1+2*3");
    Testing::expectEqual(p.size(), 5u);
    Testing::expectTrue(p[0].kind == Instruction::Kind::Number && p[0].text == "1", "p[0].kind == Instruction::Kind::Number && p[0].text == \"1\"");
    Testing::expectTrue(p[1].kind == Instruction::Kind::Number && p[1].text == "2", "p[1].kind == Instruction::Kind::Number && p[1].text == \"2\"");
    Testing::expectTrue(p[2].kind == Instruction::Kind::Number && p[2].text == "3", "p[2].kind == Instruction::Kind::Number && p[2].text == \"3\"");
    Testing::expectTrue(p[3].kind == Instruction::Kind::Binary && p[3].op == Op::Multiply, "p[3].kind == Instruction::Kind::Binary && p[3].op == Op::Multiply");
    Testing::expectTrue(p[4].kind == Instruction::Kind::Binary && p[4].op == Op::Add, "p[4].kind == Instruction::Kind::Binary && p[4].op == Op::Add");

    const Program call = compile("max(1, 2, 3)");
    Testing::expectEqual(call.size(), 4u);
    Testing::expectTrue(call[3].kind == Instruction::Kind::Call && call[3].text == "max" && call[3].argc == 3, "call[3].kind == Instruction::Kind::Call && call[3].text == \"max\" && call[3].argc == 3");
    Testing::expectTrue(compile("pi()")[0].argc == 0, "compile(\"pi()\")[0].argc == 0");
}

TEST_CASE(expressionSyntaxErrorsReportPosition)
{
    struct Case {
        const char* source;
        std::size_t position;
    };
    const Case cases[] = {
        {"1+", 2}, // missing operand, at the end
        {"(1+2", 0}, // unclosed parenthesis, at the opening one
        {"1+2)", 3}, // closing parenthesis without an opening one
        {"2 $ 3", 2}, // unexpected character
        {"1.2.3", 0}, // malformed number
        {"*3", 0}, // operator without a left operand
        {"1,2", 1}, // comma outside a call
        {"f(1,)", 4}, // missing argument
        {"()", 1}, // empty parentheses
        {"3 + * 4", 4},
        {"max(1,,2)", 6},
        {"x = 3", 2}, // a statement where an expression is expected
        {"1 == 2 = 3", 7},
        {"1; 2", 1}, // two statements where one expression is expected
        {"if 3", 0}, // if without its parentheses
        {"if(1 < 2, 3)", 0}, // if with two arguments
        {"if(1 < 2, 3, 4, 5)", 0},
        {"if()", 0},
        {"3 not 4", 2}, // not after a value
        {"1 & 2", 2}, // a single &
        {"1 | 2", 2},
        {"1 < ", 4},
        {"and 1", 0},
        {"1 or", 4},
        {"not", 3},
        {"(1 < 2", 0},
        {"1 =< 2", 2},
    };
    for (const auto& c : cases) {
        std::size_t position = 9999;
        const std::string message = syntaxError(c.source, &position);
        if (message.empty()) {
            Testing::expectEqual(std::string("accepted: ") + c.source, std::string("rejected"));
        } else {
            Testing::expectEqual(position, c.position);
            Testing::expectTrue(message.find("position " + std::to_string(c.position)) != std::string::npos, "message.find(\"position \" + std::to_string(c.position)) != std::string::npos");
        }
    }
    Testing::expectTrue(!syntaxError("").empty(), "!syntaxError(\"\").empty()");
    Testing::expectTrue(!syntaxError("   ").empty(), "!syntaxError(\" \").empty()");
}

namespace {

Result<double> resultOf(std::string_view source, const Environment<double>& names = {})
{
    DoubleTraits traits;
    return runProgram(compile(source), traits, names);
}

bool conditionOf(std::string_view source, const Environment<double>& names = {}) { return std::get<bool>(resultOf(source, names)); }

double numberOf(std::string_view source, const Environment<double>& names = {}) { return std::get<double>(resultOf(source, names)); }

// Runs the statements of a line like the calculator does, and gives the result of the last one.
Result<double> runLine(std::string_view line, Environment<double>& names)
{
    DoubleTraits traits;
    Result<double> last = 0.0;
    for (const Statement& statement : parseStatements(line)) {
        if (statement.kind == Statement::Kind::FunctionDefinition) {
            names.functions.insert_or_assign(statement.name, UserFunction<double>{statement.parameters, statement.program, statement.text});
            continue;
        }
        last = runProgram(statement.program, traits, names);
        if (statement.kind == Statement::Kind::Assignment) {
            names.variables.insert_or_assign(statement.name, last);
        }
    }
    return last;
}

std::size_t errorPositionOf(std::string_view line, Environment<double>& names)
{
    try {
        (void)runLine(line, names);
    } catch (const ExpressionError& error) {
        return error.position();
    }
    return 9999;
}

}

TEST_CASE(numbersWithSpacesAreMistakesNotProducts)
{
    // "1 000" as a product would be 0. The last ones hold the spaces of word processors.
    for (const char* text : {"1 000", "2 3", "12 345.678", "1/3 000", "sqrt(1 000)", "1\u00A0000", "1\u202F000\u202F000", "1\u2009000"}) {
        Testing::expectThrows<ExpressionError>([&] { (void)resultOf(text); }, text);
    }
    Testing::expectEqual(doubleValueOf("1\u00A0+\u00A02\u202F*\u20093"), 7.0);
    try {
        (void)resultOf("1 + 1 000");
        Testing::fail("1 + 1 000 is refused");
    } catch (const ExpressionError& error) {
        Testing::expectEqual(error.position(), std::size_t{6});
        Testing::expectEqual(error.reason(), std::string("an operator is expected before '000': the digits of a number are written without spaces"));
    }
}

TEST_CASE(repeatingDecimalsAreNumbers)
{
    Testing::expectNear(doubleValueOf("0.(3)"), 1.0 / 3, 1e-16);
    Testing::expectNear(doubleValueOf("0.1(6)"), 1.0 / 6, 1e-16);
    Testing::expectNear(doubleValueOf("-1.2(34) * 2"), -2.4686868686868687, 1e-15);
    Testing::expectEqual(doubleValueOf("0.(9)"), 1.0);
    Testing::expectNear(doubleValueOf(".(142857)*7 + 0.5(0)"), 1.5, 1e-15);
    // A point and digits alone in the parentheses, without a space: everything else is a product.
    Testing::expectEqual(doubleValueOf("2(3)"), 6.0);
    Testing::expectEqual(doubleValueOf("2.5 (4)"), 10.0);
    Testing::expectEqual(doubleValueOf("2.5(4 + 0)"), 10.0);
    Testing::expectEqual(doubleValueOf("2.5(+4)"), 10.0);
    Testing::expectEqual(doubleValueOf("0.5(2)(2)"), 1.0444444444444445); // 0.5222... * 2
    for (const char* text : {"0.()", "0.(", "0.(3", "0.(3)5", "0.(3).5", "0.(3)e2"}) {
        Testing::expectThrows<ExpressionError>([&] { (void)resultOf(text); }, text);
    }
}

TEST_CASE(expressionComparisonsGiveConditions)
{
    Testing::expectTrue(conditionOf("1 < 2"), "1 < 2");
    Testing::expectTrue(!conditionOf("2 < 2"), "2 < 2");
    Testing::expectTrue(conditionOf("2 <= 2"), "2 <= 2");
    Testing::expectTrue(conditionOf("3 > 2"), "3 > 2");
    Testing::expectTrue(conditionOf("2 >= 2"), "2 >= 2");
    Testing::expectTrue(conditionOf("2 == 2"), "2 == 2");
    Testing::expectTrue(conditionOf("2 != 3"), "2 != 3");
    Testing::expectTrue(conditionOf("1 ≤ 2"), "1 ≤ 2");
    Testing::expectTrue(conditionOf("3 ≥ 2"), "3 ≥ 2");
    Testing::expectTrue(conditionOf("3 ≠ 2"), "3 ≠ 2");
    // Arithmetic binds tighter than the comparisons, on both sides.
    Testing::expectTrue(conditionOf("1 + 2 * 3 == 7"), "1 + 2 * 3 == 7");
    Testing::expectTrue(conditionOf("-2^2 < 2 - 5 + 1/2"), "-2^2 < 2 - 5 + 1/2");
    Testing::expectTrue(conditionOf("2 (3) == 6"), "2 (3) == 6");
    Testing::expectTrue(conditionOf("max(1, 2) >= min(2, 3)"), "max(1, 2) >= min(2, 3)");
    Testing::expectTrue(conditionOf("true"), "true");
    Testing::expectTrue(!conditionOf("false"), "false");
    Testing::expectTrue(conditionOf("TRUE != False"), "TRUE != False");
    Testing::expectTrue(conditionOf("(1 < 2) == (3 < 4)"), "(1 < 2) == (3 < 4)");
    Testing::expectTrue(conditionOf("(1 < 2) != (4 < 3)"), "(1 < 2) != (4 < 3)");
    Testing::expectThrows<ExpressionError>([] { (void)resultOf("1 < 2 < 3"); }, "1 < 2 < 3");
    Testing::expectThrows<ExpressionError>([] { (void)resultOf("(1 < 2) == 1"); }, "(1 < 2) == 1");
    Testing::expectThrows<ExpressionError>([] { (void)resultOf("true < false"); }, "true < false");
    Testing::expectThrows<ExpressionError>([] { (void)resultOf("true + 1"); }, "true + 1");
    Testing::expectThrows<ExpressionError>([] { (void)resultOf("-true"); }, "-true");
    Testing::expectThrows<ExpressionError>([] { (void)resultOf("sqrt(true)"); }, "sqrt(true)");
    Testing::expectThrows<ExpressionError>([] { (void)doubleValueOf("1 < 2"); }, "a condition where a number is asked");
}

TEST_CASE(expressionConditionsCombineFromTheLoosestToTheTightest)
{
    // or < and < not < comparisons.
    Testing::expectTrue(conditionOf("true or false and false"), "true or (false and false)");
    Testing::expectTrue(!conditionOf("(true or false) and false"), "(true or false) and false");
    Testing::expectTrue(conditionOf("not false and true"), "(not false) and true");
    Testing::expectTrue(conditionOf("not (false and true)"), "not (false and true)");
    Testing::expectTrue(!conditionOf("not 1 < 2"), "not (1 < 2)");
    Testing::expectTrue(conditionOf("not 1 < 2 or 3 < 4"), "(not (1 < 2)) or (3 < 4)");
    Testing::expectTrue(conditionOf("not not true"), "not not true");
    Testing::expectTrue(conditionOf("!false && !(1 > 2) || false"), "the symbols");
    Testing::expectTrue(conditionOf("1 < 2 and 2 < 3 and 3 < 4"), "a chain of and");
    Testing::expectTrue(conditionOf("1 > 2 or 2 > 3 or 3 < 4"), "a chain of or");
    Testing::expectTrue(!conditionOf("1 > 2 or 2 > 3 or 3 > 4"), "a chain of or, all false");
    Testing::expectTrue(conditionOf("1 < 2 AND NOT 2 < 1 OR false"), "capital letters");
    for (int bits = 0; bits < 8; ++bits) {
        const bool a = (bits & 1) != 0;
        const bool b = (bits & 2) != 0;
        const bool c = (bits & 4) != 0;
        Environment<double> names;
        names.variables.emplace("a", a);
        names.variables.emplace("b", b);
        names.variables.emplace("c", c);
        Testing::expectEqual(conditionOf("a or b and c", names), a || (b && c));
        Testing::expectEqual(conditionOf("a and b or c", names), (a && b) || c);
        Testing::expectEqual(conditionOf("not a or b and not c", names), !a || (b && !c));
        Testing::expectEqual(conditionOf("not (a or b) and c", names), !(a || b) && c);
        Testing::expectEqual(conditionOf("a == b or b != c", names), a == b || b != c);
        Testing::expectEqual(conditionOf("(a or b) and (b or c) and (a or c)", names), (a || b) && (b || c) && (a || c));
        Testing::expectEqual(numberOf("if(a, if(b, 1, 2), if(c, 3, 4))", names), a ? (b ? 1.0 : 2.0) : (c ? 3.0 : 4.0));
        Testing::expectEqual(numberOf("if(a and b, 10, 20) + if(b or c, 1, 2)", names), (a && b ? 10.0 : 20.0) + (b || c ? 1.0 : 2.0));
    }
    Testing::expectThrows<ExpressionError>([] { (void)resultOf("1 and true"); }, "a number on the left of and");
    Testing::expectThrows<ExpressionError>([] { (void)resultOf("true and 1"); }, "a number on the right of and");
    Testing::expectThrows<ExpressionError>([] { (void)resultOf("false or 1"); }, "a number on the right of or");
    Testing::expectThrows<ExpressionError>([] { (void)resultOf("not 1"); }, "not of a number");
}

TEST_CASE(expressionConditionsOnlyComputeWhatTheyNeed)
{
    Testing::expectTrue(!conditionOf("1 > 2 and 1/0 > 1"), "and stops at the first false");
    Testing::expectTrue(conditionOf("1 < 2 or 1/0 > 1"), "or stops at the first true");
    Testing::expectTrue(conditionOf("1 < 2 or nosuchfunction(1) > 1"), "the side skipped is not looked up");
    Testing::expectThrows<std::domain_error>([] { (void)resultOf("1 < 2 and 1/0 > 1"); }, "the right side of and when the left one is true");
    Testing::expectThrows<std::domain_error>([] { (void)resultOf("1 > 2 or 1/0 > 1"); }, "the right side of or when the left one is false");
    Testing::expectEqual(numberOf("if(1 < 2, 10, 1/0)"), 10.0);
    Testing::expectEqual(numberOf("if(1 > 2, 1/0, 20)"), 20.0);
    Testing::expectEqual(numberOf("if(true, 1, 2) + if(false, 10, 20) * 2"), 41.0);
    Testing::expectEqual(numberOf("2 if(true, 3, 4)"), 6.0);
    Testing::expectEqual(numberOf("if(true, 3, 4)^2"), 9.0);
    Testing::expectEqual(numberOf("-if(false, 3, 4)"), -4.0);
    Testing::expectEqual(numberOf("max(if(true, 1, 2), if(false, 3, 4))"), 4.0);
    Testing::expectEqual(numberOf("IF(1 < 2, 1, 2)"), 1.0);
    Testing::expectTrue(conditionOf("if(1 < 2, 3 < 4, 1/0 > 1)"), "the branches may be conditions");
    Testing::expectThrows<std::domain_error>([] { (void)resultOf("if(1 < 2, 1/0, 20)"); }, "the branch taken is computed");
    Testing::expectThrows<ExpressionError>([] { (void)resultOf("if(1, 2, 3)"); }, "a number as the condition");
    Testing::expectThrows<ExpressionError>([] { (void)resultOf("if(1 < 2, 3 < 4, 5) + 1"); }, "a condition used as a number");

    // "and" jumps over its right side to the instruction after it, where the left condition is the result.
    const Program both = compile("1 < 2 and 3 < 4");
    Testing::expectEqual(both.size(), 8u);
    Testing::expectTrue(both[3].kind == Instruction::Kind::AndJump && both[3].target == 8, "the jump of and");
    Testing::expectTrue(both[7].kind == Instruction::Kind::RequireCondition, "the right side must be a condition");
    const Program choice = compile("if(1 < 2, 3, 4)");
    Testing::expectEqual(choice.size(), 7u);
    Testing::expectTrue(choice[3].kind == Instruction::Kind::JumpIfFalse && choice[3].target == 6, "a false condition lands on the second branch");
    Testing::expectTrue(choice[5].kind == Instruction::Kind::Jump && choice[5].target == 7, "the first branch jumps over the second one");
}

TEST_CASE(expressionStatementsGiveNamesToValuesAndFunctions)
{
    const Statement plain = parseStatement("  1/3 + x  ");
    Testing::expectTrue(plain.kind == Statement::Kind::Expression && plain.name.empty() && plain.text == "1/3 + x", "an expression");
    const Statement assignment = parseStatement(" Total = 2 * (3 + 4) ");
    Testing::expectTrue(assignment.kind == Statement::Kind::Assignment && assignment.name == "total" && assignment.text == "2 * (3 + 4)", "an assignment");
    const Statement condition = parseStatement("ok = x == 3");
    Testing::expectTrue(condition.kind == Statement::Kind::Assignment && condition.name == "ok" && condition.text == "x == 3", "a condition given a name");
    const Statement function = parseStatement("Area(Width, height) = width * height");
    Testing::expectTrue(function.kind == Statement::Kind::FunctionDefinition && function.name == "area", "a function");
    Testing::expectTrue(function.parameters == std::vector<std::string>{"width", "height"} && function.text == "width * height", "its parameters and its text");
    const Statement constant = parseStatement("seven() = 7");
    Testing::expectTrue(constant.kind == Statement::Kind::FunctionDefinition && constant.parameters.empty(), "a function without parameters");

    const std::vector<Statement> several = parseStatements("x = 2; f(n) = n + x ;; f(3) ; ");
    Testing::expectEqual(several.size(), 3u);
    Testing::expectTrue(several[0].kind == Statement::Kind::Assignment && several[0].text == "2", "the first statement");
    Testing::expectTrue(several[1].kind == Statement::Kind::FunctionDefinition && several[1].text == "n + x", "the second statement");
    Testing::expectTrue(several[2].kind == Statement::Kind::Expression && several[2].text == "f(3)", "the third statement");
    Testing::expectEqual(parseStatements(";;").size(), 0u);
    Testing::expectEqual(parseStatements("1").size(), 1u);
    Testing::expectThrows<ExpressionError>([] { (void)parseStatements(""); }, "an empty line");
    Testing::expectThrows<ExpressionError>([] { (void)parseStatement("1; 2"); }, "two statements where one is expected");

    struct Case {
        const char* source;
        std::size_t position;
    };
    const Case cases[] = {
        {"= 3", 0},
        {"2 = 3", 2},
        {"x + 1 = 3", 6},
        {"f(2) = 3", 5},
        {"f(x,) = 3", 6},
        {"f(,x) = 3", 6},
        {"f(x y) = 3", 7},
        {"f(x, x) = 3", 5},
        {"f(x)(y) = 3", 8},
        {"f x = 3", 4},
        {"(x) = 3", 4},
        {"x = ", 4},
        {"x = y = 3", 6},
        {"if = 3", 0},
        {"true = 3", 0},
        {"f(true) = 3", 2},
        {"f(if) = 3", 2},
        {"x = 1 +", 7},
        {"1; x = ; 2", 7},
        {"1; 2 +; 3", 6},
        {"1; (2; 3", 3},
    };
    for (const Case& oneCase : cases) {
        std::size_t position = 9999;
        try {
            (void)parseStatements(oneCase.source);
        } catch (const ExpressionError& error) {
            position = error.position();
        }
        if (position != oneCase.position) {
            Testing::expectEqual(std::string(oneCase.source) + " at " + std::to_string(position), std::string(oneCase.source) + " at " + std::to_string(oneCase.position));
        }
    }
}

TEST_CASE(expressionUserFunctionsCallEachOther)
{
    Environment<double> names;
    Testing::expectEqual(std::get<double>(runLine("x = 3; y = x^2; x + y", names)), 12.0);
    Testing::expectEqual(std::get<double>(runLine("square(a) = a * a; cube(a) = a * square(a); cube(x) + square(y)", names)), 108.0);
    Testing::expectEqual(std::get<double>(runLine("fact(n) = if(n <= 1, 1, n * fact(n - 1)); fact(10)", names)), 3628800.0);
    Testing::expectEqual(std::get<double>(runLine("fib(n) = if(n < 2, n, fib(n - 1) + fib(n - 2)); fib(20)", names)), 6765.0);
    Testing::expectEqual(std::get<double>(runLine("even(n) = if(n == 0, 1, odd(n - 1)); odd(n) = if(n == 0, 0, even(n - 1)); even(10) + 10 odd(7)", names)), 11.0);
    Testing::expectEqual(std::get<double>(runLine("gcd(a, b) = if(b == 0, a, gcd(b, a % b)); gcd(1071, 462)", names)), 21.0);
    Testing::expectEqual(std::get<double>(runLine("seven() = 7; seven() + seven()", names)), 14.0);
    Testing::expectTrue(std::get<bool>(runLine("between(v, low, high) = low <= v and v <= high; between(x, 1, 5) and not between(y, 1, 5)", names)), "a function that gives a condition");
    Testing::expectEqual(std::get<double>(runLine("pick(c, a, b) = if(c, a, b); pick(x > 2, 10, 20)", names)), 10.0);
    // The parameters hide the names of the same spelling, and only inside the function.
    Testing::expectEqual(std::get<double>(runLine("shadow(x) = x + y; shadow(100)", names)), 109.0);
    Testing::expectEqual(std::get<double>(runLine("x", names)), 3.0);
    Testing::expectEqual(std::get<double>(runLine("euler(e) = e + pi; euler(1)", names)) > 4.14, true);
    // A function sees the values and the functions of the time of the call.
    Testing::expectEqual(std::get<double>(runLine("later(a) = helper(a) + z; helper(a) = 2a; z = 1; later(5)", names)), 11.0);
    Testing::expectEqual(std::get<double>(runLine("z = 2; later(5)", names)), 12.0);
    // The deepest chain of calls allowed, and one more.
    Testing::expectEqual(std::get<double>(runLine("count(n) = if(n == 0, 0, 1 + count(n - 1)); count(" + std::to_string(deepestRecursion - 1) + ")", names)), static_cast<double>(deepestRecursion - 1));
    Testing::expectThrows<ExpressionError>([&] { (void)runLine("count(" + std::to_string(deepestRecursion) + ")", names); }, "one call too many");
    Testing::expectThrows<ExpressionError>([&] { (void)runLine("forever(n) = forever(n + 1); forever(0)", names); }, "a function that never ends");
    Testing::expectEqual(errorPositionOf("1 + forever(0)", names), 4u);
    Testing::expectThrows<ExpressionError>([&] { (void)runLine("ping(n) = pong(n); pong(n) = 1 + ping(n); ping(0)", names); }, "two functions that never end");
    // The arguments of the calls in progress stay apart, however the calls are combined.
    Testing::expectEqual(std::get<double>(runLine("ackermann(m, n) = if(m == 0, n + 1, if(n == 0, ackermann(m - 1, 1), ackermann(m - 1, ackermann(m, n - 1)))); ackermann(2, 9)", names)), 21.0);
    Testing::expectEqual(std::get<double>(runLine("swap(a, b, n) = if(n == 0, 10a + b, swap(b, a, n - 1)); swap(1, 2, 7) + 100 swap(1, 2, 8) + swap(swap(1, 2, 0), 3, 0)", names)), 1344.0);
    Testing::expectEqual(std::get<double>(runLine("depth(n) = if(n == 0, seven(), max(depth(n - 1), min(n, depth(n - 1)))); depth(10)", names)), 7.0);
    Testing::expectThrows<ExpressionError>([&] { (void)runLine("square(1, 2)", names); }, "too many arguments");
    Testing::expectThrows<ExpressionError>([&] { (void)runLine("square()", names); }, "too few arguments");
    Testing::expectThrows<ExpressionError>([&] { (void)runLine("square(1 < 2)", names); }, "a condition where the body wants a number");
    Testing::expectThrows<ExpressionError>([&] { (void)runLine("undefined(1)", names); }, "a function that was never defined");
    Testing::expectThrows<ExpressionError>([&] { (void)runLine("broken(a) = a + missing; broken(1)", names); }, "a name that is not defined when the function runs");
    Testing::expectEqual(errorPositionOf("x(3)", names), 0u);
    Testing::expectEqual(errorPositionOf("1 + pi(3)", names), 4u);
    // An error inside a function is found at its call, and says where it comes from.
    Testing::expectEqual(errorPositionOf("usesvalue(v) = v(2); usesvalue(1)", names), 21u);
    Testing::expectEqual(errorPositionOf("inner(a) = a + missing; outer(b) = 1000 + inner(b); 1 + outer(2)", names), 56u);
    try {
        (void)runLine("outer(2)", names);
        Testing::expectTrue(false, "outer(2) has an unknown name");
    } catch (const ExpressionError& error) {
        Testing::expectEqual(error.reason(), std::string("in inner(): unknown symbol 'missing'"));
        Testing::expectEqual(std::string(error.what()), std::string("position 0: in inner(): unknown symbol 'missing'"));
    }
    Testing::expectEqual(errorPositionOf("1 + missing", names), 4u);
    Testing::expectEqual(errorPositionOf("2 * (true + 1)", names), 10u);
    Testing::expectEqual(errorPositionOf("1 < 2 and 3", names), 6u);
    // The functions of the language keep their meaning when a value takes their name.
    Testing::expectEqual(std::get<double>(runLine("sqrt = 5; sqrt(16) + sqrt", names)), 9.0);
}

TEST_CASE(expressionLongConditionsDoNotOverflowTheStack)
{
    std::string chain = "true";
    for (int index = 0; index < 50000; ++index) {
        chain += index % 2 == 0 ? " and 1 < 2" : " or 2 < 1";
    }
    Testing::expectTrue(conditionOf(chain), "a chain of 50000 and / or");
    std::string negations;
    for (int index = 0; index < 100001; ++index) {
        negations += "not ";
    }
    Testing::expectTrue(!conditionOf(negations + "true"), "100001 not");
    const std::size_t depth = 20000;
    std::string nested;
    for (std::size_t index = 0; index < depth; ++index) {
        nested += "if(true, ";
    }
    nested += "7";
    for (std::size_t index = 0; index < depth; ++index) {
        nested += ", 0)";
    }
    Testing::expectEqual(numberOf(nested), 7.0);
}

TEST_CASE(expressionRuntimeErrors)
{
    Testing::expectThrows<ExpressionError>([&] { (void)(doubleValueOf("foo(1)")); }, "doubleValueOf(\"foo(1)\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(doubleValueOf("pi()")); }, "doubleValueOf(\"pi()\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(doubleValueOf("sin()")); }, "doubleValueOf(\"sin()\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(doubleValueOf("sin(1,2)")); }, "doubleValueOf(\"sin(1,2)\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(doubleValueOf("unknownconstant + 1")); }, "doubleValueOf(\"unknownconstant + 1\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(doubleValueOf("1/0")); }, "doubleValueOf(\"1/0\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(doubleValueOf("5%0")); }, "doubleValueOf(\"5%0\")");
}

TEST_CASE(expressionDeepNestingDoesNotOverflowTheStack)
{
    const std::size_t depth = 200000;
    const std::string nested = std::string(depth, '(') + "1" + std::string(depth, ')');
    Testing::expectEqual(doubleValueOf(nested), 1.0);
    std::string sum = "0";
    for (int i = 0; i < 100000; ++i) {
        sum += "+1";
    }
    Testing::expectEqual(doubleValueOf(sum), 100000.0);
    std::string unary(100000, '-');
    Testing::expectEqual(doubleValueOf(unary + "1"), 1.0);
}

TEST_CASE(decimalExpressionExactArithmetic)
{
    Testing::expectEqual(decimalValueOf("0.1+0.2").toString(), std::string("0.3"));
    Testing::expectEqual(decimalValueOf("2^100").toString(), std::string("1267650600228229401496703205376"));
    Testing::expectEqual(decimalValueOf("123456789*987654321").toString(), std::string("121932631112635269"));
    Testing::expectEqual(decimalValueOf("(1+2)*(3+4)/7").toString(), std::string("3"));
    Testing::expectEqual(decimalValueOf("2^-3").toString(), std::string("0.125"));
    Testing::expectEqual(decimalValueOf("-2^2").toString(), std::string("-4"));
    Testing::expectEqual(decimalValueOf("10 % 3").toString(), std::string("1"));
    Testing::expectEqual(decimalValueOf("-7 % 3").toString(), std::string("-1"));
    Testing::expectEqual(decimalValueOf("7.5 % 2").toString(), std::string("1.5"));
    Testing::expectEqual(decimalValueOf("1e30 + 1").toString(), "1" + std::string(29, '0') + "1");
}

TEST_CASE(decimalExpressionPrecisionControl)
{
    Testing::expectEqual(decimalValueOf("1/3").toString(), "0." + std::string(50, '3'));
    Testing::expectEqual(decimalValueOf("1/3", 10).toString(), std::string("0.3333333333"));
    Testing::expectEqual(decimalValueOf("1/3", 100).toString(), "0." + std::string(100, '3'));
    Testing::expectEqual(decimalValueOf("pi", 20).toString(), std::string("3.1415926535897932385"));
    Testing::expectEqual(decimalValueOf("e", 10).toString(), std::string("2.718281828"));
    Testing::expectThrows<std::invalid_argument>([&] { (void)(decimalValueOf("1/3", 0)); }, "decimalValueOf(\"1/3\", 0)");
}

TEST_CASE(decimalExpressionFunctionsAndConstants)
{
    Testing::expectTrue(decimalValueOf("sqrt(2)") == Math::sqrt(Decimal(2)), "decimalValueOf(\"sqrt(2)\") == Math::sqrt(Decimal(2))");
    Testing::expectTrue(decimalValueOf("2^0.5") == Math::sqrt(Decimal(2)) || Math::abs(decimalValueOf("2^0.5") - decimalValueOf("sqrt(2)")) < Decimal("1e-48"), "decimalValueOf(\"2^0.5\") == Math::sqrt(Decimal(2)) || Math::abs(decimalValueOf(\"2^0.5\") - decimalValueOf(\"sqrt(2)\")) < Decimal(\"1e-48\")");
    Testing::expectTrue(Math::abs(decimalValueOf("sqrt(2)^2") - Decimal(2)) < Decimal("1e-48"), "Math::abs(decimalValueOf(\"sqrt(2)^2\") - Decimal(2)) < Decimal(\"1e-48\")");
    Testing::expectTrue(Math::abs(decimalValueOf("sin(pi/6)") - Decimal("0.5")) < Decimal("1e-48"), "Math::abs(decimalValueOf(\"sin(pi/6)\") - Decimal(\"0.5\")) < Decimal(\"1e-48\")");
    Testing::expectTrue(Math::abs(decimalValueOf("cos(pi)") + Decimal(1)) < Decimal("1e-48"), "Math::abs(decimalValueOf(\"cos(pi)\") + Decimal(1)) < Decimal(\"1e-48\")");
    Testing::expectTrue(decimalValueOf("exp(1)") == decimalValueOf("e"), "decimalValueOf(\"exp(1)\") == decimalValueOf(\"e\")");
    Testing::expectTrue(Math::abs(decimalValueOf("ln(e)") - Decimal(1)) < Decimal("1e-48"), "Math::abs(decimalValueOf(\"ln(e)\") - Decimal(1)) < Decimal(\"1e-48\")");
    Testing::expectTrue(Math::abs(decimalValueOf("tau") - decimalValueOf("2*pi")) < Decimal("1e-48"), "Math::abs(decimalValueOf(\"tau\") - decimalValueOf(\"2*pi\")) < Decimal(\"1e-48\")");
    Testing::expectTrue(decimalValueOf("euler") == decimalValueOf("e"), "decimalValueOf(\"euler\") == decimalValueOf(\"e\")");
    Testing::expectEqual(decimalValueOf("log(8, 2)").toString(), std::string("3"));
    Testing::expectEqual(decimalValueOf("log10(1000)").toString(), std::string("3"));
    Testing::expectEqual(decimalValueOf("pow(2, 10)").toString(), std::string("1024"));
    Testing::expectEqual(decimalValueOf("max(1, 2.5, 2)").toString(), std::string("2.5"));
    Testing::expectEqual(decimalValueOf("min(3, -1, 2)").toString(), std::string("-1"));
    Testing::expectEqual(decimalValueOf("abs(-3.5)").toString(), std::string("3.5"));
    Testing::expectEqual(decimalValueOf("floor(-2.5)").toString(), std::string("-3"));
    Testing::expectEqual(decimalValueOf("ceil(2.1)").toString(), std::string("3"));
    Testing::expectEqual(decimalValueOf("trunc(-2.9)").toString(), std::string("-2"));
    Testing::expectEqual(decimalValueOf("round(2.5)").toString(), std::string("3"));
    Testing::expectEqual(decimalValueOf("round(2.567, 2)").toString(), std::string("2.57"));
    Testing::expectEqual(decimalValueOf("round(1234.5, -2)").toString(), std::string("1200"));
    Testing::expectEqual(decimalValueOf("sign(-9)").toString(), std::string("-1"));
    Testing::expectEqual(decimalValueOf("2pi").toString(), (Math::pi(50) * Decimal(2)).toString());
}

TEST_CASE(decimalExpressionErrorsPropagateWithTheRightType)
{
    Testing::expectThrows<std::domain_error>([&] { (void)(decimalValueOf("1/0")); }, "decimalValueOf(\"1/0\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(decimalValueOf("sqrt(-1)")); }, "decimalValueOf(\"sqrt(-1)\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(decimalValueOf("ln(0)")); }, "decimalValueOf(\"ln(0)\")");
    Testing::expectThrows<std::domain_error>([&] { (void)(decimalValueOf("0^-1")); }, "decimalValueOf(\"0^-1\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(decimalValueOf("sin(1, 2)")); }, "decimalValueOf(\"sin(1, 2)\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(decimalValueOf("nosuchfunction(1)")); }, "decimalValueOf(\"nosuchfunction(1)\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(decimalValueOf("1e99999999999999999999")); }, "decimalValueOf(\"1e99999999999999999999\")");
    Testing::expectThrows<ExpressionError>([&] { (void)(decimalValueOf("max()")); }, "decimalValueOf(\"max()\")");
    try {
        (void)decimalValueOf("3 + foo(2)");
        Testing::expectTrue(false, "false");
    } catch (const ExpressionError& e) {
        Testing::expectEqual(e.position(), 4u);
    }
}

TEST_CASE(decimalExpressionAstronomicalValuesAreCheap)
{
    Testing::expectTrue(decimalValueOf("1e1000000000 * 1e1000000000 / 1e1000000000") == Decimal("1e1000000000"), "decimalValueOf(\"1e1000000000 * 1e1000000000 / 1e1000000000\") == Decimal(\"1e1000000000\")");
    Testing::expectEqual(decimalValueOf("10^1000000000").leadingDigitExponent(), 1000000000);
    Testing::expectEqual(decimalValueOf("(10^1000000000 + 1) - 10^1000000000").toString(), std::string("1"));
}

TEST_CASE(decimalExpressionConversionToOtherTypes)
{
    Testing::expectEqual(evaluateAs<Integer>("7/2").toString(), std::string("3"));
    Testing::expectEqual(evaluateAs<Integer>("-7/2").toString(), std::string("-3"));
    Testing::expectEqual(evaluateAs<Fractional>("5.25").toString(), std::string("0.25"));
    Testing::expectEqual(evaluateAs<Decimal>("1/4").toString(), std::string("0.25"));
    Testing::expectEqual(evaluateAs<double>("1+2*3"), 7.0);
}

TEST_CASE(decimalExpressionLongExpressionsAreLinear)
{
    std::string sum = "0";
    for (int i = 1; i <= 20000; ++i) {
        sum += "+" + std::to_string(i);
    }
    Testing::expectEqual(decimalValueOf(sum).toString(), std::string("200010000"));
    std::string product = "1";
    for (int i = 1; i <= 300; ++i) {
        product += "*" + std::to_string(i);
    }
    Testing::expectEqual(decimalValueOf(product).significantDigitCount() > 0, true);
    Testing::expectEqual(decimalValueOf(product).toString().size(), 615u); // 300! has 615 digits
}

// tests/data/DecimalExpressions.txt: 3500 random expressions with parentheses, unary minus, %, ** and divisions to
// 50 digits, evaluated by Python's ast parser with exact decimal arithmetic (tests/tools/GenerateExpressions.py).
TEST_CASE(decimalExpressionMatchesPythonAstOracle)
{
    const std::vector<Testing::DataLine> lines = Testing::readTestData("DecimalExpressions.txt");
    Testing::MismatchReport mismatches;
    for (const Testing::DataLine& line : lines) {
        const std::size_t tab = line.text.find('\t');
        const std::string expected = line.text.substr(0, tab);
        const std::string expression = line.text.substr(tab + 1);
        std::string actual;
        try {
            actual = decimalValueOf(expression).toString();
        } catch (const std::exception& error) {
            actual = std::string("exception: ") + error.what();
        }
        if (actual != expected) {
            mismatches.record(line, actual, expected);
        }
    }
    Testing::expectTrue(lines.size() >= 3000, "the whole reference file was read");
    mismatches.expectNone();
}
