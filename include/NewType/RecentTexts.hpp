#pragma once

#include "NewType/ExactFraction.hpp"
#include "NewType/Value.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>

namespace NewType::Internal {

// The last short texts that a thread has read, with their values: in a loop, total += Decimal("0.1") and
// index < Integer("10^19") read their text once, then know it by its address and its characters. `Reader` tells apart
// the types that read the same text differently.
template <class Reader>
class RecentTexts {
public:
    [[nodiscard]] static std::optional<Value> valueOf(std::string_view text)
    {
        const Entry* const entry = entryWith(text);
        return entry != nullptr ? std::optional(entry->numerator.value()) : std::nullopt;
    }
    [[nodiscard]] static std::optional<ExactFraction> fractionOf(std::string_view text)
    {
        const Entry* const entry = entryWith(text);
        return entry != nullptr ? std::optional(ExactFraction::fromReduced(entry->numerator.value(), entry->denominator.value().magnitude())) : std::nullopt;
    }

    static void keep(std::string_view text, const Value& value) noexcept { keep(text, value, Value::fromUnsigned(1)); }
    static void keep(std::string_view text, const ExactFraction& fraction) noexcept { keep(text, fraction.numerator(), Value(false, fraction.denominator())); }

private:
    static constexpr std::size_t longestText = 24;
    static constexpr std::size_t mostLimbs = 2;

    // A value of few limbs, without the destructor of a Value.
    struct SmallValue {
        std::array<Limb, mostLimbs> limbs{};
        std::int64_t lowest = 0;
        std::uint32_t length = 0;
        bool negative = false;

        [[nodiscard]] static bool holds(const Value& value) noexcept { return value.magnitude().isInline() && value.magnitude().inlineLimbs().size() <= mostLimbs; }
        [[nodiscard]] static SmallValue of(const Value& value) noexcept
        {
            const std::span<const Limb> limbs = value.magnitude().inlineLimbs();
            SmallValue small;
            std::copy(limbs.begin(), limbs.end(), small.limbs.begin());
            small.lowest = value.magnitude().lowestPosition();
            small.length = static_cast<std::uint32_t>(limbs.size());
            small.negative = value.isNegative();
            return small;
        }
        [[nodiscard]] Value value() const { return Value(negative, Magnitude::fromFewLimbs(lowest, std::span<const Limb>(limbs.data(), length))); }
    };

    struct Entry {
        const char* address = nullptr;
        std::array<char, longestText> characters{};
        std::uint32_t length = 0;
        SmallValue numerator;
        SmallValue denominator;
    };

    static inline constinit thread_local std::array<Entry, 8> entries{};

    [[nodiscard]] static Entry& entryFor(std::string_view text) noexcept
    {
        constexpr std::uint64_t goldenRatio = 0x9E3779B97F4A7C15;
        return entries[(reinterpret_cast<std::uintptr_t>(text.data()) * goldenRatio) >> 61];
    }

    [[nodiscard]] static const Entry* entryWith(std::string_view text) noexcept
    {
        const Entry& entry = entryFor(text);
        const bool isSameText = entry.address == text.data() && entry.length == text.size() && !text.empty() && std::memcmp(entry.characters.data(), text.data(), text.size()) == 0;
        return isSameText ? &entry : nullptr;
    }

    static void keep(std::string_view text, const Value& numerator, const Value& denominator) noexcept
    {
        if (text.size() > longestText || !SmallValue::holds(numerator) || !SmallValue::holds(denominator)) {
            return;
        }
        Entry& entry = entryFor(text);
        entry.address = text.data();
        entry.length = static_cast<std::uint32_t>(text.size());
        std::copy(text.begin(), text.end(), entry.characters.begin());
        entry.numerator = SmallValue::of(numerator);
        entry.denominator = SmallValue::of(denominator);
    }
};

}
