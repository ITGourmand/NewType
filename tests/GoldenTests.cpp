#include "NewType/DecimalNumber.hpp"
#include "NewType/NewMath.hpp"

#include "tools/TestData.hpp"
#include "tools/Testing.hpp"

#include <string>

using namespace NewType;

namespace {

std::string actualResultOf(const std::vector<std::string>& fields)
{
    const std::string& operation = fields[0];
    if (operation == "ADD") {
        return (Decimal(fields[1]) + Decimal(fields[2])).toString();
    }
    if (operation == "SUB") {
        return (Decimal(fields[1]) - Decimal(fields[2])).toString();
    }
    if (operation == "MUL") {
        return (Decimal(fields[1]) * Decimal(fields[2])).toString();
    }
    if (operation == "CMP") {
        return std::to_string(Decimal(fields[1]).compare(Decimal(fields[2])));
    }
    if (operation == "DIV") {
        return Math::divide(Decimal(fields[1]), Decimal(fields[2]), Precision::significantDigits(std::stoll(fields[3]), RoundingMode::TowardZero)).toString();
    }
    if (operation == "IDIV") {
        return (Integer(fields[1]) / Integer(fields[2])).toString();
    }
    if (operation == "MOD") {
        return (Decimal(fields[1]) % Decimal(fields[2])).toString();
    }
    if (operation == "ROUND") {
        return Decimal(fields[1]).roundAt(std::stoll(fields[2])).toString();
    }
    if (operation == "TRUNK") {
        return Decimal(fields[1]).keepDigitsAtOrAbove(std::stoll(fields[2])).toString();
    }
    if (operation == "TRUNKABOVE") {
        return Decimal(fields[1]).keepDigitsBelow(std::stoll(fields[2])).toString();
    }
    if (operation == "SCI") {
        return Decimal(fields[1]).toString(true);
    }
    if (operation == "TERM") {
        return Decimal(fields[1]).reciprocalHasFiniteExpansion() ? "1" : "0";
    }
    return "unknown operation " + operation;
}

}

// tests/data/DecimalOperations.txt comes from Python's decimal module (tests/tools/GenerateDecimalOperations.py),
// an oracle independent of this code.
TEST_CASE(decimalOperationsMatchPythonDecimal)
{
    const std::vector<Testing::DataLine> lines = Testing::readTestData("DecimalOperations.txt");
    Testing::MismatchReport mismatches;
    for (const Testing::DataLine& line : lines) {
        const std::string& operation = line.fields[0];
        const std::string& expected = line.fields[operation == "DIV" ? 4 : (operation == "SCI" || operation == "TERM") ? 2
                                                                                                                       : 3];
        std::string actual;
        try {
            actual = actualResultOf(line.fields);
        } catch (const std::exception& error) {
            actual = std::string("exception: ") + error.what();
        }
        if (actual != expected) {
            mismatches.record(line, actual, expected);
        }
    }
    Testing::expectTrue(lines.size() > 10000, "the whole reference file was read");
    mismatches.expectNone();
}
