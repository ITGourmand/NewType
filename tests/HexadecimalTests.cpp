// Conversions with base 16, against the powers of two and by going back and forth.

#include "NewType/Hexadecimal.hpp"
#include "NewType/NewMath.hpp"

#include "tools/Testing.hpp"

#include <random>
#include <string>

using namespace NewType;

TEST_CASE(hexadecimalTextsOfSmallNumbers)
{
    Testing::expectEqual(toHexadecimal(Integer(0)), std::string("0"));
    Testing::expectEqual(toHexadecimal(Integer(-123)), std::string("-7b"));
    Testing::expectEqual(toHexadecimal(Integer("18446744073709551615")), std::string(16, 'f'));
    Testing::expectEqual(toHexadecimal(Integer("72057594037927935")), std::string(14, 'f'));
    Testing::expectEqual(toHexadecimal(Integer("72057594037927936")), "1" + std::string(14, '0'));
    Testing::expectEqual(toHexadecimal(Math::power(Integer(10), 18)), std::string("de0b6b3a7640000"));
    Testing::expectEqual(integerFromHexadecimal("0xDeadBeef").toString(), std::string("3735928559"));
    Testing::expectEqual(integerFromHexadecimal("-0X10").toString(), std::string("-16"));
    Testing::expectEqual(integerFromHexadecimal("-0").toString(), std::string("0"));
    Testing::expectEqual(integerFromHexadecimal(std::string(100, '0') + "7").toString(), std::string("7"));
    for (const char* invalid : {"", "-", "0x", "g", "1 2", "0x-5", "--5", "+5", "123456789012345678901234567890z", "z12345678901234567890"}) {
        Testing::expectThrows<std::invalid_argument>([&] { (void)integerFromHexadecimal(invalid); }, invalid);
    }
}

TEST_CASE(hexadecimalTextsOfPowersOfTwo)
{
    for (const std::int64_t digits : {13, 14, 15, 27, 28, 29, 55, 56, 57, 111, 112, 113, 1000, 4096, 50'000}) {
        const Integer power = Math::power(2, 4 * digits);
        Testing::expectTrue(toHexadecimal(power) == "1" + std::string(static_cast<std::size_t>(digits), '0'), "16^" + std::to_string(digits));
        Testing::expectTrue(toHexadecimal(power - 1) == std::string(static_cast<std::size_t>(digits), 'f'), "16^" + std::to_string(digits) + " - 1");
        Testing::expectTrue(integerFromHexadecimal(std::string(static_cast<std::size_t>(digits), 'F')) == power - 1, "reading 16^" + std::to_string(digits) + " - 1");
    }
}

TEST_CASE(hexadecimalTextsGoBackAndForth)
{
    std::mt19937_64 random(20261222);
    for (int round = 0; round < 400; ++round) {
        std::string text(1 + random() % (round % 20 == 0 ? 5000 : 80), '0');
        for (char& digit : text) {
            digit = "0123456789abcdef"[random() % (random() % 4 == 0 ? 1 : 16)];
        }
        if (text.front() == '0') {
            text.front() = '5';
        }
        const Integer value = integerFromHexadecimal(text);
        Testing::expectEqual(toHexadecimal(value), text);
        // The last 14 digits are the value modulo 2^56, and the first one its quotient by a power of two.
        const std::string last = text.substr(text.size() - std::min<std::size_t>(text.size(), 14));
        Testing::expectTrue(value % Integer(std::uint64_t{1} << 56) == Integer(std::stoull(last, nullptr, 16)), "the lowest digits");
        const Integer firstDigit = value / Math::power(Integer(2), 4 * static_cast<std::int64_t>(text.size() - 1));
        Testing::expectEqual(toHexadecimal(firstDigit), text.substr(0, 1));
    }
}
