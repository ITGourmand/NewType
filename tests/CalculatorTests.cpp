#include "NewType/Calculator.hpp"

#include "tools/Testing.hpp"

#include <algorithm>
#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>

using namespace NewType;

namespace {

struct ExecutedLine {
    CommandOutcome outcome;
    std::string output;
    std::string errors;
};

ExecutedLine execute(Calculator& calculator, std::string_view line)
{
    std::ostringstream output;
    std::ostringstream errors;
    const CommandOutcome outcome = calculator.execute(line, output, errors);
    return {outcome, output.str(), errors.str()};
}

}

TEST_CASE(calculatorShowsTheRepeatingBlockAndTheFraction)
{
    Calculator calculator;
    Testing::expectEqual(calculator.evaluateToText("1/7 + 1/14"), "0.21428571428571428571428571428571428571428571428571...\n= 0.2(142857) = 3/14");
    Testing::expectEqual(calculator.evaluateToText("0.1 + 0.2"), "0.3");
    Testing::expectEqual(calculator.evaluateToText("2^100"), "1267650600228229401496703205376");
}

TEST_CASE(calculatorShowsTheDigitsAndTheExactFormOfIrrationalNumbers)
{
    Calculator calculator({.digits = 20});
    Testing::expectEqual(calculator.evaluateToText("sqrt(8)"), "2.82842712474619009760...\n= 2*sqrt(2)");
    Testing::expectEqual(calculator.evaluateToText("pi"), "3.14159265358979323846...\n= pi");
    Testing::expectEqual(calculator.evaluateToText("-sin(pi/7)"), "-0.43388373911755812047...\n= -sin(pi/7)");
    Testing::expectEqual(calculator.evaluateToText("sqrt(2)^2"), "2");
    Testing::expectEqual(calculator.evaluateToText("sin(pi/6)"), "0.5");
    Testing::expectEqual(calculator.evaluateToText("exp(ln(3)) + 4 atan(1) - pi"), "3");
    // Zeros at the end of the digits shown are digits too.
    Testing::expectEqual(calculator.evaluateToText("1/2 + pi / 10^30"), "0.50000000000000000000...\n= 1/2 + pi/1000000000000000000000000000000");
    calculator.setScientificNotation(true);
    Testing::expectEqual(calculator.evaluateToText("1000 pi"), "3.1415926535897932384...e3\n= 1000*pi");
    calculator.setScientificNotation(false);
    Testing::expectEqual(calculator.evaluateToText("1/4 + sin(2) - 2 sin(1) cos(1)"), "0.25");
    // A number that the digits cannot tell from a decimal is shown rounded, and said to be.
    const std::int64_t usualDigits = Real::decisionDigits();
    Real::setDecisionDigits(200);
    (void)calculator.evaluateToText("f(n) = if(n < 1, 0, sqrt(2 + f(n - 1)))");
    const std::string undecided = calculator.evaluateToText("1/4 + f(9) - 2 cos(pi / 2^10)");
    Real::setDecisionDigits(usualDigits);
    Testing::expectTrue(undecided.starts_with("0.25 (rounded: 200 digits do not tell"), undecided);
    Testing::expectEqual(calculator.evaluateToText("1/4 + pi / 10^900"), "0.25000000000000000000...");
}

TEST_CASE(calculatorKeepsTheLastResultAsAns)
{
    Calculator calculator;
    Testing::expectEqual(calculator.evaluateToText("ans"), "0");
    (void)calculator.evaluateToText("1/3");
    Testing::expectEqual(calculator.evaluateToText("ans * 3"), "1");
    (void)calculator.evaluateToText("sqrt(2)");
    Testing::expectEqual(calculator.evaluateToText("ans^2"), "2");
    // A condition does not replace it.
    Testing::expectEqual(calculator.evaluateToText("ans == 2"), "true");
    Testing::expectEqual(calculator.evaluateToText("ans"), "2");
}

TEST_CASE(calculatorGivesNamesToValuesAndFunctions)
{
    Calculator calculator;
    Testing::expectEqual(calculator.evaluateToText("x = 1/3"), "0.33333333333333333333333333333333333333333333333333...\n= 0.(3) = 1/3");
    Testing::expectEqual(calculator.evaluateToText("3x"), "1");
    Testing::expectEqual(calculator.evaluateToText("x = x + 1"), "1.33333333333333333333333333333333333333333333333333...\n= 1.(3) = 4/3");
    Testing::expectEqual(calculator.evaluateToText("f(a, b) = a^2 + b"), "f(a, b) = a^2 + b");
    Testing::expectEqual(calculator.evaluateToText("f(3, x)"), "10.33333333333333333333333333333333333333333333333333...\n= 10.(3) = 31/3");
    Testing::expectEqual(calculator.evaluateToText("f(sqrt(2), 0)"), "2");
    Testing::expectEqual(calculator.evaluateToText("fact(n) = if(n <= 1, 1, n * fact(n - 1))"), "fact(n) = if(n <= 1, 1, n * fact(n - 1))");
    Testing::expectEqual(calculator.evaluateToText("fact(25)"), "15511210043330985984000000");
    Testing::expectEqual(calculator.evaluateToText("fib(n) = if(n < 2, n, fib(n - 1) + fib(n - 2))"), "fib(n) = if(n < 2, n, fib(n - 1) + fib(n - 2))");
    Testing::expectEqual(calculator.evaluateToText("fib(15)"), "610");
    Testing::expectEqual(calculator.evaluateToText("seven() = 7"), "seven() = 7");
    Testing::expectEqual(calculator.evaluateToText("seven() + 1"), "8");
    // The parameters hide the names of the same spelling, and a function sees the values of today.
    Testing::expectEqual(calculator.evaluateToText("g(x) = x + y"), "g(x) = x + y");
    (void)calculator.evaluateToText("y = 10");
    Testing::expectEqual(calculator.evaluateToText("g(1)"), "11");
    (void)calculator.evaluateToText("y = 20");
    Testing::expectEqual(calculator.evaluateToText("g(1)"), "21");
    Testing::expectEqual(calculator.evaluateToText("positive = x > 0"), "true");
    Testing::expectEqual(calculator.evaluateToText("if(positive and not (x > 2), 1, 0)"), "1");

    std::ostringstream names;
    calculator.writeNames(names);
    Testing::expectEqual(names.str(), "positive = true\nx = 4/3\ny = 20\nf(a, b) = a^2 + b\nfact(n) = if(n <= 1, 1, n * fact(n - 1))\nfib(n) = if(n < 2, n, fib(n - 1) + fib(n - 2))\ng(x) = x + y\nseven() = 7\n");
    calculator.clearNames();
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("x"); }, "a forgotten name");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("fact(3)"); }, "a forgotten function");

    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("pi = 3"); }, "a constant");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("ans = 3"); }, "ans");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("sin(x) = x"); }, "a function of the calculator");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("if = 3"); }, "a reserved name");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("h(x, x) = x"); }, "a parameter twice");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("2 = 3"); }, "a number on the left");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("a = b = 3"); }, "two assignments");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("a ="); }, "nothing after =");
    (void)calculator.evaluateToText("loop(n) = loop(n + 1)");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("loop(0)"); }, "a function that never ends");
    (void)calculator.evaluateToText("k(a) = a");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("k(1, 2)"); }, "too many arguments");
    // A value takes the name of a function, and the other way round.
    Testing::expectEqual(calculator.evaluateToText("k = 5"), "5");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("k(1)"); }, "the function is gone");
}

TEST_CASE(calculatorSharesItsNamesWithTheProgram)
{
    Calculator calculator;
    calculator.setValue("price", Number("19.99"));
    calculator.setValue("Rate", Number("1/5"));
    Testing::expectEqual(calculator.evaluateToText("price * (1 + rate)"), "23.988");
    Testing::expectTrue(std::get<Number>(*calculator.valueOf("ans")) == Number("23.988"), "the last result");
    (void)calculator.evaluateToText("root = sqrt(2); positive = root > 1; f(x) = x");
    Testing::expectTrue(std::get<Number>(*calculator.valueOf("root")).isReal() && std::get<bool>(*calculator.valueOf("positive")), "the values of the names");
    Testing::expectTrue(!calculator.valueOf("f") && !calculator.valueOf("nothing"), "names without a value");
    calculator.setValue("f", Number(3));
    Testing::expectEqual(calculator.evaluateToText("f + 1"), "4");
    for (const char* name : {"", "2x", "x y", "pi", "ans", "if", "true", "f(x)", "x = 1; y", "x; y", "a+b", "é"}) {
        Testing::expectThrows<Expressions::ExpressionError>([&] { calculator.setValue(name, Number(1)); }, name);
    }
    Testing::expectTrue(std::get<Number>(*calculator.compute("x = 2; x^10")) == Number(1024), "the value of the last statement");
    Testing::expectTrue(std::get<bool>(*calculator.compute("x; x > 1")), "a condition");
    Testing::expectTrue(!calculator.compute("x; g(a) = a") && !calculator.compute(";"), "no value");
    Testing::expectTrue(std::get<Number>(*calculator.compute("g(ans)")) == Number(2), "the last number computed");
    calculator.setDecimalMode(true);
    calculator.setDigits(5);
    calculator.setValue("third", Number("1/3"));
    Testing::expectEqual(calculator.evaluateToText("third * 3"), "0.99999");
    Testing::expectTrue(std::get<Number>(*calculator.valueOf("third")) == Number("0.33333"), "a decimal value");
}

TEST_CASE(calculatorComparesAndCombinesConditions)
{
    Calculator calculator;
    Testing::expectEqual(calculator.evaluateToText("1/3 + 1/6 == 1/2"), "true");
    Testing::expectEqual(calculator.evaluateToText("0.1 + 0.2 == 0.3"), "true");
    Testing::expectEqual(calculator.evaluateToText("sqrt(2) < 1.5 and sqrt(2) > 1.4"), "true");
    Testing::expectEqual(calculator.evaluateToText("sqrt(2)^2 == 2"), "true");
    Testing::expectEqual(calculator.evaluateToText("pi != 22/7"), "true");
    Testing::expectEqual(calculator.evaluateToText("e^pi > pi^e"), "true");
    Testing::expectEqual(calculator.evaluateToText("10**40**40 - 1 < 10**40**40"), "true");
    Testing::expectEqual(calculator.evaluateToText("not 1 < 2 or 3 >= 3"), "true");
    Testing::expectEqual(calculator.evaluateToText("not (1 < 2 or 3 >= 3)"), "false");
    Testing::expectEqual(calculator.evaluateToText("1 < 2 && 2 < 1 || !(1 == 1)"), "false");
    Testing::expectEqual(calculator.evaluateToText("true != false and (1 < 2) == true"), "true");
    Testing::expectEqual(calculator.evaluateToText("1 ≤ 2 and 3 ≥ 2 and 1 ≠ 2"), "true");
    // The side that settles the result spares the other one, and so does the branch not taken.
    Testing::expectEqual(calculator.evaluateToText("2 == 3 and 1/0 > 1"), "false");
    Testing::expectEqual(calculator.evaluateToText("2 == 2 or 1/0 > 1"), "true");
    Testing::expectEqual(calculator.evaluateToText("if(1 < 2, 10, 1/0)"), "10");
    Testing::expectEqual(calculator.evaluateToText("if(1 > 2, 1/0, 20) + 1"), "21");
    Testing::expectEqual(calculator.evaluateToText("if(1 > 2, 1, if(2 > 3, 2, 3))"), "3");
    Testing::expectEqual(calculator.evaluateToText("2 if(true, 3, 4)"), "6");
    Testing::expectThrows<std::domain_error>([&] { (void)calculator.evaluateToText("2 == 2 and 1/0 > 1"); }, "the right side is needed");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("1 < 2 < 3"); }, "a chain of comparisons");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("1 and 2"); }, "numbers as conditions");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("true + 1"); }, "a condition as a number");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("not 3"); }, "not of a number");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("if(1, 2, 3)"); }, "a number as the condition of if");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("if(1 < 2, 3)"); }, "if with two arguments");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("if(1 < 2, 3, 4, 5)"); }, "if with four arguments");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("if"); }, "if alone");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("sqrt(1 < 2)"); }, "a condition as an argument");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("1 = 1"); }, "= instead of ==");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("3 not 4"); }, "not after a value");
    Testing::expectThrows<Expressions::ExpressionError>([&] { (void)calculator.evaluateToText("1 & 2"); }, "a single &");
    // The decimal mode has the same language.
    calculator.setDecimalMode(true);
    Testing::expectEqual(calculator.evaluateToText("1/3 * 3 == 1"), "false");
    Testing::expectEqual(calculator.evaluateToText("half(x) = x / 2"), "half(x) = x / 2");
    Testing::expectEqual(calculator.evaluateToText("half(5)"), "2.5");
    Testing::expectEqual(calculator.evaluateToText("if(sqrt(2) > 1.4, 1, 0)"), "1");
}

TEST_CASE(calculatorShowsTinyNumbersByTheirFirstDigits)
{
    Calculator calculator({.digits = 10});
    Testing::expectEqual(calculator.evaluateToText("pi / 10^60"), "3.141592653...e-60\n= pi/1000000000000000000000000000000000000000000000000000000000000");
    Testing::expectEqual(calculator.evaluateToText("-1/(3 * 10^20)"), "-3.333333333...e-21\n= -0.00000000000000000000(3) = -1/300000000000000000000");
    Testing::expectEqual(calculator.evaluateToText("(1 + 1/10^40) / 9 / 10^20"), "1.111111111...e-21\n= 0.000000000000000000001111111111111111111111111111111111111111(2) = 10000000000000000000000000000000000000001/9000000000000000000000000000000000000000000000000000000000000");
    Testing::expectEqual(calculator.evaluateToText("1/10^30"), "0.000000000000000000000000000001");
    Testing::expectEqual(calculator.evaluateToText("1/10^2000"), "1e-2000");
    Testing::expectEqual(calculator.evaluateToText("10**-40**40"), "1e-12089258196146291747061760000000000000000000000000000000000000000\n= 10^-12089258196146291747061760000000000000000000000000000000000000000");
    Testing::expectEqual(calculator.evaluateToText("-(10**-40**40) / 7"), "-1.428571428...e-12089258196146291747061760000000000000000000000000000000000000001\n= -1/7*10^-12089258196146291747061760000000000000000000000000000000000000000");
    Testing::expectEqual(calculator.evaluateToText("2^-10000"), "5.012372749...e-3011");
    // An irrational number with too many digits before the point is cut the same way.
    Testing::expectEqual(calculator.evaluateToText("exp(10^10)"), "1.077750607...e4342944819\n= e^10000000000");
    Testing::expectEqual(calculator.evaluateToText("-exp(3000) / 7"), "-1.092314427...e1302\n= -e^3000/7");
    Testing::expectEqual(calculator.evaluateToText("3^-3000000"), "1.721238345...e-1431364");
}

TEST_CASE(calculatorShowsTheEndsOfNumbersTooLongToRead)
{
    Calculator calculator({.digits = 10});
    Testing::expectEqual(calculator.evaluateToText("10**40**40 - 1"), "9999999999...9999999999 (12089258196146291747061760000000000000000000000000000000000000000 digits)\n= 10^12089258196146291747061760000000000000000000000000000000000000000 - 1");
    Testing::expectEqual(calculator.evaluateToText("10^(10^9) + 1"), "1000000000...0000000001 (1000000001 digits)\n= 10^1000000000 + 1");
    Testing::expectEqual(calculator.evaluateToText("(10**40**40) / 3"), "3333333333...3333333333.3333333333... (12089258196146291747061760000000000000000000000000000000000000000 digits before the point)\n= 1/3*10^12089258196146291747061760000000000000000000000000000000000000000");
    Testing::expectEqual(calculator.evaluateToText("7^3000000"), "1318386570...1800000001 (2535295 digits)");
    Testing::expectEqual(calculator.evaluateToText("-(10^2000000) - 1/8"), "-1000000000...0000000000.125 (2000001 digits before the point)");
    // Every digit on demand, up to the limit of characters.
    calculator.setStreamEverything(true);
    calculator.setMaximumCharacters(30);
    Testing::expectEqual(calculator.evaluateToText("10**40**40 - 1"), std::string(30, '9') + "...");
    Testing::expectEqual(calculator.evaluateToText("pi"), "3.1415926535897932384626433832...");
    Testing::expectEqual(calculator.evaluateToText("1/7"), "0.1428571428571428571428571428...");
    Testing::expectEqual(calculator.evaluateToText("7^3000000"), "131838657042915939213751042651...");
    Testing::expectEqual(calculator.evaluateToText("1/8"), "0.125");
}

TEST_CASE(calculatorCutsEveryKindOfResultAtTheCharacterLimit)
{
    Calculator calculator({.maximumCharacters = 12});
    Testing::expectEqual(calculator.evaluateToText("10^(10^9) + 1"), "100000000000...");
    Testing::expectEqual(calculator.evaluateToText("2^100"), "126765060022...");
    Testing::expectEqual(calculator.evaluateToText("1/7"), "0.1428571428...");
    Testing::expectEqual(calculator.evaluateToText("sqrt(2)"), "1.4142135623...");
    calculator.setDecimalMode(true);
    Testing::expectEqual(calculator.evaluateToText("10^(10^9) + 1"), "100000000000...");
}

TEST_CASE(calculatorFunctionsCallThemselvesDeep)
{
    Calculator calculator;
    (void)calculator.evaluateToText("fact(n) = if(n <= 1, 1, n * fact(n - 1)); power(x, n) = if(n == 0, 1, x * power(x, n - 1)); sum(n) = if(n == 0, 0, 1/n - 1/(n + 1) + sum(n - 1))");
    const std::string factorial = calculator.evaluateToText("fact(1000)");
    Testing::expectEqual(factorial.size(), std::size_t{2568});
    Testing::expectEqual(factorial.substr(0, 20), std::string("40238726007709377354"));
    Testing::expectEqual(calculator.evaluateToText("power(2, 5000) == 2^5000"), "true");
    Testing::expectEqual(calculator.evaluateToText("sum(3000) == 3000/3001"), "true");
    Testing::expectEqual(execute(calculator, "f(x) = f(x + 1); 1 + f(1)").errors, "Syntax error, position 21: in f(): 'f' is called inside 10000 calls that wait for it: a function that calls itself without end?\n");
    Testing::expectEqual(calculator.evaluateToText("fact(5)"), "120");
    calculator.setDecimalMode(true);
    Testing::expectEqual(calculator.evaluateToText("count(n) = if(n <= 0, 0, 0.1 + count(n - 1)); count(9000)"), "count(n) = if(n <= 0, 0, 0.1 + count(n - 1))\n900");
}

TEST_CASE(calculatorDoesNotCutAResultAsLongAsTheLimit)
{
    Calculator calculator({.maximumCharacters = 31});
    Testing::expectEqual(calculator.evaluateToText("2^100"), "1267650600228229401496703205376");
}

TEST_CASE(calculatorRejectsInvalidSettings)
{
    Testing::expectThrows<std::invalid_argument>([] { Calculator calculator({.digits = 0}); }, "Calculator({ .digits = 0 })");
    Testing::expectThrows<std::invalid_argument>([] { Calculator calculator({.maximumCharacters = 0}); }, "Calculator({ .maximumCharacters = 0 })");
    Calculator calculator;
    Testing::expectThrows<std::invalid_argument>([&] { calculator.setDigits(Calculator::maximumDigits + 1); }, "setDigits(maximumDigits + 1)");
    Testing::expectEqual(calculator.settings().digits, std::int64_t{50});
}

TEST_CASE(calculatorCommandsChangeTheSettings)
{
    Calculator calculator;
    Testing::expectEqual(execute(calculator, ":digits 5").errors, "");
    Testing::expectEqual(execute(calculator, "pi").output, "3.14159...\n= pi\n");
    Testing::expectEqual(execute(calculator, "1/3").output, "0.33333...\n= 0.(3) = 1/3\n");
    (void)execute(calculator, ":sci");
    Testing::expectEqual(execute(calculator, "1/8").output, "1.25e-1\n");
    Testing::expectEqual(execute(calculator, "pi").output, "3.1415...e0\n= pi\n");
    Testing::expectEqual(execute(calculator, "2^20").output, "1048576\n");
    (void)execute(calculator, ":std");
    (void)execute(calculator, ":limit 3");
    Testing::expectEqual(execute(calculator, "2^20").output, "104...\n");
    for (const char* line : {":digits 0", ":digits", ":digits 7x", ":digits 1e3", ":digits -4", ":digits 1000001", ":digits 99999999999999999999"}) {
        Testing::expectEqual(execute(calculator, line).errors, "Usage: :digits N   (1 <= N <= 1000000)\n");
    }
    Testing::expectEqual(calculator.settings().digits, std::int64_t{5});
    Testing::expectEqual(execute(calculator, ":limit 3 4").errors, "Usage: :limit N   (N >= 1)\n");
    Testing::expectEqual(execute(calculator, ":stream on").errors, "");
    Testing::expectTrue(calculator.settings().streamEverything, ":stream on");
    Testing::expectEqual(execute(calculator, "pi").output, "3.1...\n");
    Testing::expectEqual(execute(calculator, ":stream off  ").errors, "");
    Testing::expectTrue(!calculator.settings().streamEverything, ":stream off");
    Testing::expectTrue(execute(calculator, ":stream maybe").errors.starts_with("Usage: :stream on|off"), ":stream with another word");
    Testing::expectTrue(execute(calculator, ":nosuch 3").errors.starts_with("Unknown command :nosuch"), "an unknown command");
    (void)execute(calculator, ":limit 1000");
    (void)execute(calculator, "x = 2");
    Testing::expectEqual(execute(calculator, ":vars").output, "x = 2\n");
    (void)execute(calculator, ":clear");
    Testing::expectTrue(execute(calculator, ":vars").output.starts_with("No name is defined"), ":vars after :clear");
    Testing::expectTrue(execute(calculator, ":help").output.find(":stream on|off") != std::string::npos, "the help lists the commands");
    Testing::expectEqual(execute(calculator, "  :digits \t 7  ").errors, "");
    Testing::expectEqual(calculator.settings().digits, std::int64_t{7});
}

TEST_CASE(endlessDigitsStopWhenTheOutputFails)
{
    // A disk that is full after a few characters.
    class FullBuffer final : public std::streambuf {
    public:
        std::streamsize freeCharacters = 10;

    protected:
        std::streamsize xsputn(const char*, std::streamsize count) override
        {
            const std::streamsize accepted = std::min(count, freeCharacters);
            freeCharacters -= accepted;
            return accepted;
        }
        int_type overflow(int_type character) override { return xsputn(nullptr, 1) == 1 ? character : traits_type::eof(); }
    };
    for (const std::uint64_t limit : {unlimitedCharacters, std::uint64_t{1'000'000'000'000}}) {
        for (const char* expression : {"pi", "1/7", "10^10^20 / 7", "10^10^20", "2^100"}) {
            Calculator calculator({.streamEverything = true, .maximumCharacters = limit});
            FullBuffer buffer;
            std::ostream output(&buffer);
            std::ostringstream notices;
            calculator.evaluate(expression, output, notices);
            Testing::expectTrue(output.bad(), std::string(expression) + ": the output is known to have failed");
            Testing::expectEqual(buffer.freeCharacters, std::streamsize{0});
        }
    }
}

TEST_CASE(calculatorReportsErrorsAndQuits)
{
    Calculator calculator;
    Testing::expectEqual(execute(calculator, "1 +").errors, "Syntax error, position 3: incomplete expression: operand expected\n");
    Testing::expectEqual(execute(calculator, "1/0").errors, "Error: Number: division by zero\n");
    Testing::expectEqual(execute(calculator, "sqrt(-2)").errors, "Error: NewType: square root of a negative number\n");
    Testing::expectEqual(execute(calculator, "1 + √2").errors, "Syntax error, position 4: unexpected character '√'\n");
    Testing::expectEqual(execute(calculator, "x = ").errors, "Syntax error, position 3: a value is expected after '='\n");
    Testing::expectEqual(execute(calculator, "1 < 2 < 3").errors, "Syntax error, position 6: a number is expected here, not a condition\n");
    Testing::expectTrue(execute(calculator, "   ").outcome == CommandOutcome::Continue, "a blank line continues");
    Testing::expectTrue(execute(calculator, ":quit").outcome == CommandOutcome::Quit, ":quit quits");
    Testing::expectTrue(execute(calculator, "  exit  ").outcome == CommandOutcome::Quit, "exit quits");
}
