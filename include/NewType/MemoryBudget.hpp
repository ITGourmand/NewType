#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace NewType {

// The digits of the numbers and the buffers of the computations in progress take their memory from one budget,
// shared by the whole program. A computation that would go beyond it throws MemoryBudgetExceeded before allocating,
// instead of exhausting the machine. The default budget is half of the memory of the machine, or of its container.
class MemoryBudgetExceeded : public std::length_error {
public:
    MemoryBudgetExceeded(std::uint64_t requestedBytes, std::uint64_t bytesInUse, std::uint64_t budgetBytes);

    [[nodiscard]] std::uint64_t requestedBytes() const noexcept { return requestedBytes_; }
    [[nodiscard]] std::uint64_t bytesInUse() const noexcept { return bytesInUse_; }
    [[nodiscard]] std::uint64_t budgetBytes() const noexcept { return budgetBytes_; }

private:
    std::uint64_t requestedBytes_;
    std::uint64_t bytesInUse_;
    std::uint64_t budgetBytes_;
};

inline constexpr std::uint64_t unlimitedMemoryBudget = 0;

// unlimitedMemoryBudget removes the limit.
void setMemoryBudget(std::uint64_t bytes) noexcept;
[[nodiscard]] std::uint64_t memoryBudget() noexcept;
[[nodiscard]] std::uint64_t defaultMemoryBudget() noexcept;
[[nodiscard]] std::uint64_t memoryInUse() noexcept;

// "1048576", "512K", "512MB", "2G", "1T" (powers of 1024), or "unlimited"; nothing for another text.
[[nodiscard]] std::optional<std::uint64_t> parseMemorySize(std::string_view text);
// "2.0 GB", "512.0 MB", "12 KB", "0 KB".
[[nodiscard]] std::string memorySizeText(std::uint64_t bytes);
// The same for a budget, which may be "unlimited".
[[nodiscard]] std::string memoryBudgetText(std::uint64_t bytes);

}

namespace NewType::Internal {

// Every allocation of digits goes through these two: the first throws MemoryBudgetExceeded, and is a place where a
// computation may be interrupted.
void takeFromMemoryBudget(std::uint64_t bytes);
void giveBackToMemoryBudget(std::uint64_t bytes) noexcept;

// Refuses with MemoryBudgetExceeded, before it starts, the computation of a root or of a function to so many digits
// that it cannot end within the budget, or within the memory of the machine when there is no budget.
void requireMemoryForDigits(std::int64_t digits);

}
