#include "NewType/MagnitudeStorage.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <exception>
#include <memory>
#include <new>
#include <utility>

namespace NewType::Internal {

SegmentTable* SegmentTable::createEmpty(std::size_t segmentCount, LimbBlock* onlyBlock)
{
    static_assert(sizeof(SegmentTable) + sizeof(Segment) <= LimbBlock::bytesForTable && alignof(SegmentTable) <= __STDCPP_DEFAULT_NEW_ALIGNMENT__);
    const bool isInItsBlock = onlyBlock != nullptr && !onlyBlock->isShared();
    return new (isInItsBlock ? onlyBlock->roomForTable() : allocateCounted(bytesFor(segmentCount))) SegmentTable(segmentCount);
}

SegmentTable* SegmentTable::create(std::span<Segment> segments)
{
    SegmentTable* const table = createEmpty(segments.size(), segments.size() == 1 ? segments.front().limbs.get() : nullptr);
    std::uninitialized_move(segments.begin(), segments.end(), table->first());
    return table;
}

SegmentTable* SegmentTable::create(std::int64_t position, std::uint64_t length, std::uint64_t start, SharedLimbs block)
{
    SegmentTable* const table = createEmpty(1, block.get());
    new (table->first()) Segment{position, length, SegmentShape::Dense, 0, start, std::move(block)};
    return table;
}

void SegmentTable::release() noexcept
{
    // Nobody else can copy the only reference.
    if (references.load(std::memory_order_acquire) == 1 || references.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        // This block may have its last reference here, and the table ends with it.
        const bool isInItsBlock = first()->limbs && first()->limbs.get()->roomForTable() == this;
        const SharedLimbs block = isInItsBlock ? std::move(first()->limbs) : SharedLimbs();
        const std::size_t bytes = bytesFor(count);
        std::destroy_n(first(), count);
        this->~SegmentTable();
        if (!isInItsBlock) {
            freeCounted(this, bytes);
        }
    }
}

void Magnitude::retainTable() const noexcept { storage.table->retain(); }

void Magnitude::releaseTable() noexcept { storage.table->release(); }

void Magnitude::swap(Magnitude& other) noexcept
{
    std::swap(lowest, other.lowest);
    std::swap(length, other.length);
    std::swap(storage, other.storage);
}

Limb Magnitude::tableLimbAt(std::int64_t position) const noexcept
{
    const std::span<const Segment> all = storage.table->segments();
    const auto after = std::upper_bound(all.begin(), all.end(), position, [](std::int64_t at, const Segment& segment) { return at < segment.position; });
    if (after == all.begin()) {
        return 0;
    }
    const Segment& segment = *(after - 1);
    return position < segment.end() ? segment.limbAt(position) : 0;
}

namespace {

// Whether a block takes far more memory than the limbs that a number uses in it, which then get a block of their own.
constexpr bool isTooLongFor(std::size_t blockLength, std::uint64_t usedLength) noexcept { return blockLength / 16 > usedLength; }

}

Magnitude Magnitude::fromBlock(std::int64_t position, SharedLimbs block)
{
    const std::span<const Limb> limbs(block.data(), block.size());
    std::size_t first = 0;
    std::size_t last = limbs.size();
    while (first < last && limbs[first] == 0) {
        ++first;
    }
    while (last > first && limbs[last - 1] == 0) {
        --last;
    }
    if (last - first <= inlineCapacity || isTooLongFor(limbs.size(), last - first)) {
        return fromFewLimbs(position + static_cast<std::int64_t>(first), limbs.subspan(first, last - first));
    }
    checkLimbPosition(position + static_cast<std::int64_t>(first));
    checkLimbPosition(position + static_cast<std::int64_t>(last) - 1);
    Magnitude result;
    result.storage.table = SegmentTable::create(position + static_cast<std::int64_t>(first), last - first, first, std::move(block));
    result.length = tableLength;
    return result;
}

void Magnitude::becomeFewLimbs(std::int64_t position, std::span<const Limb> limbs)
{
    std::size_t first = 0;
    std::size_t last = limbs.size();
    while (first < last && limbs[first] == 0) {
        ++first;
    }
    while (last > first && limbs[last - 1] == 0) {
        --last;
    }
    if (last - first > inlineCapacity) [[unlikely]] {
        SharedLimbs block = SharedLimbs::ofSize(last - first);
        std::memcpy(block.get()->data(), limbs.data() + first, (last - first) * sizeof(Limb));
        *this = fromBlock(position + static_cast<std::int64_t>(first), std::move(block));
        return;
    }
    if (first == last) {
        *this = Magnitude();
        return;
    }
    const std::int64_t low = position + static_cast<std::int64_t>(first);
    const std::int64_t high = position + static_cast<std::int64_t>(last) - 1;
    if (low < -maximumLimbPosition || high > maximumLimbPosition) [[unlikely]] {
        checkLimbPosition(low);
        checkLimbPosition(high);
    }
    // The limbs may be the limbs of this magnitude.
    Limb kept[inlineCapacity];
    const std::size_t count = last - first;
    for (std::size_t index = 0; index < count; ++index) {
        kept[index] = limbs[first + index];
    }
    if (length == tableLength) [[unlikely]] {
        releaseTable();
    }
    for (std::size_t index = 0; index < count; ++index) {
        storage.limbs[index] = kept[index];
    }
    lowest = low;
    length = static_cast<std::uint32_t>(count);
}

void Magnitude::moveBy(std::int64_t positions)
{
    if (isZero() || positions == 0) {
        return;
    }
    checkLimbPosition(lowestPosition() + positions);
    checkLimbPosition(highestPosition() + positions);
    if (length != tableLength) {
        lowest += positions;
        return;
    }
    const std::span<const Segment> all = storage.table->segments();
    Segments moved(all.begin(), all.end());
    for (Segment& segment : moved) {
        segment.position += positions;
    }
    SegmentTable* const table = SegmentTable::create(moved);
    releaseTable();
    storage.table = table;
}

std::span<Limb> Magnitude::ownedLimbs() noexcept
{
    const Segment* const segment = length == tableLength ? storage.table->ownedSegment() : nullptr;
    return segment == nullptr ? std::span<Limb>() : std::span<Limb>(segment->limbs.get()->data() + segment->start, static_cast<std::size_t>(segment->length));
}

bool Magnitude::hasRoomAboveOwnedLimbs() const noexcept
{
    const Segment& segment = storage.table->segments().front();
    return segment.start + segment.length < segment.limbs.size() && segment.end() < maximumLimbPosition;
}

void Magnitude::appendOwnedLimb(Limb limb) noexcept
{
    Segment& segment = *storage.table->ownedSegment();
    segment.limbs.get()->data()[segment.start + segment.length] = limb;
    ++segment.length;
}

void Magnitude::dropZerosOfOwnedLimbs() noexcept
{
    Segment& segment = *storage.table->ownedSegment();
    const Limb* const limbs = segment.limbs.data();
    while (segment.length != 0 && limbs[segment.start + segment.length - 1] == 0) {
        --segment.length;
    }
    while (segment.length != 0 && limbs[segment.start] == 0) {
        ++segment.start;
        ++segment.position;
        --segment.length;
    }
    if (segment.length <= inlineCapacity || isTooLongFor(segment.limbs.size(), segment.length)) {
        try {
            becomeFewLimbs(segment.position, {limbs + segment.start, static_cast<std::size_t>(segment.length)});
        } catch (const std::exception&) {
            // Without memory for another block, the number keeps this one.
        }
    }
}

namespace {

// Shorter shared ranges are copied: a segment costs more than a few limbs.
constexpr std::uint64_t shortestSharedLength = 16;
// Shorter gaps inside explicit limbs are written as zeros.
constexpr std::int64_t longestFilledGap = 4;

}

Magnitude::Builder::Builder(std::size_t expectedExplicitLimbs)
    : expectedLimbs(expectedExplicitLimbs)
{
}

Magnitude::Builder::~Builder()
{
    if (pendingBlock != nullptr) {
        pendingBlock->release();
    }
}

void Magnitude::Builder::reservePending(std::size_t count)
{
    const std::size_t capacity = pendingBlock != nullptr ? pendingBlock->capacity() : smallCapacity;
    if (pendingCount + count <= capacity) {
        return;
    }
    const std::size_t newCapacity = std::max({pendingCount + count, 2 * capacity, expectedLimbs});
    LimbBlock* grown = LimbBlock::create(newCapacity);
    std::memcpy(grown->data(), pendingLimbs(), pendingCount * sizeof(Limb));
    if (pendingBlock != nullptr) {
        pendingBlock->release();
    }
    pendingBlock = grown;
}

// Between the explicit limbs and position: a short gap of zeros stays in them, a longer one ends them.
void Magnitude::Builder::moveTo(std::int64_t position)
{
    assert(position >= nextPosition);
    if (pendingCount != 0 && position != nextPosition) {
        if (position - nextPosition <= longestFilledGap) {
            const auto gap = static_cast<std::size_t>(position - nextPosition);
            reservePending(gap);
            std::fill_n(pendingLimbs() + pendingCount, gap, Limb{0});
            pendingCount += gap;
        } else {
            closePending();
        }
    }
    nextPosition = position;
}

Limb* Magnitude::Builder::extend(std::int64_t position, std::uint64_t count)
{
    requireLimbCount(count);
    moveTo(position);
    if (pendingCount == 0) {
        pendingPosition = position;
    }
    const auto length = static_cast<std::size_t>(count);
    reservePending(length);
    Limb* const room = pendingLimbs() + pendingCount;
    pendingCount += length;
    nextPosition = position + static_cast<std::int64_t>(count);
    return room;
}

bool Magnitude::Builder::extendsRun(std::int64_t position, Limb limb) noexcept
{
    if (pendingCount != 0 || segments.empty() || limb == 0) {
        return false;
    }
    Segment& last = segments.back();
    if (last.shape != SegmentShape::Repeated || last.repeatedLimb != limb || last.end() != position) {
        return false;
    }
    ++last.length;
    nextPosition = position + 1;
    return true;
}

void Magnitude::Builder::appendLimb(std::int64_t position, Limb limb)
{
    if (!extendsRun(position, limb)) {
        *extend(position, 1) = limb;
    }
}

void Magnitude::Builder::appendLimbs(std::int64_t position, std::span<const Limb> limbs)
{
    while (!limbs.empty() && extendsRun(position, limbs.front())) {
        limbs = limbs.subspan(1);
        ++position;
    }
    if (!limbs.empty()) {
        std::memcpy(extend(position, limbs.size()), limbs.data(), limbs.size() * sizeof(Limb));
    }
}

void Magnitude::Builder::appendRepeated(std::int64_t position, std::uint64_t length, Limb limb)
{
    if (limb == 0 || length == 0) {
        return;
    }
    if (length <= 2 && !(pendingCount == 0 && !segments.empty() && segments.back().shape == SegmentShape::Repeated && segments.back().repeatedLimb == limb && segments.back().end() == position)) {
        std::fill_n(extend(position, length), length, limb);
        return;
    }
    moveTo(position);
    // Equal limbs written just before join the run.
    if (pendingCount != 0 && nextPosition == position) {
        const Limb* const limbs = pendingLimbs();
        std::size_t equal = 0;
        while (equal < pendingCount && limbs[pendingCount - 1 - equal] == limb) {
            ++equal;
        }
        pendingCount -= equal;
        position -= static_cast<std::int64_t>(equal);
        length += equal;
    }
    closePending();
    if (!segments.empty() && segments.back().shape == SegmentShape::Repeated && segments.back().repeatedLimb == limb && segments.back().end() == position) {
        segments.back().length += length;
    } else {
        Segment segment;
        segment.position = position;
        segment.length = length;
        segment.shape = SegmentShape::Repeated;
        segment.repeatedLimb = limb;
        segments.push_back(std::move(segment));
    }
    nextPosition = position + static_cast<std::int64_t>(length);
}

void Magnitude::Builder::appendFrom(const Segment& segment, std::int64_t position, std::uint64_t length)
{
    if (length == 0) {
        return;
    }
    const auto offset = static_cast<std::uint64_t>(position - segment.position);
    switch (segment.shape) {
    case SegmentShape::Repeated:
        appendRepeated(position, length, segment.repeatedLimb);
        return;
    case SegmentShape::Dense:
        if (length < shortestSharedLength || isTooLongFor(segment.limbs.size(), length)) {
            appendLimbs(position, std::span<const Limb>(segment.limbs.data() + segment.start + offset, static_cast<std::size_t>(length)));
            return;
        }
        moveTo(position);
        closePending();
        if (!segments.empty()) {
            Segment& previous = segments.back();
            if (previous.shape == SegmentShape::Dense && previous.limbs.get() == segment.limbs.get() && previous.end() == position && previous.start + previous.length == segment.start + offset) {
                previous.length += length;
                nextPosition = position + static_cast<std::int64_t>(length);
                return;
            }
        }
        {
            Segment shared;
            shared.position = position;
            shared.length = length;
            shared.start = segment.start + offset;
            shared.limbs = segment.limbs;
            segments.push_back(std::move(shared));
        }
        nextPosition = position + static_cast<std::int64_t>(length);
        return;
    case SegmentShape::Periodic:
        appendShortestPeriod(position, length, segment.limbs, segment.start + offset);
        return;
    }
}

namespace {

// The shortest period of a block that repeats without end: a divisor of its length, whose prime factors are tried.
std::size_t shortestPeriodOf(std::span<const Limb> block) noexcept
{
    std::size_t period = block.size();
    std::size_t left = period;
    for (std::size_t factor = 2; left > 1; ++factor) {
        if (factor * factor > left) {
            factor = left;
        }
        for (; left % factor == 0; left /= factor) {
            const std::size_t shorter = period / factor;
            if (std::equal(block.begin() + static_cast<std::ptrdiff_t>(shorter), block.begin() + static_cast<std::ptrdiff_t>(period), block.begin())) {
                period = shorter;
            }
        }
    }
    return period;
}

}

void Magnitude::Builder::appendPeriodic(std::int64_t position, std::uint64_t length, SharedLimbs period, std::uint64_t phase)
{
    const std::span<const Limb> limbs(period.data(), period.size());
    const std::size_t shortest = shortestPeriodOf(limbs);
    if (shortest == 1) {
        appendRepeated(position, length, limbs.front());
        return;
    }
    if (shortest != limbs.size()) {
        const SharedLimbs shorter = SharedLimbs::ofSize(shortest);
        std::copy_n(limbs.begin(), shortest, shorter.get()->data());
        period = shorter;
    }
    appendShortestPeriod(position, length, std::move(period), phase);
}

void Magnitude::Builder::appendShortestPeriod(std::int64_t position, std::uint64_t length, SharedLimbs period, std::uint64_t phase)
{
    if (length == 0) {
        return;
    }
    const std::size_t periodLength = period.size();
    if (length < 2 * periodLength) {
        Limb* const room = extend(position, length);
        for (std::uint64_t index = 0; index < length; ++index) {
            room[index] = period.data()[(phase + index) % periodLength];
        }
        return;
    }
    moveTo(position);
    closePending();
    Segment segment;
    segment.position = position;
    segment.length = length;
    segment.shape = SegmentShape::Periodic;
    segment.start = phase % periodLength;
    segment.limbs = std::move(period);
    segments.push_back(std::move(segment));
    nextPosition = position + static_cast<std::int64_t>(length);
}

void Magnitude::Builder::appendBlock(std::int64_t position, SharedLimbs block)
{
    if (block.size() == 0) {
        return;
    }
    moveTo(position);
    closePending();
    Segment segment;
    segment.position = position;
    segment.length = block.size();
    segment.limbs = std::move(block);
    nextPosition = segment.end();
    segments.push_back(std::move(segment));
}

void Magnitude::Builder::closePending()
{
    if (pendingCount == 0) {
        return;
    }
    LimbBlock* block = pendingBlock;
    if (block == nullptr || block->capacity() - pendingCount > pendingCount / 4) {
        block = LimbBlock::create(pendingCount);
        std::memcpy(block->data(), pendingLimbs(), pendingCount * sizeof(Limb));
    } else {
        pendingBlock = nullptr;
    }
    block->resize(pendingCount);
    Segment segment;
    segment.position = pendingPosition;
    segment.length = pendingCount;
    segment.limbs = SharedLimbs(block);
    segments.push_back(std::move(segment));
    pendingCount = 0;
}

namespace {

// What is left of a long difference may be short: it moves to a block of its length.
void leaveBlockTooLong(Segment& segment)
{
    if (segment.shape != SegmentShape::Dense || !isTooLongFor(segment.limbs.size(), segment.length)) {
        return;
    }
    SharedLimbs block = SharedLimbs::ofSize(segment.length);
    std::memcpy(block.get()->data(), segment.limbs.data() + segment.start, static_cast<std::size_t>(segment.length) * sizeof(Limb));
    segment.limbs = std::move(block);
    segment.start = 0;
}

// Drops the zero limbs at both ends of the segments, and the memory that they took.
void trimZeroEnds(Segments& segments)
{
    std::size_t first = 0;
    while (first < segments.size()) {
        Segment& segment = segments[first];
        while (segment.length != 0 && segment.limbAt(segment.position) == 0) {
            ++segment.position;
            --segment.length;
            segment.start = segment.shape == SegmentShape::Periodic ? (segment.start + 1) % segment.limbs.size() : segment.start + 1;
        }
        if (segment.length != 0) {
            break;
        }
        ++first;
    }
    segments.erase(segments.begin(), segments.begin() + static_cast<std::ptrdiff_t>(first));
    while (!segments.empty()) {
        Segment& segment = segments.back();
        while (segment.length != 0 && segment.limbAt(segment.end() - 1) == 0) {
            --segment.length;
        }
        if (segment.length != 0) {
            break;
        }
        segments.pop_back();
    }
    if (!segments.empty()) {
        leaveBlockTooLong(segments.front());
        leaveBlockTooLong(segments.back());
    }
}

}

Magnitude Magnitude::Builder::finishSmall()
{
    const Limb* limbs = pendingLimbs();
    std::size_t first = 0;
    std::size_t last = pendingCount;
    while (first < last && limbs[first] == 0) {
        ++first;
    }
    while (last > first && limbs[last - 1] == 0) {
        --last;
    }
    Magnitude result;
    if (first == last) {
        return result;
    }
    if (last - first <= inlineCapacity) {
        result.lowest = pendingPosition + static_cast<std::int64_t>(first);
        checkLimbPosition(result.lowest);
        checkLimbPosition(pendingPosition + static_cast<std::int64_t>(last) - 1);
        result.length = static_cast<std::uint32_t>(last - first);
        std::copy(limbs + first, limbs + last, result.storage.limbs);
        pendingCount = 0;
        return result;
    }
    closePending();
    return finish();
}

Magnitude Magnitude::Builder::finish()
{
    if (segments.empty() && pendingCount != 0) {
        return finishSmall();
    }
    closePending();
    trimZeroEnds(segments);
    Magnitude result;
    if (segments.empty()) {
        return result;
    }
    const std::int64_t low = segments.front().position;
    const std::int64_t high = segments.back().end() - 1;
    checkLimbPosition(low);
    checkLimbPosition(high);
    if (high - low < static_cast<std::int64_t>(inlineCapacity)) {
        result.lowest = low;
        result.length = static_cast<std::uint32_t>(high - low + 1);
        for (const Segment& segment : segments) {
            for (std::int64_t position = segment.position; position < segment.end(); ++position) {
                result.storage.limbs[position - low] = segment.limbAt(position);
            }
        }
        segments.clear();
        return result;
    }
    result.storage.table = SegmentTable::create(segments);
    result.length = tableLength;
    segments.clear();
    return result;
}

PieceCursor::PieceCursor(const Magnitude& magnitude, Direction direction, std::int64_t from) noexcept
    : magnitude(&magnitude)
    , direction(direction)
    , at(from)
{
    const std::span<const Segment> all = magnitude.segments();
    if (direction == Direction::Ascending) {
        segmentIndex = std::upper_bound(all.begin(), all.end(), from, [](std::int64_t position, const Segment& segment) { return position < segment.end(); }) - all.begin();
    } else {
        segmentIndex = (std::upper_bound(all.begin(), all.end(), from, [](std::int64_t position, const Segment& segment) { return position < segment.position; }) - all.begin()) - 1;
    }
    locate();
}

void PieceCursor::advance(std::uint64_t count) noexcept
{
    assert(count <= current.length);
    if (direction == Direction::Ascending) {
        at += static_cast<std::int64_t>(count);
        const std::span<const Segment> all = magnitude->segments();
        if (segmentIndex < static_cast<std::ptrdiff_t>(all.size()) && at >= all[segmentIndex].end()) {
            ++segmentIndex;
        }
    } else {
        at -= static_cast<std::int64_t>(count);
        const std::span<const Segment> all = magnitude->segments();
        if (segmentIndex >= 0 && segmentIndex < static_cast<std::ptrdiff_t>(all.size()) && at < all[segmentIndex].position) {
            --segmentIndex;
        }
    }
    locate();
}

void PieceCursor::locate() noexcept
{
    current = Piece();
    const bool ascending = direction == Direction::Ascending;
    const auto zeroUntil = [&](std::int64_t boundary) {
        if (ascending) {
            current.position = at;
            current.length = static_cast<std::uint64_t>(boundary - at);
        } else {
            current.position = boundary + 1;
            current.length = static_cast<std::uint64_t>(at - boundary);
        }
    };
    const auto unbounded = [&] {
        current.length = unboundedLength;
        current.position = ascending ? at : at - static_cast<std::int64_t>(unboundedLength) + 1;
    };
    if (magnitude->isZero()) {
        unbounded();
        return;
    }
    if (magnitude->isInline()) {
        const std::span<const Limb> limbs = magnitude->inlineLimbs();
        const std::int64_t low = magnitude->lowestPosition();
        const std::int64_t high = magnitude->highestPosition();
        if (ascending ? at > high : at < low) {
            unbounded();
        } else if (ascending ? at < low : at > high) {
            zeroUntil(ascending ? low : high);
        } else {
            current.shape = PieceShape::Dense;
            current.position = ascending ? at : low;
            current.length = static_cast<std::uint64_t>(ascending ? high - at + 1 : at - low + 1);
            current.limbs = limbs.data() + (current.position - low);
        }
        return;
    }
    const std::span<const Segment> all = magnitude->segments();
    if (segmentIndex < 0 || segmentIndex >= static_cast<std::ptrdiff_t>(all.size())) {
        unbounded();
        return;
    }
    const Segment& segment = all[segmentIndex];
    if (ascending ? at < segment.position : at >= segment.end()) {
        zeroUntil(ascending ? segment.position : segment.end() - 1);
        return;
    }
    current.position = ascending ? at : segment.position;
    current.length = static_cast<std::uint64_t>(ascending ? segment.end() - at : at - segment.position + 1);
    current.segment = &segment;
    switch (segment.shape) {
    case SegmentShape::Dense:
        current.shape = PieceShape::Dense;
        current.limbs = segment.limbs.data() + segment.start + static_cast<std::uint64_t>(current.position - segment.position);
        break;
    case SegmentShape::Repeated:
        current.shape = PieceShape::Repeated;
        current.repeatedLimb = segment.repeatedLimb;
        break;
    case SegmentShape::Periodic:
        current.shape = PieceShape::Periodic;
        break;
    }
}

}
