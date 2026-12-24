#include "NewType/MemoryBudget.hpp"

#include "NewType/Allocator.hpp"
#include "NewType/Interruption.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <limits>

#if defined(_WIN32)
// The macros min and max would replace std::min and std::max.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

namespace NewType {

namespace {

std::uint64_t machineMemory() noexcept
{
#if defined(__EMSCRIPTEN__)
    return std::uint64_t{2} << 30;
#elif defined(_WIN32)
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof status;
    if (GlobalMemoryStatusEx(&status) != 0) {
        return status.ullTotalPhys;
    }
#elif defined(_SC_PHYS_PAGES) && defined(_SC_PAGESIZE)
    const long pages = sysconf(_SC_PHYS_PAGES);
    const long pageSize = sysconf(_SC_PAGESIZE);
    if (pages > 0 && pageSize > 0) {
        return static_cast<std::uint64_t>(pages) * static_cast<std::uint64_t>(pageSize);
    }
#endif
    return std::uint64_t{8} << 30;
}

// The memory of the machine, or the part of it that a container (docker run --memory) or a service leaves to the program.
std::uint64_t physicalMemory() noexcept
{
    std::uint64_t memory = machineMemory();
#if defined(__linux__)
    for (const char* const path : {"/sys/fs/cgroup/memory.max", "/sys/fs/cgroup/memory/memory.limit_in_bytes"}) {
        if (std::FILE* const file = std::fopen(path, "r")) {
            std::uint64_t limit = 0;
            // "max" is no limit.
            if (std::fscanf(file, "%" SCNu64, &limit) == 1 && limit != 0) {
                memory = std::min(memory, limit);
            }
            std::fclose(file);
        }
    }
#endif
    return memory;
}

// Made at the first need: the static objects of the program may already use the budget, or choose it.
std::atomic<std::uint64_t>& budget() noexcept
{
    static std::atomic<std::uint64_t> bytes{defaultMemoryBudget()};
    return bytes;
}

constinit std::atomic<std::uint64_t> used{0};

}

std::string memoryBudgetText(std::uint64_t bytes) { return bytes == unlimitedMemoryBudget ? "unlimited" : memorySizeText(bytes); }

std::string memorySizeText(std::uint64_t bytes)
{
    const auto withOneDecimal = [&](unsigned shift, const char* unit) {
        const auto tenths = static_cast<std::uint64_t>(std::llround(static_cast<double>(bytes) / static_cast<double>(std::uint64_t{1} << shift) * 10));
        return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + unit;
    };
    if (bytes >= std::uint64_t{1} << 40) {
        return withOneDecimal(40, " TB");
    }
    if (bytes >= std::uint64_t{1} << 30) {
        return withOneDecimal(30, " GB");
    }
    if (bytes >= std::uint64_t{1} << 20) {
        return withOneDecimal(20, " MB");
    }
    return std::to_string((bytes + 1023) / 1024) + " KB";
}

std::optional<std::uint64_t> parseMemorySize(std::string_view text)
{
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    if (text == "unlimited") {
        return unlimitedMemoryBudget;
    }
    std::uint64_t value = 0;
    std::size_t index = 0;
    for (; index < text.size() && std::isdigit(static_cast<unsigned char>(text[index])) != 0; ++index) {
        const auto digit = static_cast<std::uint64_t>(text[index] - '0');
        if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
            return std::nullopt;
        }
        value = value * 10 + digit;
    }
    if (index == 0 || value == 0) {
        return std::nullopt;
    }
    std::string_view unit = text.substr(index);
    if (!unit.empty() && (unit.back() == 'B' || unit.back() == 'b') && unit.size() <= 2) {
        unit.remove_suffix(1);
    }
    unsigned shift = 0;
    if (unit.size() == 1) {
        switch (std::toupper(static_cast<unsigned char>(unit.front()))) {
        case 'K':
            shift = 10;
            break;
        case 'M':
            shift = 20;
            break;
        case 'G':
            shift = 30;
            break;
        case 'T':
            shift = 40;
            break;
        default:
            return std::nullopt;
        }
    } else if (!unit.empty()) {
        return std::nullopt;
    }
    if (value > (std::numeric_limits<std::uint64_t>::max() >> shift)) {
        return std::nullopt;
    }
    return value << shift;
}

MemoryBudgetExceeded::MemoryBudgetExceeded(std::uint64_t requestedBytes, std::uint64_t bytesInUse, std::uint64_t budgetBytes)
    : std::length_error("NewType: the memory budget of " + memorySizeText(budgetBytes) + " is not enough: " + memorySizeText(requestedBytes) + " more are needed, " + memorySizeText(bytesInUse) + " are in use")
    , requestedBytes_(requestedBytes)
    , bytesInUse_(bytesInUse)
    , budgetBytes_(budgetBytes)
{
}

void setMemoryBudget(std::uint64_t bytes) noexcept
{
    // The blocks taken under the previous budget may be beyond this one.
    Internal::giveBackFreeBlocks();
    budget().store(bytes, std::memory_order_relaxed);
}

std::uint64_t memoryBudget() noexcept { return budget().load(std::memory_order_relaxed); }

std::uint64_t defaultMemoryBudget() noexcept { return physicalMemory() / 2; }

std::uint64_t memoryInUse() noexcept { return used.load(std::memory_order_relaxed) - Internal::bytesInFreeBlocks(); }

}

namespace NewType::Internal {

void takeFromMemoryBudget(std::uint64_t bytes)
{
    stopIfInterrupted();
    const std::uint64_t limit = memoryBudget();
    std::uint64_t inUse = used.load(std::memory_order_relaxed);
    // The bytes refused are never counted, not even for a moment: another thread would be refused what it can have.
    do {
        while (limit != unlimitedMemoryBudget && (bytes > limit || inUse > limit - bytes)) {
            if (!giveBackFreeBlocks()) {
                throw MemoryBudgetExceeded(bytes, inUse, limit);
            }
            inUse = used.load(std::memory_order_relaxed);
        }
    } while (!used.compare_exchange_weak(inUse, inUse + bytes, std::memory_order_relaxed));
}

void giveBackToMemoryBudget(std::uint64_t bytes) noexcept { used.fetch_sub(bytes, std::memory_order_relaxed); }

void requireMemoryForDigits(std::int64_t digits)
{
    // The functions take more than thirty times the memory of their result: eight bytes for eighteen digits.
    constexpr std::int64_t fewestDigitsWorthChecking = 1'000'000;
    constexpr double leastBytesPerDigit = 16.0 * 8 / 18;
    if (digits < fewestDigitsWorthChecking) {
        return;
    }
    const std::uint64_t limit = memoryBudget() != unlimitedMemoryBudget ? memoryBudget() : physicalMemory();
    const double needed = static_cast<double>(digits) * leastBytesPerDigit;
    if (needed > static_cast<double>(limit)) {
        throw MemoryBudgetExceeded(static_cast<std::uint64_t>(needed), memoryInUse(), limit);
    }
}

}
