#pragma once

#include "NewType/Allocator.hpp"
#include "NewType/Base.hpp"
#include "NewType/SharedLimbs.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace NewType::Internal {

// Limb positions hold every decimal exponent from -maximumDecimalExponent to maximumDecimalExponent, and few others.
inline constexpr std::int64_t maximumLimbPosition = maximumDecimalExponent / digitsPerLimb + 1;

inline void checkLimbPosition(std::int64_t position)
{
    if (position > maximumLimbPosition || position < -maximumLimbPosition) {
        throw std::overflow_error("NewType: exponent out of range");
    }
}

enum class SegmentShape : std::uint8_t {
    Dense,
    Repeated,
    Periodic,
};

// The limbs [position, end()) of a magnitude in one shape: limbs of a shared block (Dense), one limb repeated
// (Repeated), or a shared block of limbs repeated (Periodic, the block being one period).
struct Segment {
    std::int64_t position = 0;
    std::uint64_t length = 0;
    SegmentShape shape = SegmentShape::Dense;
    Limb repeatedLimb = 0;
    // Dense: the index in the block of the limb at position. Periodic: its index in the period, which is the shortest
    // one of these limbs and has two limbs or more.
    std::uint64_t start = 0;
    SharedLimbs limbs;

    [[nodiscard]] std::int64_t end() const noexcept { return position + static_cast<std::int64_t>(length); }
    [[nodiscard]] Limb limbAt(std::int64_t at) const noexcept
    {
        const auto offset = static_cast<std::uint64_t>(at - position);
        switch (shape) {
        case SegmentShape::Dense:
            return limbs.data()[start + offset];
        case SegmentShape::Repeated:
            return repeatedLimb;
        default:
            return limbs.data()[(start + offset) % limbs.size()];
        }
    }
};

using Segments = std::vector<Segment, CountedAllocator<Segment>>;

// The segments of a magnitude, shared by its copies: in the allocation of the limbs when one block holds them and has
// no other use, or in one of their own.
class alignas(Segment) SegmentTable {
public:
    // Takes the segments over.
    [[nodiscard]] static SegmentTable* create(std::span<Segment> segments);
    // One dense segment, of the limbs of a block from the index start on.
    [[nodiscard]] static SegmentTable* create(std::int64_t position, std::uint64_t length, std::uint64_t start, SharedLimbs block);
    SegmentTable(const SegmentTable&) = delete;
    SegmentTable& operator=(const SegmentTable&) = delete;

    void retain() noexcept { references.fetch_add(1, std::memory_order_relaxed); }
    void release() noexcept;

    [[nodiscard]] std::span<const Segment> segments() const noexcept { return {reinterpret_cast<const Segment*>(this + 1), count}; }
    // The only segment, dense and shared with nothing, or null.
    [[nodiscard]] Segment* ownedSegment() noexcept
    {
        Segment* const segment = first();
        return count == 1 && references.load(std::memory_order_acquire) == 1 && segment->shape == SegmentShape::Dense && !segment->limbs.get()->isShared() ? segment : nullptr;
    }

private:
    explicit SegmentTable(std::size_t segmentCount) noexcept
        : count(segmentCount)
    {
    }
    ~SegmentTable() = default;

    // For a table without segments yet: in the only block of limbs, which may be null, or in an allocation.
    [[nodiscard]] static SegmentTable* createEmpty(std::size_t segmentCount, LimbBlock* onlyBlock);
    [[nodiscard]] static std::size_t bytesFor(std::size_t segmentCount) noexcept { return sizeof(SegmentTable) + segmentCount * sizeof(Segment); }
    [[nodiscard]] Segment* first() noexcept { return reinterpret_cast<Segment*>(this + 1); }

    std::atomic<std::size_t> references{1};
    std::size_t count;
};

// Limbs next to each other in memory, from a position on.
struct PlacedLimbs {
    std::int64_t position = 0;
    std::span<const Limb> limbs;

    [[nodiscard]] std::int64_t end() const noexcept { return position + static_cast<std::int64_t>(limbs.size()); }
};

// The sum of limb(p) (10^18)^p over limb positions p, which may be negative. Up to four limbs live in the object;
// more go into a table of segments separated by zeros, which copies share and operations reuse where the limbs do
// not change. The lowest and the highest limbs are never zero.
class Magnitude {
public:
    static constexpr std::uint32_t inlineCapacity = 4;

    class Builder;

    Magnitude() noexcept = default;
    Magnitude(const Magnitude& other) noexcept
        : lowest(other.lowest)
        , length(other.length)
        , storage(other.storage)
    {
        if (length == tableLength) [[unlikely]] {
            retainTable();
        }
    }
    Magnitude(Magnitude&& other) noexcept
        : lowest(other.lowest)
        , length(other.length)
        , storage(other.storage)
    {
        other.length = 0;
    }
    Magnitude& operator=(const Magnitude& other) noexcept
    {
        if (other.length == tableLength) [[unlikely]] {
            other.retainTable();
        }
        if (length == tableLength) [[unlikely]] {
            releaseTable();
        }
        lowest = other.lowest;
        length = other.length;
        storage = other.storage;
        return *this;
    }
    Magnitude& operator=(Magnitude&& other) noexcept
    {
        if (this != &other) {
            if (length == tableLength) [[unlikely]] {
                releaseTable();
            }
            lowest = other.lowest;
            length = other.length;
            storage = other.storage;
            other.length = 0;
        }
        return *this;
    }
    ~Magnitude()
    {
        if (length == tableLength) [[unlikely]] {
            releaseTable();
        }
    }

    [[nodiscard]] bool isZero() const noexcept { return length == 0; }
    [[nodiscard]] bool isInline() const noexcept { return length <= inlineCapacity; }
    // Preconditions: not zero.
    [[nodiscard]] std::int64_t lowestPosition() const noexcept { return length != tableLength ? lowest : storage.table->segments().front().position; }
    [[nodiscard]] std::int64_t highestPosition() const noexcept
    {
        return length != tableLength ? lowest + static_cast<std::int64_t>(length) - 1 : storage.table->segments().back().end() - 1;
    }
    [[nodiscard]] Limb limbAt(std::int64_t position) const noexcept
    {
        if (length != tableLength) [[likely]] {
            const std::int64_t offset = position - lowest;
            return offset >= 0 && offset < static_cast<std::int64_t>(length) ? storage.limbs[offset] : 0;
        }
        return tableLimbAt(position);
    }
    // Inline: the limbs from the lowest position. Large: none.
    [[nodiscard]] std::span<const Limb> inlineLimbs() const noexcept
    {
        return length != tableLength ? std::span<const Limb>(storage.limbs, length) : std::span<const Limb>();
    }

    // The limbs of an inline integer whose lowest one is at position 0; none for another number.
    [[nodiscard]] std::span<const Limb> limbsOfFewLimbInteger() const noexcept { return isInline() && lowest == 0 ? inlineLimbs() : std::span<const Limb>(); }
    // The integers below 10^18, zero included, are the numbers of counting loops: one limb at position 0.
    [[nodiscard]] bool isIntegerBelowLimbBase() const noexcept { return length == 0 || (length == 1 && lowest == 0); }
    // Precondition: isIntegerBelowLimbBase().
    [[nodiscard]] Limb integerBelowLimbBase() const noexcept { return length != 0 ? storage.limbs[0] : 0; }
    // The two functions below replace an inline magnitude by an integer: low + high * 10^18, both below 10^18.
    void becomeInteger(Limb low, Limb high = 0) noexcept
    {
        if (high == 0) {
            lowest = 0;
            length = low != 0 ? 1 : 0;
            storage.limbs[0] = low;
        } else if (low == 0) {
            lowest = 1;
            length = 1;
            storage.limbs[0] = high;
        } else {
            lowest = 0;
            length = 2;
            storage.limbs[0] = low;
            storage.limbs[1] = high;
        }
    }
    // Adds amount < 10^18 to, or subtracts it from, an inline integer of several limbs when only its lowest limb
    // changes and stays above zero: the step of a counter above 10^18. False when it does not apply.
    [[nodiscard]] bool adjustLowestLimbOfInteger(Limb amount, bool subtract) noexcept
    {
        if (length < 2 || length > inlineCapacity || lowest != 0) {
            return false;
        }
        const Limb limb = storage.limbs[0];
        if (subtract) {
            if (limb <= amount) {
                return false;
            }
            storage.limbs[0] = limb - amount;
        } else {
            if (limb + amount >= limbBase) {
                return false;
            }
            storage.limbs[0] = limb + amount;
        }
        return true;
    }
    // Any 64-bit integer.
    void becomeUnsigned(std::uint64_t value) noexcept
    {
        if (value < limbBase) [[likely]] {
            becomeInteger(value);
        } else {
            becomeInteger(value % limbBase, value / limbBase);
        }
    }
    [[nodiscard]] static Magnitude fromUnsigned(std::uint64_t value) noexcept
    {
        Magnitude result;
        result.becomeUnsigned(value);
        return result;
    }
    // Large: the segments, in increasing positions. Inline: none.
    [[nodiscard]] std::span<const Segment> segments() const noexcept { return length == tableLength ? storage.table->segments() : std::span<const Segment>(); }
    // The limbs from the lowest position to the highest when they lie in one place, inline or in one dense segment; no
    // limb otherwise.
    [[nodiscard]] PlacedLimbs contiguousLimbs() const noexcept
    {
        if (length != tableLength) {
            return {lowest, {storage.limbs, length}};
        }
        const std::span<const Segment> all = storage.table->segments();
        const Segment& segment = all.front();
        if (all.size() != 1 || segment.shape != SegmentShape::Dense) {
            return {};
        }
        return {segment.position, {segment.limbs.data() + segment.start, static_cast<std::size_t>(segment.length)}};
    }

    // The limbs of a block from position on, with zeros at either end: the magnitude keeps the block, unless few of its
    // limbs are left.
    [[nodiscard]] static Magnitude fromBlock(std::int64_t position, SharedLimbs block);
    // limbs from position on, with zeros at either end; inline when they fit.
    [[nodiscard]] static Magnitude fromFewLimbs(std::int64_t position, std::span<const Limb> limbs)
    {
        Magnitude result;
        result.becomeFewLimbs(position, limbs);
        return result;
    }
    // The same in place.
    void becomeFewLimbs(std::int64_t position, std::span<const Limb> limbs);
    // Multiplies by a power of 10^18: the limbs stay shared.
    void moveBy(std::int64_t positions);

    // The limbs from the lowest position to the highest when they lie in one place and no other magnitude uses them, for
    // their owner to change; none otherwise.
    [[nodiscard]] std::span<Limb> ownedLimbs() noexcept;
    // Whether the block of the owned limbs has room for one more above them, which appendOwnedLimb writes.
    [[nodiscard]] bool hasRoomAboveOwnedLimbs() const noexcept;
    void appendOwnedLimb(Limb limb) noexcept;
    // To call when the owned limbs may have become zero at either end.
    void dropZerosOfOwnedLimbs() noexcept;

    void swap(Magnitude& other) noexcept;

private:
    static constexpr std::uint32_t tableLength = std::numeric_limits<std::uint32_t>::max();

    // The table while length is tableLength, otherwise the limbs from the lowest position.
    union Storage {
        Limb limbs[inlineCapacity];
        SegmentTable* table;
    };

    std::int64_t lowest = 0;
    std::uint32_t length = 0;
    Storage storage{{}};

    void retainTable() const noexcept;
    void releaseTable() noexcept;
    [[nodiscard]] Limb tableLimbAt(std::int64_t position) const noexcept;
};

// Builds a magnitude from limbs given in increasing positions, with zeros between them. Zeros at both ends are
// dropped, and a magnitude of at most four limbs is inline.
class Magnitude::Builder {
public:
    Builder() noexcept = default;
    // Reserves room for that many limbs written one by one.
    explicit Builder(std::size_t expectedExplicitLimbs);
    Builder(const Builder&) = delete;
    Builder& operator=(const Builder&) = delete;
    ~Builder();

    // Room for count limbs at position, written by the caller before the next call.
    [[nodiscard]] Limb* extend(std::int64_t position, std::uint64_t count);
    void appendLimb(std::int64_t position, Limb limb);
    void appendLimbs(std::int64_t position, std::span<const Limb> limbs);
    void appendRepeated(std::int64_t position, std::uint64_t length, Limb limb);
    // The limbs [position, position + length) of a segment of another magnitude, shared rather than copied when long.
    void appendFrom(const Segment& segment, std::int64_t position, std::uint64_t length);
    void appendPeriodic(std::int64_t position, std::uint64_t length, SharedLimbs period, std::uint64_t phase);
    // All the limbs of a block written by the caller.
    void appendBlock(std::int64_t position, SharedLimbs block);
    [[nodiscard]] Magnitude finish();

private:
    static constexpr std::size_t smallCapacity = 10;

    Limb smallPending[smallCapacity];
    LimbBlock* pendingBlock = nullptr;
    std::size_t pendingCount = 0;
    std::int64_t pendingPosition = 0;
    std::int64_t nextPosition = std::numeric_limits<std::int64_t>::min();
    std::size_t expectedLimbs = 0;
    Segments segments;

    [[nodiscard]] Limb* pendingLimbs() noexcept { return pendingBlock != nullptr ? pendingBlock->data() : smallPending; }
    // The same when the limbs of the period are known not to have a shorter one.
    void appendShortestPeriod(std::int64_t position, std::uint64_t length, SharedLimbs period, std::uint64_t phase);
    void moveTo(std::int64_t position);
    // Extends a repeated segment ending at position by one limb when the limb is the same.
    [[nodiscard]] bool extendsRun(std::int64_t position, Limb limb) noexcept;
    void reservePending(std::size_t count);
    void closePending();
    [[nodiscard]] Magnitude finishSmall();
};

enum class PieceShape : std::uint8_t {
    Zero,
    Repeated,
    Dense,
    Periodic,
};

// Limbs [position, position + length) of a magnitude in one shape. Past the ends of a magnitude, a zero piece of
// unbounded length.
struct Piece {
    PieceShape shape = PieceShape::Zero;
    std::int64_t position = 0;
    std::uint64_t length = 0;
    Limb repeatedLimb = 0;
    // Dense: the limb at position.
    const Limb* limbs = nullptr;
    // Dense in a table, and Periodic: the segment of the limbs.
    const Segment* segment = nullptr;

    [[nodiscard]] Limb limbAt(std::uint64_t index) const noexcept
    {
        switch (shape) {
        case PieceShape::Zero:
            return 0;
        case PieceShape::Repeated:
            return repeatedLimb;
        case PieceShape::Dense:
            return limbs[index];
        default:
            return segment->limbAt(position + static_cast<std::int64_t>(index));
        }
    }
};

enum class Direction {
    Ascending,
    Descending,
};

// The pieces of a magnitude from a position on: going up from the low end, or down from the high end.
class PieceCursor {
public:
    static constexpr std::uint64_t unboundedLength = std::uint64_t{1} << 62;

    PieceCursor(const Magnitude& magnitude, Direction direction, std::int64_t from) noexcept;

    [[nodiscard]] const Piece& piece() const noexcept { return current; }
    [[nodiscard]] bool exhausted() const noexcept { return current.shape == PieceShape::Zero && current.length == unboundedLength; }
    // Consumes count <= piece().length limbs: the low end of the piece going up, its high end going down.
    void advance(std::uint64_t count) noexcept;

private:
    const Magnitude* magnitude;
    Direction direction;
    std::int64_t at;
    std::ptrdiff_t segmentIndex = 0;
    Piece current;

    void locate() noexcept;
};

}
