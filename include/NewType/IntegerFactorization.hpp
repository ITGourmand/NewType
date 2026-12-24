#pragma once

#include "NewType/DecimalNumber.hpp"

#include <cstdint>
#include <vector>

namespace NewType::Internal {

struct IntegerFactor {
    Integer base;
    std::uint64_t exponent;
};

// The prime factors of an integer >= 1, in increasing order. A number too large to be factored keeps a last factor
// that may not be prime, once its small factors and its exact roots are taken out.
[[nodiscard]] std::vector<IntegerFactor> factorsOf(const Integer& value);

}
