#include "NewType/Hexadecimal.hpp"

#include "NewType/NewMath.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace NewType {

namespace {

// 16^14 = 2^56 is the largest power of 16 below 10^18, the base of the stored numbers.
constexpr std::size_t digitsPerWord = 14;

// The powers 16^14, 16^28, 16^56, ... by which numbers are cut into halves.
class HalvingPowers {
public:
    // 16^(digitsPerWord * 2^level).
    [[nodiscard]] const Integer& at(std::size_t level)
    {
        while (powers_.size() <= level) {
            powers_.push_back(powers_.back() * powers_.back());
        }
        return powers_[level];
    }

private:
    std::vector<Integer> powers_{Integer(std::uint64_t{1} << (4 * digitsPerWord))};
};

std::uint64_t wordOf(std::string_view digits)
{
    std::uint64_t word = 0;
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), word, 16);
    if (error != std::errc() || end != digits.data() + digits.size()) {
        throw std::invalid_argument("NewType: invalid hexadecimal number");
    }
    return word;
}

Integer valueOf(std::string_view digits, HalvingPowers& powers)
{
    if (digits.size() <= digitsPerWord) {
        return Integer(wordOf(digits));
    }
    std::size_t level = 0;
    std::size_t lowDigits = digitsPerWord;
    while (2 * lowDigits < digits.size()) {
        lowDigits *= 2;
        ++level;
    }
    const std::string_view high = digits.substr(0, digits.size() - lowDigits);
    return valueOf(high, powers) * powers.at(level) + valueOf(digits.substr(high.size()), powers);
}

// The digits of a value below 16^(digitsPerWord * 2^level), with the zeros in front of them.
void appendDigits(const Integer& value, std::size_t level, HalvingPowers& powers, std::string& text)
{
    if (level == 0) {
        char digits[digitsPerWord];
        const auto [end, error] = std::to_chars(digits, digits + sizeof digits, value.toUint64(), 16);
        text.append(digitsPerWord - static_cast<std::size_t>(end - digits), '0');
        text.append(digits, end);
        return;
    }
    const Integer& half = powers.at(level - 1);
    if (value < half) {
        text.append(digitsPerWord << (level - 1), '0');
        appendDigits(value, level - 1, powers, text);
        return;
    }
    const Integer high = value / half;
    appendDigits(high, level - 1, powers, text);
    appendDigits(value - high * half, level - 1, powers, text);
}

}

Integer integerFromHexadecimal(std::string_view text)
{
    const bool negative = text.starts_with('-');
    if (negative) {
        text.remove_prefix(1);
    }
    if (text.starts_with("0x") || text.starts_with("0X")) {
        text.remove_prefix(2);
    }
    if (text.empty()) {
        throw std::invalid_argument("NewType: invalid hexadecimal number");
    }
    HalvingPowers powers;
    const Integer value = valueOf(text, powers);
    return negative ? -value : value;
}

std::string toHexadecimal(const Integer& value)
{
    if (value.isZero()) {
        return "0";
    }
    const Integer magnitude = Math::abs(value);
    HalvingPowers powers;
    std::size_t level = 0;
    while (magnitude >= powers.at(level)) {
        ++level;
    }
    std::string digits;
    digits.reserve(digitsPerWord << level);
    appendDigits(magnitude, level, powers, digits);
    digits.erase(0, digits.find_first_not_of('0'));
    return value.isNegative() ? "-" + digits : digits;
}

}
