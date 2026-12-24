#pragma once

#include "NewType/DecimalNumber.hpp"

#include <string>
#include <string_view>

namespace NewType {

// Conversions with base 16, the fast way to exchange long integers with the types that store them in binary.

// "-7B", "7b" or "0x7b"; throws std::invalid_argument for anything else.
[[nodiscard]] Integer integerFromHexadecimal(std::string_view text);
// Small letters, without prefix: "-7b".
[[nodiscard]] std::string toHexadecimal(const Integer& value);

}
