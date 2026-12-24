#pragma once

#include <cstdint>

namespace NewType::Internal {

// Working digits beyond which a comparison or a rounding of real numbers gives up: Real::setDecisionDigits.
[[nodiscard]] std::int64_t decisionDigits() noexcept;
void setDecisionDigits(std::int64_t digits) noexcept;

}
