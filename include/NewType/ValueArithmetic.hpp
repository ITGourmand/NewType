#pragma once

#include "NewType/Magnitude.hpp"
#include "NewType/Value.hpp"

#include <compare>
#include <cstdint>

namespace NewType::Internal {

// Operators for the code of the library that computes with exact decimals.

[[nodiscard]] inline Value operator+(const Value& left, const Value& right) { return Value::add(left, right); }
[[nodiscard]] inline Value operator-(const Value& left, const Value& right) { return Value::subtract(left, right); }
[[nodiscard]] inline Value operator*(const Value& left, const Value& right) { return Value::multiply(left, right); }
[[nodiscard]] inline Value operator-(const Value& value) { return value.negated(); }
[[nodiscard]] inline bool operator==(const Value& left, const Value& right) { return Value::equal(left, right); }
[[nodiscard]] inline std::strong_ordering operator<=>(const Value& left, const Value& right) { return Value::compare(left, right) <=> 0; }

[[nodiscard]] inline Value integerValue(std::int64_t value) noexcept { return Value::fromSigned(value); }
[[nodiscard]] inline Value tenToThe(std::int64_t power) { return Value(false, powerOfTen(power)); }
// value * 10^power, exact.
[[nodiscard]] inline Value shifted(const Value& value, std::int64_t power)
{
    return power == 0 || value.isZero() ? value : Value(value.isNegative(), mulMagnitude(value.magnitude(), powerOfTen(power)));
}
[[nodiscard]] inline bool isInteger(const Value& value) noexcept { return value.isZero() || value.magnitude().lowestPosition() >= 0; }
// Precondition: the value is an integer.
[[nodiscard]] inline bool isOdd(const Value& value) noexcept { return value.magnitude().limbAt(0) % 2 != 0; }

}
