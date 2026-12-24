// Tests on tens of thousands of digits. The oracles are closed forms (algebraic identities computed another way) or
// fingerprints (length, first and last digits, values modulo two primes) computed with Python's integers.

#include "NewType/DecimalNumber.hpp"

#include "tools/Testing.hpp"

#include <string>

using namespace NewType;

namespace {

constexpr std::uint64_t firstFingerprintPrime = 1'000'000'007ull;
constexpr std::uint64_t secondFingerprintPrime = 998'244'353ull;

std::uint64_t remainderOfDigits(const std::string& digits, std::uint64_t modulus)
{
    std::uint64_t remainder = 0;
    for (char digit : digits) {
        remainder = (remainder * 10 + static_cast<std::uint64_t>(digit - '0')) % modulus;
    }
    return remainder;
}

struct Fingerprint {
    std::size_t length;
    const char* head;
    const char* tail; // nullptr: the end is not checked
    std::uint64_t mod1;
    std::uint64_t mod2;
};

void expectFingerprint(const Integer& value, const Fingerprint& fp)
{
    const std::string s = value.toString();
    Testing::expectEqual(s.size(), fp.length);
    Testing::expectEqual(s.substr(0, std::string(fp.head).size()), std::string(fp.head));
    if (fp.tail != nullptr) {
        Testing::expectEqual(s.substr(s.size() - std::string(fp.tail).size()), std::string(fp.tail));
    }
    Testing::expectEqual(remainderOfDigits(s, firstFingerprintPrime), fp.mod1);
    Testing::expectEqual(remainderOfDigits(s, secondFingerprintPrime), fp.mod2);
}

Integer power(Integer base, unsigned exponent)
{
    Integer result(1);
    while (exponent != 0) {
        if (exponent & 1u) {
            result *= base;
        }
        exponent >>= 1;
        if (exponent != 0) {
            base *= base;
        }
    }
    return result;
}

std::string pattern(std::size_t n, int mul, int add)
{
    std::string s(n, '0');
    for (std::size_t i = 0; i < n; ++i) {
        s[i] = static_cast<char>('0' + (static_cast<int>(i) * mul + add) % 10);
    }
    return s;
}

}

TEST_CASE(stressPowersByRepeatedSquaring)
{
    expectFingerprint(power(Integer(2), 100000),
        {30103, "9990020930143845079440327643300335909804", "8396223208402597025155304734389883109376", 607723520, 538261388});
    expectFingerprint(power(Integer(7), 77777),
        {65730, "1549737666943731185498967705767547401200", "0192794525376020766047612612107909379207", 676373154, 90498953});
    expectFingerprint(power(Integer(3), 150000),
        {71569, "1542438828431448377367420647499731519422", "9666160275379782664907500686298283000001", 745083674, 29272608});
}

TEST_CASE(stressLargeProductOfUnbalancedOperands)
{
    const Integer a(pattern(60000, 7, 3));
    const Integer b(pattern(45000, 13, 5));
    const Integer product = a * b;
    expectFingerprint(product, {105000, "178754765941184081506449268641", "520503381428741733230543312832", 68662222, 504523370});
    // Exact quotient and remainder on operands of this size.
    const Integer shifted = product + Integer(12345);
    Testing::expectTrue((shifted / b) == a, "(shifted / b) == a");
    Testing::expectEqual((shifted % b).toString(), std::string("12345"));
}

TEST_CASE(stressFactorialBySmallMultipliers)
{
    Integer f(1);
    for (int i = 2; i <= 10000; ++i) {
        f *= Integer(i);
    }
    expectFingerprint(f, {35660, "2846259680917054518906413212119868890148", nullptr, 531950728, 777990065});
    // 2499 trailing zeros: the digits stop 2499 places higher.
    Testing::expectEqual(f.significantDigitCount(), 35660u - 2499u);
}

TEST_CASE(stressClosedFormSquareOfRepunitNines)
{
    // (10^N - 1)^2 = 10^(2N) - 2 10^N + 1, computed here without a multiplication.
    const Decimal nines("1e100000");
    const Decimal a = nines - Decimal(1);
    const Decimal expected = Decimal("1e200000") - Decimal("2e100000") + Decimal(1);
    Testing::expectTrue((a * a) == expected, "(a * a) == expected");
}

TEST_CASE(stressDistributivityOnLargeOperands)
{
    const Integer a(pattern(25000, 3, 1)), b(pattern(18000, 7, 2)), c(pattern(31000, 9, 4));
    Testing::expectTrue((a * (b + c)) == (a * b + a * c), "(a * (b + c)) == (a * b + a * c)");
    Testing::expectTrue((a * b) == (b * a), "(a * b) == (b * a)");
    Testing::expectTrue(((a + b) * (a - b)) == (a * a - b * b), "((a + b) * (a - b)) == (a * a - b * b)");
}

TEST_CASE(stressSelfAliasingOperations)
{
    Decimal x("123456789012345678901234567890.123456789");
    Decimal y = x;
    x += x;
    Testing::expectTrue(x == y * Decimal(2), "x == y * Decimal(2)");
    x = y;
    x *= x;
    Testing::expectTrue(x == y * y, "x == y * y");
    x = y;
    x -= x;
    Testing::expectTrue(x.isZero(), "x.isZero()");
    x = y;
    x /= x;
    Testing::expectTrue(x == Decimal(1), "x == Decimal(1)");
    x = y;
    x %= x;
    Testing::expectTrue(x.isZero(), "x.isZero()");
}

TEST_CASE(stressManySmallAdditionsAccumulateExactly)
{
    // 1000000 additions of 0.000000001 give exactly 0.001
    Decimal sum;
    const Decimal step("0.000000001");
    for (int i = 0; i < 1000000; ++i) {
        sum += step;
    }
    Testing::expectEqual(sum.toString(), std::string("0.001"));
}
