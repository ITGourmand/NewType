#include "NewType/Format.hpp"
#include "NewType/NewMath.hpp"

#include "tools/Testing.hpp"

#include <format>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

using namespace NewType;

namespace {

template <class NumberType>
std::string writtenByStream(const NumberType& number)
{
    std::ostringstream output;
    output << number;
    return output.str();
}

// The message of the error of a specification only known at run time.
template <class... Arguments>
std::string formatErrorOf(std::string_view specification, const Arguments&... arguments)
{
    try {
        return "accepted: " + std::vformat(specification, std::make_format_args(arguments...));
    } catch (const std::format_error& error) {
        return error.what();
    }
}

}

TEST_CASE(formatWithoutSpecificationWritesTheTextOfTheNumber)
{
    Testing::expectEqual(std::format("{}", Integer("123456789012345678901234567890")), std::string("123456789012345678901234567890"));
    Testing::expectEqual(std::format("{}", Decimal("-12.3456")), std::string("-12.3456"));
    Testing::expectEqual(std::format("{}", Fractional("0.25")), std::string("0.25"));
    Testing::expectEqual(std::format("{}", Rational("4/6")), std::string("2/3"));
    Testing::expectEqual(std::format("{}", Math::sqrt(Real(2))), std::string("1.4142135623730950488016887242096980785696718753769"));
    Testing::expectEqual(std::format("{}", Number("sqrt(8) / 3")), std::string("2*sqrt(2)/3"));
    Testing::expectEqual(std::format("{}", Number("10^10^30 - 1")), std::string("10^1000000000000000000000000000000 - 1"));

    const Number giant("10^10^30 / 7");
    Testing::expectEqual(std::format("{}", giant), writtenByStream(giant));
    Testing::expectEqual(std::format("{}", giant.giant()), writtenByStream(giant.giant()));
    Testing::expectEqual(writtenByStream(Number("1/3")), std::string("1/3"));
}

TEST_CASE(formatRoundsOnceToTheDigitsAskedFor)
{
    const Decimal value("-12.3456");
    Testing::expectEqual(std::format("{:.3f}", value), std::string("-12.346"));
    Testing::expectEqual(std::format("{:.0f}", value), std::string("-12"));
    Testing::expectEqual(std::format("{:f}", value), std::string("-12.345600"));
    Testing::expectEqual(std::format("{:e}", value), std::string("-1.234560e1"));
    Testing::expectEqual(std::format("{:.2e}", value), std::string("-1.23e1"));
    Testing::expectEqual(std::format("{:.2E}", value), std::string("-1.23E1"));
    Testing::expectEqual(std::format("{:.3}", value), std::string("-12.3"));
    Testing::expectEqual(std::format("{:.10g}", value), std::string("-12.3456"));

    // Ties to even, and a carry that adds a digit.
    Testing::expectEqual(std::format("{:.2f} {:.2f}", Decimal("0.125"), Decimal("0.135")), std::string("0.12 0.14"));
    Testing::expectEqual(std::format("{:.1e} {:.1f} {:.2}", Decimal("9.99"), Decimal("9.99"), Decimal("9.99")), std::string("1.0e1 10.0 10"));
    Testing::expectEqual(std::format("{:.2f}", Decimal("-0.001")), std::string("0.00"));
    Testing::expectEqual(std::format("{:.3e} {:.3f} {:.3}", Decimal(0), Integer(0), Rational(0)), std::string("0.000e0 0.000 0"));

    Testing::expectEqual(std::format("{:d} {:.2f} {:.2e} {:.2}", Integer(1234567), Integer(1234567), Integer(1234567), Integer(1234567)), std::string("1234567 1234567.00 1.23e6 1200000"));
    Testing::expectEqual(std::format("{:.3f} {:.4} {:.1e}", Rational("2/3"), Rational("2/3"), Rational("1/300")), std::string("0.667 0.6667 3.3e-3"));
    Testing::expectEqual(std::format("{:.30f}", Math::sqrt(Real(2))), std::string("1.414213562373095048801688724210"));
    Testing::expectEqual(std::format("{:.5f} {:.3}", Number("sqrt(8) / 3"), Number("pi * 10^10")), std::string("0.94281 31400000000"));

    // A giant takes its exponent.
    Testing::expectEqual(std::format("{:.3e} {:.3} {:.3e}", Number("10^10^20 * 12.5 - 1"), Number("10^10^20 * 12.5 - 1"), -Number("10^10^20")),
        std::string("1.250e100000000000000000001 1.25e100000000000000000001 -1.000e100000000000000000000"));
    Testing::expectThrows<std::length_error>([] { (void)std::format("{:.2f}", Number("10^10^20")); }, "all the digits of a giant");
}

TEST_CASE(formatAlignsNumbersToTheRight)
{
    const Integer value(-1234);
    Testing::expectEqual(std::format("[{:8}] [{:>8}] [{:<8}] [{:^8}] [{:^9}]", value, value, value, value, value), std::string("[   -1234] [   -1234] [-1234   ] [ -1234  ] [  -1234  ]"));
    Testing::expectEqual(std::format("[{:*>8}] [{:·<8}] [{:=^7}]", value, value, value), std::string("[***-1234] [-1234···] [=-1234=]"));
    Testing::expectEqual(std::format("[{:08}] [{:+08}] [{: }] [{:+}] [{:3}]", value, -value, -value, -value, value), std::string("[-0001234] [+0001234] [ 1234] [+1234] [-1234]"));
    Testing::expectEqual(std::format("[{:010.2f}] [{:>+10.2f}] [{:<010.1f}]", Decimal("-3.14159"), Decimal("3.14159"), Decimal("3.14159")), std::string("[-000003.14] [     +3.14] [3.1       ]"));
    Testing::expectEqual(std::format("[{:>12}] [{:012}]", Number("sqrt(2)"), Number("sqrt(2)")), std::string("[     sqrt(2)] [     sqrt(2)]"));
    Testing::expectEqual(std::format("[{:{}}] [{:.{}f}] [{:{}.{}f}]", value, 7, Decimal("1.5"), 3, Decimal("1.5"), 8, 2), std::string("[  -1234] [1.500] [    1.50]"));
    Testing::expectEqual(std::format("[{0:{1}}] [{0:.{1}f}]", Decimal("1.5"), 4), std::string("[ 1.5] [1.5000]"));

    std::string joined;
    for (const Integer& number : std::vector<Integer>{1, 22, 333}) {
        std::format_to(std::back_inserter(joined), "{:>4}|", number);
    }
    Testing::expectEqual(joined, std::string("   1|  22| 333|"));
}

TEST_CASE(formatRefusesWrongSpecifications)
{
    const Integer integer(7);
    const Decimal decimal("0.5");
    const int negative = -3;
    const std::string text = "3";
    for (const char* specification : {"{:q}", "{:.}", "{:.f}", "{:5.3q}", "{:x}", "{:+-}", "{:.3ff}", "{:L}", "{:#}", "{:99999999999999999999}", "{:.{}", "{:{"}) {
        Testing::expectTrue(!formatErrorOf(specification, integer).starts_with("accepted"), specification);
    }
    Testing::expectTrue(!formatErrorOf("{:d}", decimal).starts_with("accepted"), "d is for integers");
    Testing::expectTrue(formatErrorOf("{:{}}", integer, negative).find("positive integers") != std::string::npos, "a negative width");
    Testing::expectTrue(formatErrorOf("{:.{}f}", decimal, text).find("positive integers") != std::string::npos, "a text as precision");
    Testing::expectTrue(!formatErrorOf("{0:{}}", integer, negative).starts_with("accepted"), "manual and automatic indices together");
}

TEST_CASE(numbersAreReadFromStreams)
{
    std::istringstream input("-12  0.5\n1/3 sqrt(8)/2 nothing 7");
    Integer integer;
    Decimal decimal;
    Rational rational;
    Number number;
    input >> integer >> decimal >> rational >> number;
    Testing::expectTrue(static_cast<bool>(input) && integer == -12 && decimal == Decimal("0.5") && rational == Rational(1, 3) && number == Math::sqrt(Number(2)), "five words that are numbers");
    input >> integer;
    Testing::expectTrue(input.fail() && integer == -12, "a word that is no number leaves the number as it was");
    input.clear();
    input >> integer;
    Testing::expectTrue(static_cast<bool>(input) && integer == 7, "the next word");
    input >> integer;
    Testing::expectTrue(input.eof() && input.fail() && integer == 7, "the end of the text");
    for (const char* text : {"1/0", "1e99999999999999999999", "--1", "1.2.3", "1,5"}) {
        std::istringstream wrong(text);
        Rational value(7);
        wrong >> value;
        Testing::expectTrue(wrong.fail() && value == 7, std::string(text) + " is refused");
    }

    // What << writes, >> reads.
    std::stringstream both;
    both << Decimal("-1e-30") << ' ' << Rational("22/7") << ' ' << Number("sin(1) / 2") << ' ' << Integer("10^40");
    both >> decimal >> rational >> number >> integer;
    Testing::expectTrue(static_cast<bool>(both) && decimal == Decimal("-1e-30") && rational == Rational(22, 7) && number == Math::sin(Number(1)) / 2 && integer == Integer("10^40"), "written, then read");
}
