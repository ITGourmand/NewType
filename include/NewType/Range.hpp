#pragma once

#include "NewType/DecimalNumber.hpp"

#include <concepts>
#include <cstddef>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace NewType {

// The numbers first, first + step, first + 2 step, ... that come before end: after it when the step is negative.
// Exact with any step: range(Decimal(0), Decimal(1), Decimal("0.1")) gives 0, 0.1, ..., 0.9.
template <class NumberType>
class NumberRange {
    static_assert(!std::same_as<NumberType, Fractional>, "0.9 + 0.3 is 0.2 in Fractional, so that a range of them may never end: use a range of Decimal");

public:
    class Iterator {
    public:
        using value_type = NumberType;
        using difference_type = std::ptrdiff_t;
        using reference = const NumberType&;
        using pointer = const NumberType*;
        using iterator_category = std::input_iterator_tag;

        Iterator(const NumberRange& range)
            : current_(range.first_)
            , range_(&range)
        {
        }

        [[nodiscard]] reference operator*() const noexcept { return current_; }
        [[nodiscard]] pointer operator->() const noexcept { return &current_; }
        Iterator& operator++()
        {
            current_ += range_->step_;
            return *this;
        }
        void operator++(int) { ++*this; }
        [[nodiscard]] friend bool operator==(const Iterator& iterator, std::default_sentinel_t)
        {
            return iterator.range_->descending_ ? !(iterator.current_ > iterator.range_->end_) : !(iterator.current_ < iterator.range_->end_);
        }

    private:
        NumberType current_;
        const NumberRange* range_;
    };

    // Throws std::invalid_argument for a zero step.
    NumberRange(NumberType first, NumberType end, NumberType step)
        : first_(std::move(first))
        , end_(std::move(end))
        , step_(std::move(step))
        , descending_(step_.isNegative())
    {
        if (step_.isZero()) {
            throw std::invalid_argument("NewType: the step of a range cannot be zero");
        }
    }

    [[nodiscard]] Iterator begin() const& { return Iterator(*this); }
    // The iterator would outlive its range.
    Iterator begin() const&& = delete;
    [[nodiscard]] std::default_sentinel_t end() const noexcept { return {}; }

private:
    NumberType first_;
    NumberType end_;
    NumberType step_;
    bool descending_;
};

// for (const Integer& index : range(Integer("10^19"))): from 0, by steps of 1.
template <class NumberType>
[[nodiscard]] NumberRange<NumberType> range(NumberType end)
{
    return NumberRange<NumberType>(NumberType(0), std::move(end), NumberType(1));
}

template <class NumberType>
[[nodiscard]] NumberRange<NumberType> range(NumberType first, NumberType end)
{
    return NumberRange<NumberType>(std::move(first), std::move(end), NumberType(1));
}

template <class NumberType>
[[nodiscard]] NumberRange<NumberType> range(NumberType first, NumberType end, NumberType step)
{
    return NumberRange<NumberType>(std::move(first), std::move(end), std::move(step));
}

}
