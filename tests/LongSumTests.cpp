// The sums of long numbers, made in the limbs of the number that changes when nothing else uses them: no copy may notice.

#include "NewType/DecimalNumber.hpp"
#include "NewType/MemoryBudget.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/Number.hpp"

#include "tools/Testing.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <random>
#include <string>
#include <thread>
#include <vector>

using namespace NewType;

namespace {

constexpr std::uint64_t prime = (std::uint64_t{1} << 61) - 1;

std::uint64_t multiplied(std::uint64_t left, std::uint64_t right) noexcept { return static_cast<std::uint64_t>(static_cast<Internal::Uint128>(left) * right % prime); }
std::uint64_t added(std::uint64_t left, std::uint64_t right) noexcept { return (left + right) % prime; }
std::uint64_t opposite(std::uint64_t value) noexcept { return value == 0 ? 0 : prime - value; }

std::uint64_t raised(std::uint64_t base, std::uint64_t exponent) noexcept
{
    std::uint64_t result = 1;
    for (; exponent != 0; exponent >>= 1) {
        result = (exponent & 1) != 0 ? multiplied(result, base) : result;
        base = multiplied(base, base);
    }
    return result;
}

// 10^power modulo the prime, for negative powers too.
std::uint64_t powerOfTenModulo(std::int64_t power) noexcept
{
    const std::uint64_t base = power >= 0 ? 10 : raised(10, prime - 2);
    return raised(base, static_cast<std::uint64_t>(power >= 0 ? power : -power));
}

// The value of the digits that a number shows, modulo the prime.
std::uint64_t residueOf(const Decimal& number)
{
    const std::string text = number.toString();
    std::uint64_t residue = 0;
    std::int64_t places = 0;
    bool isAfterPoint = false;
    for (const char character : text) {
        if (character == '.') {
            isAfterPoint = true;
        } else if (character != '-') {
            residue = added(multiplied(residue, 10), static_cast<std::uint64_t>(character - '0'));
            places += isAfterPoint ? 1 : 0;
        }
    }
    residue = multiplied(residue, powerOfTenModulo(-places));
    return text.front() == '-' ? opposite(residue) : residue;
}

// A number and its residue, which is computed apart.
struct Tracked {
    Decimal number;
    std::uint64_t residue = 0;
};

// Digits on which carries and borrows go far, at both ends too.
std::string roughNumber(std::mt19937_64& random)
{
    std::string digits;
    const std::size_t length = 1 + random() % (random() % 3 == 0 ? 900 : 120);
    while (digits.size() < length) {
        const std::size_t count = 1 + random() % 60;
        const std::uint64_t kind = random() % 4;
        for (std::size_t index = 0; index < count; ++index) {
            digits += kind == 0 ? '9' : (kind == 1 ? '0' : static_cast<char>('0' + random() % 10));
        }
    }
    return (random() % 2 == 0 ? "-" : "") + digits + "e" + std::to_string(-static_cast<std::int64_t>(random() % 400));
}

}

TEST_CASE(sumsInPlaceNeverShowInTheCopies)
{
    std::mt19937_64 random(61);
    std::array<Tracked, 7> variables;
    const auto expectRight = [&](const Tracked& variable, int round, std::uint64_t operation) {
        if (residueOf(variable.number) != variable.residue) {
            Testing::fail(std::format("a wrong number in round {} after operation {}", round, operation));
        }
    };
    for (int round = 0; round < 30'000; ++round) {
        Tracked& target = variables[random() % variables.size()];
        const Tracked& other = variables[random() % variables.size()];
        const Tracked& third = variables[random() % variables.size()];
        const std::uint64_t operation = random() % 13;
        switch (operation) {
        case 0:
        case 1:
            target = {Decimal(target.number), added(target.residue, other.residue)};
            target.number += other.number;
            break;
        case 2:
            target.residue = added(target.residue, other.residue);
            target.number += other.number;
            break;
        case 3:
            target.residue = added(target.residue, opposite(other.residue));
            target.number -= other.number;
            break;
        case 4:
            target = other;
            break;
        case 5:
            target = {other.number + third.number, added(other.residue, third.residue)};
            break;
        case 6:
            target = {other.number - third.number, added(other.residue, opposite(third.residue))};
            break;
        case 7: {
            // The same limbs at other positions.
            const std::int64_t power = 18 * (static_cast<std::int64_t>(random() % 9) - 4);
            target = {other.number * Decimal("1e" + std::to_string(power)), multiplied(other.residue, powerOfTenModulo(power))};
            break;
        }
        case 8: {
            const std::uint64_t small = random() % 1'000'000'000;
            target.residue = added(target.residue, small);
            target.number += small;
            break;
        }
        case 9: {
            // One unit more or less in the last limbs, after runs of nines or zeros.
            const std::int64_t power = -static_cast<std::int64_t>(random() % 300);
            const Decimal unit("1e" + std::to_string(power));
            const bool isMore = random() % 2 == 0;
            target.residue = added(target.residue, isMore ? powerOfTenModulo(power) : opposite(powerOfTenModulo(power)));
            isMore ? target.number += unit : target.number -= unit;
            break;
        }
        case 10:
            target = {-other.number, opposite(other.residue)};
            break;
        case 11: {
            // Kept short: the numbers would grow without end.
            const Decimal kept = target.number.rounded(Precision::decimalPlaces(static_cast<std::int64_t>(random() % 200)));
            target = {kept.isZero() || kept.leadingDigitExponent() > 1'500 ? Decimal() : kept, 0};
            target.residue = residueOf(target.number);
            break;
        }
        default: {
            const Decimal fresh(roughNumber(random));
            target = {fresh, residueOf(fresh)};
        }
        }
        expectRight(target, round, operation);
        if (round % 8 == 0) {
            for (const Tracked& variable : variables) {
                expectRight(variable, round, operation);
            }
        }
    }
}

TEST_CASE(sumsInPlaceCarryBeyondTheHighestLimb)
{
    for (const std::size_t digits : {73u, 90u, 91u, 107u, 108u, 180u, 576u, 1800u, 20'000u}) {
        const std::string nines(digits, '9');
        Integer number(nines);
        const Integer copy = number;
        number += 1;
        Testing::expectEqual(number.toString(), "1" + std::string(digits, '0'));
        number -= 1;
        Testing::expectEqual(number.toString(), nines);
        number += number;
        Testing::expectEqual(number.toString(), "1" + std::string(digits - 1, '9') + "8");
        number -= copy;
        Testing::expectTrue(number == copy, "2 a - a == a");
        // The room above the highest limb serves once, then the number moves.
        Integer grown = copy + Integer(1);
        for (int doubling = 0; doubling < 200; ++doubling) {
            grown += grown;
        }
        Testing::expectEqual(grown.toString(), (Integer("1" + std::string(digits, '0')) * Math::power(Integer(2), 200)).toString());
    }
}

TEST_CASE(sumsInPlaceComeDownToNothing)
{
    for (const std::size_t digits : {73u, 200u, 3'000u}) {
        const Integer top = Math::power(Integer(10), static_cast<std::int64_t>(digits));
        Integer number = top + Integer(12'345);
        number -= top;
        Testing::expectEqual(number.toString(), std::string("12345"));
        number += top;
        number -= Integer(12'345);
        Testing::expectTrue(number == top, "back to the power of ten");
        number -= number;
        Testing::expectTrue(number.isZero() && !number.isNegative(), "a - a is zero");
        Integer negative = top * Integer(7) + Integer(3);
        negative -= top * Integer(8);
        Testing::expectEqual(negative.toString(), "-" + std::string(digits - 1, '9') + "7");
        negative += top;
        Testing::expectEqual(negative.toString(), std::string("3"));
    }
}

TEST_CASE(aNumberAtTheLargestExponentStaysInRange)
{
    const std::string largest = std::to_string(Internal::maximumDecimalExponent);
    // Limbs up to the last position allowed: a carry beyond is refused, and changes nothing.
    Decimal number = Decimal("1e" + largest) - Decimal("1e" + std::to_string(Internal::maximumDecimalExponent - 150));
    const Decimal copy = number;
    try {
        for (int doubling = 0; doubling < 200; ++doubling) {
            const Decimal before = number;
            Decimal doubled = number;
            try {
                doubled += doubled;
            } catch (const std::overflow_error&) {
                Testing::expectTrue(doubled == before, "a refused sum changes nothing");
                throw;
            }
            number = std::move(doubled);
        }
        Testing::fail("2^200 times the largest number is accepted");
    } catch (const std::overflow_error&) {
        Testing::expectTrue(number > copy, "some doublings fit");
    }
}

TEST_CASE(freeBlocksAreCountedAndGivenBack)
{
    const std::uint64_t previousBudget = memoryBudget();
    const std::uint64_t before = memoryInUse();
    const auto makeAndDrop = [] {
        for (const std::int64_t digits : {100, 1'000, 10'000, 100'000, 400'000}) {
            const Integer number = Math::power(Integer(7), digits);
            const Integer other = number + Integer(1);
            Testing::expectTrue(other != number, "two numbers");
        }
    };
    makeAndDrop();
    Testing::expectEqual(memoryInUse(), before);
    // The blocks that this thread keeps are taken back before a request is refused.
    setMemoryBudget(before + (3u << 20));
    makeAndDrop();
    {
        std::string digits;
        for (int index = 0; index < 1'000'000; ++index) {
            digits += std::to_string(10'007 + index * 7 % 80'000);
        }
        const Integer nearlyTheWholeBudget(digits);
        Testing::expectTrue(memoryInUse() > before + (2u << 20), "a number of 2.2 MB");
    }
    setMemoryBudget(previousBudget);
    Testing::expectEqual(memoryInUse(), before);
}

// The digits that are left of long numbers, or cut out of them, do not hold their memory.
TEST_CASE(shortResultsHoldNoLongBlock)
{
    const std::uint64_t before = memoryInUse();
    std::vector<Decimal> kept;
    {
        const Decimal big = Decimal(Math::power(Integer(7), 300'000));
        const Decimal small(Math::power(Integer(3), 400));
        const Decimal nearby = big - small;
        kept.push_back(big - nearby);
        Decimal changed = big + small * small;
        changed -= big;
        kept.push_back(changed);
        kept.push_back(big.rounded(Precision::significantDigits(500)));
        Decimal lowest = big;
        kept.push_back(lowest.keepDigitsBelow(400));
        Testing::expectTrue(kept[0] == small && kept[1] == small * small, "the differences");
        Testing::expectTrue(memoryInUse() > before + 100'000, "the long numbers");
    }
    Testing::expectTrue(memoryInUse() < before + 4'000, std::format("{} bytes for four short numbers", memoryInUse() - before));
    kept.clear();
    Testing::expectEqual(memoryInUse(), before);
}

TEST_CASE(threadsEndWithoutKeepingMemory)
{
    const std::uint64_t before = memoryInUse();
    // Numbers made by some threads and dropped by others, and numbers that outlive the free blocks of their thread.
    std::vector<Integer> passed(400);
    const auto run = [](auto&& work) {
        std::vector<std::thread> threads;
        for (std::size_t part = 0; part < 4; ++part) {
            threads.emplace_back([&work, part] { work(part); });
        }
        for (std::thread& thread : threads) {
            thread.join();
        }
    };
    run([&](std::size_t part) {
        thread_local Integer last;
        for (std::size_t index = part; index < passed.size(); index += 4) {
            passed[index] = Math::power(Integer(3), 200 + 13 * static_cast<std::int64_t>(index));
            last = passed[index] + Integer(1);
        }
    });
    run([&](std::size_t part) {
        for (std::size_t index = part; index < passed.size(); index += 4) {
            Integer& number = passed[(index * 7 + 1) % passed.size()];
            number = Integer();
        }
    });
    passed = {};
    Testing::expectEqual(memoryInUse(), before);
}
