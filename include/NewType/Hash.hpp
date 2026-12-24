#pragma once

#include <cstddef>

namespace NewType {

class Giant;
class Number;
class Rational;
class Real;

namespace Internal {

class Value;

// A hash that depends on the value alone: the numbers that are equal have the same one, whatever their types and
// their forms. A fraction has the hash of Python: its value modulo the prime 2^61 - 1, or 2^31 - 1 on 32 bits.
[[nodiscard]] std::size_t hashOf(const Value& value);
[[nodiscard]] std::size_t hashOf(const Rational& value);
[[nodiscard]] std::size_t hashOf(const Giant& value);
// An irrational number is known by its first digits. Throws Undecidable when they cannot be told.
[[nodiscard]] std::size_t hashOf(const Real& value);
[[nodiscard]] std::size_t hashOf(const Number& value);

}

}
