#include "NewType/Magnitude.hpp"

#include "NewType/Division.hpp"
#include "NewType/GreatestCommonDivisor.hpp"
#include "NewType/Interruption.hpp"
#include "NewType/Multiplication.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace NewType::Internal {

namespace {

constexpr Limb highestLimb = limbBase - 1;
// The kernels work on limbs written one by one: at most this many, about 2.4 billion digits.
constexpr std::uint64_t maximumDenseLimbs = std::uint64_t{1} << 27;

void requireDenseLength(std::uint64_t limbs)
{
    if (limbs > maximumDenseLimbs) {
        throw std::length_error("NewType: " + std::to_string(limbs * digitsPerLimb) + " digits are too many for this operation, which writes them one by one: at most " + std::to_string(maximumDenseLimbs * digitsPerLimb));
    }
}

// Pieces separated by fewer zero limbs always go into the same block of a product.
constexpr std::int64_t shortestBlockGap = 64;
// Runs of equal limbs at least this long become repeated segments when limbs are stored.
constexpr std::size_t shortestStoredRun = 32;

struct Addition {
    static Limb step(Limb left, Limb right, Limb& carry) noexcept { return addWithCarry(left, right, carry); }
};

struct Subtraction {
    static Limb step(Limb left, Limb right, Limb& borrow) noexcept { return subtractWithBorrow(left, right, borrow); }
};

// By one limb, which is every limb of the right operand.
struct Multiplication {
    static Limb step(Limb left, Limb right, Limb& carry) noexcept
    {
        const WordDivision split = divideByLimbBase(static_cast<Uint128>(left) * right + carry);
        carry = split.quotient;
        return split.remainder;
    }
};

// The limbs [offset, offset + length) of an ascending piece.
void appendPiece(Magnitude::Builder& builder, const Piece& piece, std::uint64_t offset, std::uint64_t length)
{
    if (length == 0) {
        return;
    }
    const std::int64_t position = piece.position + static_cast<std::int64_t>(offset);
    switch (piece.shape) {
    case PieceShape::Zero:
        return;
    case PieceShape::Repeated:
        builder.appendRepeated(position, length, piece.repeatedLimb);
        return;
    case PieceShape::Dense:
        if (piece.segment != nullptr) {
            builder.appendFrom(*piece.segment, position, length);
        } else {
            builder.appendLimbs(position, std::span<const Limb>(piece.limbs + offset, length));
        }
        return;
    case PieceShape::Periodic:
        builder.appendFrom(*piece.segment, position, length);
        return;
    }
}

// Stored limbs, their long runs of equal limbs as repeated segments.
void appendCompressed(Magnitude::Builder& builder, std::int64_t position, std::span<const Limb> limbs)
{
    std::size_t explicitStart = 0;
    std::size_t index = 0;
    while (index < limbs.size()) {
        std::size_t runEnd = index + 1;
        while (runEnd < limbs.size() && limbs[runEnd] == limbs[index]) {
            ++runEnd;
        }
        if (runEnd - index >= shortestStoredRun) {
            builder.appendLimbs(position + static_cast<std::int64_t>(explicitStart), limbs.subspan(explicitStart, index - explicitStart));
            builder.appendRepeated(position + static_cast<std::int64_t>(index), runEnd - index, limbs[index]);
            explicitStart = runEnd;
        }
        index = runEnd;
    }
    builder.appendLimbs(position + static_cast<std::int64_t>(explicitStart), limbs.subspan(explicitStart));
}

// left + carry where the other operand is zero: limbs of 10^18 - 1 become zeros until one takes the carry, and
// the rest is shared.
Limb addCarryToPiece(Magnitude::Builder& builder, const Piece& piece, std::uint64_t length, Limb carry)
{
    if (carry == 0) {
        appendPiece(builder, piece, 0, length);
        return 0;
    }
    switch (piece.shape) {
    case PieceShape::Zero:
        builder.appendLimb(piece.position, 1);
        return 0;
    case PieceShape::Repeated:
        if (piece.repeatedLimb == highestLimb) {
            return 1;
        }
        builder.appendLimb(piece.position, piece.repeatedLimb + 1);
        builder.appendRepeated(piece.position + 1, length - 1, piece.repeatedLimb);
        return 0;
    default: {
        std::uint64_t index = 0;
        while (index < length && piece.limbAt(index) == highestLimb) {
            ++index;
        }
        if (index == length) {
            return 1;
        }
        builder.appendLimb(piece.position + static_cast<std::int64_t>(index), piece.limbAt(index) + 1);
        appendPiece(builder, piece, index + 1, length - index - 1);
        return 0;
    }
    }
}

// minuend - borrow where the subtrahend is zero: zero limbs become 10^18 - 1 until one gives the borrow.
Limb subtractBorrowFromPiece(Magnitude::Builder& builder, const Piece& piece, std::uint64_t length, Limb borrow)
{
    if (borrow == 0) {
        appendPiece(builder, piece, 0, length);
        return 0;
    }
    switch (piece.shape) {
    case PieceShape::Zero:
        builder.appendRepeated(piece.position, length, highestLimb);
        return 1;
    case PieceShape::Repeated:
        builder.appendLimb(piece.position, piece.repeatedLimb - 1);
        builder.appendRepeated(piece.position + 1, length - 1, piece.repeatedLimb);
        return 0;
    default: {
        std::uint64_t index = 0;
        while (index < length && piece.limbAt(index) == 0) {
            ++index;
        }
        builder.appendRepeated(piece.position, index, highestLimb);
        if (index == length) {
            return 1;
        }
        builder.appendLimb(piece.position + static_cast<std::int64_t>(index), piece.limbAt(index) - 1);
        appendPiece(builder, piece, index + 1, length - index - 1);
        return 0;
    }
    }
}

// Where both operands repeat one limb, a limb of the result only depends on the carry coming in. The larger that one,
// the larger the carry going out, which only has two values, one unit apart: it is settled after two limbs at most, and
// every following limb is the same.
template <class Operation>
Limb combineRepeated(Magnitude::Builder& builder, std::int64_t position, std::uint64_t length, Limb left, Limb right, Limb carry)
{
    for (std::uint64_t index = 0; index < length; ++index) {
        const std::int64_t at = position + static_cast<std::int64_t>(index);
        const Limb incoming = carry;
        const Limb limb = Operation::step(left, right, carry);
        if (carry == incoming) {
            builder.appendRepeated(at, length - index, limb);
            break;
        }
        if (limb != 0) {
            builder.appendLimb(at, limb);
        }
    }
    return carry;
}

Limb repeatedLimbOf(const Piece& piece) noexcept { return piece.shape == PieceShape::Repeated ? piece.repeatedLimb : 0; }

bool repeatsOneLimb(const Piece& piece) noexcept { return piece.shape == PieceShape::Zero || piece.shape == PieceShape::Repeated; }

// The limbs [offset, offset + count) of both pieces combined into count new limbs.
template <class Operation>
Limb combineExplicitly(Limb* destination, const Piece& left, const Piece& right, std::uint64_t offset, std::uint64_t count, Limb carry)
{
    if (left.shape == PieceShape::Dense && right.shape == PieceShape::Dense) {
        const Limb* const leftLimbs = left.limbs + offset;
        const Limb* const rightLimbs = right.limbs + offset;
        for (std::uint64_t index = 0; index < count; ++index) {
            destination[index] = Operation::step(leftLimbs[index], rightLimbs[index], carry);
        }
    } else if (left.shape == PieceShape::Dense && repeatsOneLimb(right)) {
        const Limb* const leftLimbs = left.limbs + offset;
        const Limb rightLimb = repeatedLimbOf(right);
        for (std::uint64_t index = 0; index < count; ++index) {
            destination[index] = Operation::step(leftLimbs[index], rightLimb, carry);
        }
    } else if (repeatsOneLimb(left) && right.shape == PieceShape::Dense) {
        const Limb leftLimb = repeatedLimbOf(left);
        const Limb* const rightLimbs = right.limbs + offset;
        for (std::uint64_t index = 0; index < count; ++index) {
            destination[index] = Operation::step(leftLimb, rightLimbs[index], carry);
        }
    } else {
        for (std::uint64_t index = 0; index < count; ++index) {
            destination[index] = Operation::step(left.limbAt(offset + index), right.limbAt(offset + index), carry);
        }
    }
    return carry;
}

std::uint64_t periodOf(const Piece& piece) noexcept
{
    switch (piece.shape) {
    case PieceShape::Zero:
    case PieceShape::Repeated:
        return 1;
    case PieceShape::Periodic:
        return piece.segment->limbs.size();
    default:
        return 0;
    }
}

// Periodic and repeated pieces repeat together with a period P: a period of the result depends on the carry coming in as
// a limb of combineRepeated does, so that after two of them at most every following one is the same.
template <class Operation>
Limb combinePeriodically(Magnitude::Builder& builder, std::int64_t position, const Piece& left, const Piece& right, std::uint64_t length, std::uint64_t period, Limb carry)
{
    std::uint64_t offset = 0;
    while (length - offset >= period) {
        SharedLimbs block = SharedLimbs::ofSize(period);
        const Limb incoming = carry;
        carry = combineExplicitly<Operation>(block.get()->data(), left, right, offset, period, carry);
        const std::int64_t at = position + static_cast<std::int64_t>(offset);
        if (carry == incoming) {
            const std::uint64_t whole = (length - offset) / period * period;
            builder.appendPeriodic(at, whole, std::move(block), 0);
            offset += whole;
        } else {
            builder.appendLimbs(at, {block.data(), block.size()});
            offset += period;
        }
    }
    const std::uint64_t rest = length - offset;
    return combineExplicitly<Operation>(builder.extend(position + static_cast<std::int64_t>(offset), rest), left, right, offset, rest, carry);
}

template <class Operation>
Limb combinePieces(Magnitude::Builder& builder, const Piece& left, const Piece& right, std::uint64_t length, Limb carry)
{
    const std::uint64_t leftPeriod = periodOf(left);
    const std::uint64_t rightPeriod = periodOf(right);
    if (leftPeriod != 0 && rightPeriod != 0) {
        constexpr std::uint64_t fewestPeriods = 3;
        const std::uint64_t multiple = rightPeriod / wordGreatestCommonDivisor(leftPeriod, rightPeriod);
        if (multiple <= length / fewestPeriods / leftPeriod) {
            return combinePeriodically<Operation>(builder, left.position, left, right, length, multiple * leftPeriod, carry);
        }
    }
    return combineExplicitly<Operation>(builder.extend(left.position, length), left, right, 0, length, carry);
}

std::span<const Limb> windowOf(const Magnitude& magnitude, std::int64_t lowest, std::int64_t highest, Limbs& storage)
{
    if (!magnitude.isZero() && lowest == magnitude.lowestPosition() && highest == magnitude.highestPosition()) {
        if (const PlacedLimbs whole = magnitude.contiguousLimbs(); !whole.limbs.empty()) {
            return whole.limbs;
        }
    }
    storage = toLimbs(magnitude, lowest, highest);
    return storage;
}

Magnitude movedBy(Magnitude number, std::int64_t positions)
{
    number.moveBy(positions);
    return number;
}

// number * factor * 10^(18 shift), piece by piece: what repeats in the number repeats in the product.
Magnitude productByLimb(const Magnitude& number, Limb factor, std::int64_t shift)
{
    if (factor == 1) {
        return movedBy(number, shift);
    }
    Piece everyLimb;
    everyLimb.shape = PieceShape::Repeated;
    everyLimb.repeatedLimb = factor;
    Magnitude::Builder builder;
    PieceCursor cursor(number, Direction::Ascending, number.lowestPosition());
    Limb carry = 0;
    while (!cursor.exhausted()) {
        const Piece& piece = cursor.piece();
        const std::int64_t position = piece.position + shift;
        const std::uint64_t length = piece.length;
        switch (piece.shape) {
        case PieceShape::Zero:
            if (carry != 0) {
                builder.appendLimb(position, std::exchange(carry, 0));
            }
            break;
        case PieceShape::Repeated:
            carry = combineRepeated<Multiplication>(builder, position, length, piece.repeatedLimb, factor, carry);
            break;
        case PieceShape::Dense: {
            const auto count = static_cast<std::size_t>(length);
            const std::span<Limb> product(builder.extend(position, length), count);
            const Limb high = multiplyByLimb(product, {piece.limbs, count}, factor);
            carry = high + addLimb(product, product, carry);
            break;
        }
        case PieceShape::Periodic:
            carry = combinePeriodically<Multiplication>(builder, position, piece, everyLimb, length, periodOf(piece), carry);
            break;
        }
        cursor.advance(length);
    }
    if (carry != 0) {
        builder.appendLimb(cursor.piece().position + shift, carry);
    }
    return builder.finish();
}

bool isPowerOfLimbBase(const Magnitude& magnitude) noexcept { return magnitude.inlineLimbs().size() == 1 && magnitude.inlineLimbs().front() == 1; }

bool isRunOfNines(const Segment& segment) noexcept { return segment.shape == SegmentShape::Repeated && segment.repeatedLimb == highestLimb; }

// The product as a sum of multiples of the number, one for each limb of the factor. A run of nines only takes two of
// them: 99...9 * x = 10^n * x - x.
Magnitude productByTerms(const Magnitude& number, const Magnitude& factor)
{
    Magnitude added;
    Magnitude subtracted;
    const auto addLimbs = [&](std::int64_t position, std::span<const Limb> limbs) {
        for (const Limb limb : limbs) {
            if (limb != 0) {
                addToMagnitude(added, productByLimb(number, limb, position));
            }
            ++position;
        }
    };
    if (factor.isInline()) {
        addLimbs(factor.lowestPosition(), factor.inlineLimbs());
    }
    for (const Segment& segment : factor.segments()) {
        if (isRunOfNines(segment)) {
            addToMagnitude(added, movedBy(number, segment.end()));
            addToMagnitude(subtracted, movedBy(number, segment.position));
        } else {
            addLimbs(segment.position, toLimbs(factor, segment.position, segment.end() - 1));
        }
    }
    return subMagnitude(added, subtracted);
}

// How many limbs are written one by one, and how many only repeat some of these.
struct StoredLengths {
    std::uint64_t explicitLimbs = 0;
    std::uint64_t repeatedLimbs = 0;
};

StoredLengths storedLengthsOf(const Magnitude& magnitude) noexcept
{
    StoredLengths lengths{magnitude.inlineLimbs().size(), 0};
    for (const Segment& segment : magnitude.segments()) {
        (segment.shape == SegmentShape::Dense ? lengths.explicitLimbs : lengths.repeatedLimbs) += segment.length;
    }
    return lengths;
}

// Whether a short sum of multiples takes less time than the products of the limbs: when most of the number repeats, and
// for any number when the sum spares a long run of nines.
bool isWorthATermByLimb(const Magnitude& number, const Magnitude& factor) noexcept
{
    constexpr std::uint64_t mostTerms = 8;
    std::uint64_t terms = factor.inlineLimbs().size();
    bool hasALongRun = false;
    for (const Segment& segment : factor.segments()) {
        const bool isARun = isRunOfNines(segment);
        hasALongRun = hasALongRun || (isARun && segment.length >= shortestStoredRun);
        terms += isARun ? 2 : segment.length;
        if (terms > mostTerms) {
            return false;
        }
    }
    const StoredLengths lengths = storedLengthsOf(number);
    return hasALongRun || lengths.repeatedLimbs > 2 * lengths.explicitLimbs;
}

// The blocks of an operand of a product: ranges of limbs, each one with the pieces that at most `longestGap` zero
// limbs separate. action(position, length, segment), the last being null when the block is not one dense segment.
template <class Action>
void forEachBlock(const Magnitude& magnitude, std::int64_t longestGap, Action&& action)
{
    const std::span<const Segment> segments = magnitude.segments();
    if (segments.empty()) {
        action(magnitude.lowestPosition(), std::uint64_t{magnitude.inlineLimbs().size()}, nullptr);
        return;
    }
    std::size_t first = 0;
    while (first < segments.size()) {
        std::size_t last = first;
        while (last + 1 < segments.size() && segments[last + 1].position - segments[last].end() <= longestGap) {
            ++last;
        }
        const std::int64_t position = segments[first].position;
        const bool isOneDenseSegment = first == last && segments[first].shape == SegmentShape::Dense;
        action(position, static_cast<std::uint64_t>(segments[last].end() - position), isOneDenseSegment ? &segments[first] : nullptr);
        first = last + 1;
    }
}

struct BlockLengths {
    double count = 0;
    double total = 0;
    std::uint64_t longest = 0;
};

BlockLengths blockLengthsOf(const Magnitude& magnitude, std::int64_t longestGap)
{
    BlockLengths lengths;
    forEachBlock(magnitude, longestGap, [&](std::int64_t, std::uint64_t length, const Segment*) {
        ++lengths.count;
        lengths.total += static_cast<double>(length);
        lengths.longest = std::max(lengths.longest, length);
    });
    return lengths;
}

// About the nanoseconds that the products of these blocks and their sum take, as measured: by columns when they are
// short, by transforms that the caches hold less and less well when they are long.
double timeOfProducts(const BlockLengths& left, const BlockLengths& right)
{
    constexpr double timeOfASum = 700;
    constexpr double limbsInCache = 1e5;
    const double leftLength = left.total / left.count;
    const double rightLength = right.total / right.count;
    const double length = leftLength + rightLength;
    const double byTransform = 100 * length * std::pow(std::max(1.0, length / limbsInCache), 0.3);
    return left.count * right.count * (timeOfASum + std::min(leftLength * rightLength, byTransform));
}

// The gap that gives the blocks whose products take the shortest time: few long ones when the pieces are many for the
// room between them, the pieces themselves when they are far apart.
std::int64_t fastestBlockGap(const Magnitude& left, const Magnitude& right)
{
    constexpr std::int64_t growth = 8;
    std::int64_t fastest = shortestBlockGap;
    double shortestTime = std::numeric_limits<double>::infinity();
    for (std::int64_t gap = shortestBlockGap; gap < 2 * maximumLimbPosition; gap *= growth) {
        const BlockLengths ofLeft = blockLengthsOf(left, gap);
        const BlockLengths ofRight = blockLengthsOf(right, gap);
        if (gap != shortestBlockGap && std::max(ofLeft.longest, ofRight.longest) > maximumDenseLimbs) {
            break;
        }
        if (const double time = timeOfProducts(ofLeft, ofRight); time < shortestTime) {
            shortestTime = time;
            fastest = gap;
        }
        if (ofLeft.count * ofRight.count == 1) {
            break;
        }
    }
    return fastest;
}

// The limbs of a block from position on: no copy when they are already together.
struct OperandBlock {
    std::int64_t position;
    std::span<const Limb> limbs;
    Limbs storage;
};
using OperandBlocks = std::vector<OperandBlock, CountedAllocator<OperandBlock>>;

OperandBlocks blocksOf(const Magnitude& magnitude, std::int64_t longestGap)
{
    OperandBlocks blocks;
    if (magnitude.isInline()) {
        blocks.push_back({magnitude.lowestPosition(), magnitude.inlineLimbs(), {}});
        return blocks;
    }
    forEachBlock(magnitude, longestGap, [&](std::int64_t position, std::uint64_t length, const Segment* dense) {
        requireDenseLength(length);
        if (dense != nullptr) {
            blocks.push_back({position, std::span<const Limb>(dense->limbs.data() + dense->start, dense->length), {}});
        } else {
            OperandBlock block{position, {}, toLimbs(magnitude, position, position + static_cast<std::int64_t>(length) - 1)};
            block.limbs = block.storage;
            blocks.push_back(std::move(block));
        }
    });
    return blocks;
}

// The sum of the magnitudes added, in a balanced way, which holds the sums of 1, 2, 4... of them.
class BalancedSum {
public:
    void add(Magnitude magnitude)
    {
        std::size_t level = 0;
        for (; level < sums_.size() && !sums_[level].isZero(); ++level) {
            magnitude = addMagnitude(sums_[level], magnitude);
            sums_[level] = Magnitude();
        }
        if (level == sums_.size()) {
            sums_.emplace_back();
        }
        sums_[level] = std::move(magnitude);
    }
    [[nodiscard]] Magnitude total() const
    {
        Magnitude total;
        for (const Magnitude& sum : sums_) {
            total = addMagnitude(total, sum);
        }
        return total;
    }

private:
    std::vector<Magnitude> sums_;
};

// The products of a block and of those of the other operand, in increasing positions: they only go through a sum where
// they overlap.
void addProductsOfBlock(BalancedSum& sum, const OperandBlock& block, const OperandBlocks& others)
{
    std::optional<Magnitude::Builder> disjointProducts(std::in_place);
    std::int64_t end = std::numeric_limits<std::int64_t>::min();
    for (const OperandBlock& other : others) {
        const std::int64_t position = block.position + other.position;
        const std::size_t length = block.limbs.size() + other.limbs.size();
        if (position < end) {
            sum.add(disjointProducts->finish());
            disjointProducts.emplace();
        }
        multiplyLimbs({disjointProducts->extend(position, length), length}, block.limbs, other.limbs);
        end = position + static_cast<std::int64_t>(length);
    }
    sum.add(disjointProducts->finish());
}

Magnitude productOfLimbs(std::int64_t position, std::span<const Limb> left, std::span<const Limb> right)
{
    const std::size_t length = left.size() + right.size();
    SharedLimbs product = SharedLimbs::ofSize(length);
    multiplyLimbs({product.get()->data(), length}, left, right);
    return Magnitude::fromBlock(position, std::move(product));
}

// Divides the limb by 10^digits when it can; returns by how many zeros it is shorter.
template <int digits>
int takeZeros(Limb& limb) noexcept
{
    constexpr std::uint64_t unit = powerOfTenAsUint64(digits);
    if (limb % unit != 0) {
        return 0;
    }
    limb /= unit;
    return digits;
}

// The limb is not zero.
int trailingZeroDigits(Limb limb) noexcept
{
    if (limb % 10 != 0) {
        return 0;
    }
    int count = takeZeros<8>(limb);
    count += takeZeros<8>(limb);
    count += takeZeros<4>(limb);
    count += takeZeros<2>(limb);
    count += takeZeros<1>(limb);
    return count;
}

// bigFactor, a power of factor, removes large powers first.
std::uint64_t stripAllFactors(Limbs& limbs, std::uint64_t bigFactor, unsigned bigExponent, std::uint64_t factor)
{
    std::uint64_t removed = 0;
    while (remainderByWord(limbs, bigFactor) == 0) {
        (void)divideByWord(limbs, limbs, bigFactor);
        removeLeadingZeros(limbs);
        removed += bigExponent;
    }
    while (remainderByWord(limbs, factor) == 0) {
        (void)divideByWord(limbs, limbs, factor);
        removeLeadingZeros(limbs);
        ++removed;
    }
    return removed;
}

}

Magnitude fromLimbs(std::int64_t position, std::span<const Limb> limbs)
{
    if (limbs.size() <= Magnitude::inlineCapacity + 2) {
        return Magnitude::fromFewLimbs(position, limbs);
    }
    Magnitude::Builder builder(limbs.size());
    appendCompressed(builder, position, limbs);
    return builder.finish();
}

namespace {

bool isInALongRun(std::span<const Limb> limbs, std::size_t index) noexcept
{
    std::size_t begin = index;
    while (begin != 0 && limbs[begin - 1] == limbs[index]) {
        --begin;
    }
    std::size_t end = index + 1;
    while (end != limbs.size() && limbs[end] == limbs[index]) {
        ++end;
    }
    return end - begin >= shortestStoredRun;
}

}

Magnitude fromWrittenBlock(std::int64_t position, SharedLimbs block)
{
    const std::span<const Limb> limbs(block.data(), block.size());
    // Any such run holds a multiple of half its length and the index after it.
    constexpr std::size_t stride = shortestStoredRun / 2;
    for (std::size_t index = 0; index + 1 < limbs.size(); index += stride) {
        if (limbs[index] == limbs[index + 1] && isInALongRun(limbs, index)) [[unlikely]] {
            return fromLimbs(position, limbs);
        }
    }
    return Magnitude::fromBlock(position, std::move(block));
}

Magnitude powerOfTen(std::int64_t power)
{
    const Limb limb = powerOfTenAsUint64(static_cast<unsigned>(floorMod(power, digitsPerLimb)));
    return Magnitude::fromFewLimbs(floorDiv(power, digitsPerLimb), std::span<const Limb>(&limb, 1));
}

Limbs toLimbs(const Magnitude& magnitude, std::int64_t lowest, std::int64_t highest)
{
    if (highest < lowest) {
        return {};
    }
    const std::uint64_t size = static_cast<std::uint64_t>(highest - lowest) + 1;
    requireDenseLength(size);
    Limbs limbs(static_cast<std::size_t>(size));
    writeLimbs(limbs, magnitude, lowest);
    return limbs;
}

void writeLimbs(std::span<Limb> limbs, const Magnitude& magnitude, std::int64_t lowest) noexcept
{
    PieceCursor cursor(magnitude, Direction::Ascending, lowest);
    std::size_t index = 0;
    while (index < limbs.size()) {
        const Piece& piece = cursor.piece();
        const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(piece.length, limbs.size() - index));
        switch (piece.shape) {
        case PieceShape::Zero:
            std::fill_n(limbs.begin() + static_cast<std::ptrdiff_t>(index), count, Limb{0});
            break;
        case PieceShape::Repeated:
            std::fill_n(limbs.begin() + static_cast<std::ptrdiff_t>(index), count, piece.repeatedLimb);
            break;
        case PieceShape::Dense:
            std::copy_n(piece.limbs, count, limbs.begin() + static_cast<std::ptrdiff_t>(index));
            break;
        case PieceShape::Periodic:
            for (std::size_t offset = 0; offset < count; ++offset) {
                limbs[index + offset] = piece.limbAt(offset);
            }
            break;
        }
        index += count;
        cursor.advance(count);
    }
}

namespace {

// Two magnitudes are combined on the stack when they span few limbs together: this many for the inline ones, which are
// nearly always the operands, and that many for a division of the others.
constexpr std::int64_t longestInlineSpan = 8;
constexpr std::int64_t longestShortSpan = 32;

// The limbs of two numbers that are not zero, when each one has them in one place.
struct LimbPair {
    PlacedLimbs left;
    PlacedLimbs right;
    // The lower of the two lowest positions.
    std::int64_t position;
    std::int64_t leftOffset;
    std::int64_t rightOffset;
    // From this position to the higher end; none when the limbs are not in one place.
    std::int64_t count;

    LimbPair(const Magnitude& leftNumber, const Magnitude& rightNumber) noexcept
        : left(leftNumber.contiguousLimbs())
        , right(rightNumber.contiguousLimbs())
        , position(std::min(left.position, right.position))
        , leftOffset(left.position - position)
        , rightOffset(right.position - position)
        , count(left.limbs.empty() || right.limbs.empty() ? 0 : std::max(left.end(), right.end()) - position)
    {
    }

    // Whether their sum or their difference is written in a block of its own: when it is short, or when they have enough
    // positions in common. The sum by pieces shares the limbs that do not change.
    [[nodiscard]] bool isForOneBlock() const noexcept
    {
        const std::int64_t shared = std::min(left.end(), right.end()) - std::max(left.position, right.position);
        return count != 0 && (count <= longestShortSpan || shared >= count / 4);
    }
};

// result = left + right for inline numbers, unless they span too many limbs. The result may be an operand.
[[gnu::always_inline]] inline bool addedOnStack(Magnitude& result, const Magnitude& left, const Magnitude& right)
{
    const LimbPair pair(left, right);
    if (pair.count > longestInlineSpan) {
        return false;
    }
    Limb sum[longestInlineSpan + 1] = {};
    for (std::size_t index = 0; index < pair.left.limbs.size(); ++index) {
        sum[static_cast<std::size_t>(pair.leftOffset) + index] = pair.left.limbs[index];
    }
    Limb carry = 0;
    auto at = static_cast<std::size_t>(pair.rightOffset);
    for (const Limb limb : pair.right.limbs) {
        sum[at] = Addition::step(sum[at], limb, carry);
        ++at;
    }
    for (; carry != 0; ++at) {
        sum[at] = Addition::step(sum[at], 0, carry);
    }
    result.becomeFewLimbs(pair.position, {sum, static_cast<std::size_t>(pair.count) + 1});
    return true;
}

// result = minuend - subtrahend in the same way, for minuend > subtrahend.
[[gnu::always_inline]] inline bool subtractedOnStack(Magnitude& result, const Magnitude& minuend, const Magnitude& subtrahend)
{
    const LimbPair pair(minuend, subtrahend);
    if (pair.count > longestInlineSpan) {
        return false;
    }
    Limb difference[longestInlineSpan] = {};
    for (std::size_t index = 0; index < pair.left.limbs.size(); ++index) {
        difference[static_cast<std::size_t>(pair.leftOffset) + index] = pair.left.limbs[index];
    }
    Limb borrow = 0;
    auto at = static_cast<std::size_t>(pair.rightOffset);
    for (const Limb limb : pair.right.limbs) {
        difference[at] = Subtraction::step(difference[at], limb, borrow);
        ++at;
    }
    for (; borrow != 0; ++at) {
        difference[at] = Subtraction::step(difference[at], 0, borrow);
    }
    result.becomeFewLimbs(pair.position, {difference, static_cast<std::size_t>(pair.count)});
    return true;
}

// Two numbers with the same highest position, whose lowest limbs are not zero.
int compareFromTheTop(std::span<const Limb> left, std::span<const Limb> right) noexcept
{
    const std::size_t common = std::min(left.size(), right.size());
    for (std::size_t index = 1; index <= common; ++index) {
        const Limb leftLimb = left[left.size() - index];
        const Limb rightLimb = right[right.size() - index];
        if (leftLimb != rightLimb) {
            return leftLimb > rightLimb ? 1 : -1;
        }
    }
    return left.size() == right.size() ? 0 : (left.size() > right.size() ? 1 : -1);
}

}

int compareMagnitude(const Magnitude& left, const Magnitude& right)
{
    if (left.isZero() || right.isZero()) {
        return left.isZero() ? (right.isZero() ? 0 : -1) : 1;
    }
    const std::int64_t high = left.highestPosition();
    if (high != right.highestPosition()) {
        return high > right.highestPosition() ? 1 : -1;
    }
    if (left.isInline() && right.isInline()) {
        return compareFromTheTop(left.inlineLimbs(), right.inlineLimbs());
    }
    const PlacedLimbs wholeLeft = left.contiguousLimbs();
    const PlacedLimbs wholeRight = right.contiguousLimbs();
    if (!wholeLeft.limbs.empty() && !wholeRight.limbs.empty()) {
        const bool isTheSame = wholeLeft.limbs.data() == wholeRight.limbs.data() && wholeLeft.limbs.size() == wholeRight.limbs.size();
        return isTheSame ? 0 : compareFromTheTop(wholeLeft.limbs, wholeRight.limbs);
    }
    PieceCursor leftCursor(left, Direction::Descending, high);
    PieceCursor rightCursor(right, Direction::Descending, high);
    while (!leftCursor.exhausted() || !rightCursor.exhausted()) {
        const Piece& leftPiece = leftCursor.piece();
        const Piece& rightPiece = rightCursor.piece();
        const std::uint64_t length = std::min(leftPiece.length, rightPiece.length);
        // The top `length` limbs of both pieces. Those that repeat after p and after q limbs are the same everywhere when
        // they are the same over p + q limbs (Fine and Wilf).
        std::uint64_t compared = length;
        const std::uint64_t leftPeriod = periodOf(leftPiece);
        const std::uint64_t rightPeriod = periodOf(rightPiece);
        if (leftPeriod != 0 && rightPeriod != 0) {
            compared = std::min(length, leftPeriod + rightPeriod);
        }
        const std::uint64_t leftTop = leftPiece.length - 1;
        const std::uint64_t rightTop = rightPiece.length - 1;
        if (leftPiece.shape == PieceShape::Dense && rightPiece.shape == PieceShape::Dense) {
            for (std::uint64_t index = 0; index < compared; ++index) {
                const Limb leftLimb = leftPiece.limbs[leftTop - index];
                const Limb rightLimb = rightPiece.limbs[rightTop - index];
                if (leftLimb != rightLimb) {
                    return leftLimb > rightLimb ? 1 : -1;
                }
            }
        } else {
            for (std::uint64_t index = 0; index < compared; ++index) {
                const Limb leftLimb = leftPiece.limbAt(leftTop - index);
                const Limb rightLimb = rightPiece.limbAt(rightTop - index);
                if (leftLimb != rightLimb) {
                    return leftLimb > rightLimb ? 1 : -1;
                }
            }
        }
        leftCursor.advance(length);
        rightCursor.advance(length);
    }
    return 0;
}

bool operator==(const Magnitude& left, const Magnitude& right)
{
    if (left.isInline() && right.isInline()) {
        const std::span<const Limb> leftLimbs = left.inlineLimbs();
        const std::span<const Limb> rightLimbs = right.inlineLimbs();
        return left.isZero() == right.isZero() && (left.isZero() || (left.lowestPosition() == right.lowestPosition() && std::equal(leftLimbs.begin(), leftLimbs.end(), rightLimbs.begin(), rightLimbs.end())));
    }
    return compareMagnitude(left, right) == 0;
}

namespace {

// The sum and the difference of any two magnitudes, piece by piece: what does not change is shared with the operands.
Magnitude sumOfPieces(const Magnitude& left, const Magnitude& right)
{
    const std::int64_t start = std::min(left.lowestPosition(), right.lowestPosition());
    Magnitude::Builder builder;
    PieceCursor leftCursor(left, Direction::Ascending, start);
    PieceCursor rightCursor(right, Direction::Ascending, start);
    Limb carry = 0;
    while (!leftCursor.exhausted() || !rightCursor.exhausted()) {
        const Piece& leftPiece = leftCursor.piece();
        const Piece& rightPiece = rightCursor.piece();
        const std::uint64_t length = std::min(leftPiece.length, rightPiece.length);
        if (rightPiece.shape == PieceShape::Zero) {
            carry = addCarryToPiece(builder, leftPiece, length, carry);
        } else if (leftPiece.shape == PieceShape::Zero) {
            carry = addCarryToPiece(builder, rightPiece, length, carry);
        } else if (repeatsOneLimb(leftPiece) && repeatsOneLimb(rightPiece)) {
            carry = combineRepeated<Addition>(builder, leftPiece.position, length, leftPiece.repeatedLimb, rightPiece.repeatedLimb, carry);
        } else {
            carry = combinePieces<Addition>(builder, leftPiece, rightPiece, length, carry);
        }
        leftCursor.advance(length);
        rightCursor.advance(length);
    }
    if (carry != 0) {
        builder.appendLimb(leftCursor.piece().position, carry);
    }
    return builder.finish();
}

Magnitude differenceOfPieces(const Magnitude& minuend, const Magnitude& subtrahend)
{
    if (minuend.isZero() || minuend.highestPosition() < subtrahend.highestPosition()) {
        throw std::logic_error("subMagnitude: minuend < subtrahend");
    }
    const std::int64_t start = std::min(minuend.lowestPosition(), subtrahend.lowestPosition());
    Magnitude::Builder builder;
    PieceCursor minuendCursor(minuend, Direction::Ascending, start);
    PieceCursor subtrahendCursor(subtrahend, Direction::Ascending, start);
    Limb borrow = 0;
    while (!minuendCursor.exhausted() || !subtrahendCursor.exhausted()) {
        const Piece& minuendPiece = minuendCursor.piece();
        const Piece& subtrahendPiece = subtrahendCursor.piece();
        if (minuendCursor.exhausted()) {
            throw std::logic_error("subMagnitude: minuend < subtrahend");
        }
        const std::uint64_t length = std::min(minuendPiece.length, subtrahendPiece.length);
        if (subtrahendPiece.shape == PieceShape::Zero) {
            borrow = subtractBorrowFromPiece(builder, minuendPiece, length, borrow);
        } else if (repeatsOneLimb(minuendPiece) && repeatsOneLimb(subtrahendPiece)) {
            borrow = combineRepeated<Subtraction>(builder, minuendPiece.position, length, repeatedLimbOf(minuendPiece), subtrahendPiece.repeatedLimb, borrow);
        } else {
            borrow = combinePieces<Subtraction>(builder, minuendPiece, subtrahendPiece, length, borrow);
        }
        minuendCursor.advance(length);
        subtrahendCursor.advance(length);
    }
    if (borrow != 0) {
        throw std::logic_error("subMagnitude: minuend < subtrahend");
    }
    return builder.finish();
}

}

namespace {

// left + right for two numbers that are not zero.
Magnitude sumOfLong(const Magnitude& left, const Magnitude& right)
{
    const LimbPair pair(left, right);
    if (!pair.isForOneBlock()) {
        return sumOfPieces(left, right);
    }
    const bool isLeftLower = pair.leftOffset == 0;
    const std::span<const Limb> lower = isLeftLower ? pair.left.limbs : pair.right.limbs;
    const std::span<const Limb> upper = isLeftLower ? pair.right.limbs : pair.left.limbs;
    // One limb more, for a carry now or for the sums that will be made in place.
    SharedLimbs block = SharedLimbs::ofSize(static_cast<std::uint64_t>(pair.count) + 1);
    const std::span<Limb> sum(block.get()->data(), block.size());
    const auto upperStart = static_cast<std::size_t>(isLeftLower ? pair.rightOffset : pair.leftOffset);
    const std::size_t aloneBelow = std::min(upperStart, lower.size());
    std::copy_n(lower.begin(), aloneBelow, sum.begin());
    std::fill_n(sum.data() + aloneBelow, upperStart - aloneBelow, Limb{0});
    const std::span<const Limb> rest = lower.subspan(aloneBelow);
    const std::span<Limb> top = sum.subspan(upperStart, sum.size() - 1 - upperStart);
    sum.back() = rest.size() >= upper.size() ? addLimbs(top, rest, upper) : addLimbs(top, upper, rest);
    return Magnitude::fromBlock(pair.position, std::move(block));
}

// minuend - subtrahend for minuend > subtrahend > 0.
Magnitude differenceOfLong(const Magnitude& minuend, const Magnitude& subtrahend)
{
    const LimbPair pair(minuend, subtrahend);
    if (!pair.isForOneBlock()) {
        return differenceOfPieces(minuend, subtrahend);
    }
    SharedLimbs block = SharedLimbs::ofSize(static_cast<std::uint64_t>(pair.count));
    const std::span<Limb> difference(block.get()->data(), block.size());
    const auto minuendStart = static_cast<std::size_t>(pair.leftOffset);
    const auto subtrahendStart = static_cast<std::size_t>(pair.rightOffset);
    [[maybe_unused]] Limb borrow = 0;
    if (minuendStart == 0) {
        std::copy_n(pair.left.limbs.begin(), subtrahendStart, difference.begin());
        borrow = subtractLimbs(difference.subspan(subtrahendStart), pair.left.limbs.subspan(subtrahendStart), pair.right.limbs);
    } else {
        std::fill_n(difference.data(), minuendStart, Limb{0});
        std::copy(pair.left.limbs.begin(), pair.left.limbs.end(), difference.data() + minuendStart);
        borrow = subtractLimbs(difference, difference, pair.right.limbs);
    }
    assert(borrow == 0);
    return Magnitude::fromBlock(pair.position, std::move(block));
}

// A number that may be changed in its own limbs, and another one whose positions are all among its own.
struct OwnedPair {
    OwnedPair(Magnitude& number, const Magnitude& other) noexcept
        : owned(number.ownedLimbs())
    {
        const PlacedLimbs whole = owned.empty() ? PlacedLimbs() : other.contiguousLimbs();
        const std::int64_t offset = whole.limbs.empty() ? -1 : whole.position - number.lowestPosition();
        if (offset >= 0 && offset + static_cast<std::int64_t>(whole.limbs.size()) <= static_cast<std::int64_t>(owned.size())) {
            changed = owned.subspan(static_cast<std::size_t>(offset));
            otherLimbs = whole.limbs;
        }
    }

    [[nodiscard]] bool hasZeroAtAnEnd() const noexcept { return owned.front() == 0 || owned.back() == 0; }

    std::span<Limb> owned;
    // From the lowest position of the other one on; none when the number has to be made anew.
    std::span<Limb> changed;
    std::span<const Limb> otherLimbs;
};

// accumulator += addend in the limbs of the accumulator, when nothing else uses them and the sum has room there.
bool addedInPlace(Magnitude& accumulator, const Magnitude& addend)
{
    const OwnedPair pair(accumulator, addend);
    if (pair.changed.empty()) {
        return false;
    }
    const Limb largestTop = pair.owned.back() + (pair.changed.size() == pair.otherLimbs.size() ? pair.otherLimbs.back() : 0) + 1;
    if (largestTop >= limbBase && !accumulator.hasRoomAboveOwnedLimbs()) {
        return false;
    }
    if (const Limb carry = addLimbs(pair.changed, pair.changed, pair.otherLimbs); carry != 0) {
        accumulator.appendOwnedLimb(carry);
    }
    if (pair.hasZeroAtAnEnd()) {
        accumulator.dropZerosOfOwnedLimbs();
    }
    return true;
}

// accumulator -= subtrahend in the same way, for accumulator > subtrahend.
bool subtractedInPlace(Magnitude& accumulator, const Magnitude& subtrahend)
{
    const OwnedPair pair(accumulator, subtrahend);
    if (pair.changed.empty()) {
        return false;
    }
    [[maybe_unused]] const Limb borrow = subtractLimbs(pair.changed, pair.changed, pair.otherLimbs);
    assert(borrow == 0);
    if (pair.hasZeroAtAnEnd()) {
        accumulator.dropZerosOfOwnedLimbs();
    }
    return true;
}

}

Magnitude addMagnitude(const Magnitude& left, const Magnitude& right)
{
    if (left.isZero() || right.isZero()) {
        return left.isZero() ? right : left;
    }
    if (left.isInline() && right.isInline()) {
        if (Magnitude sum; addedOnStack(sum, left, right)) {
            return sum;
        }
    }
    return sumOfLong(left, right);
}

Magnitude subtractSmaller(const Magnitude& minuend, const Magnitude& subtrahend)
{
    if (subtrahend.isZero()) {
        return minuend;
    }
    if (minuend.isInline() && subtrahend.isInline()) {
        if (Magnitude difference; subtractedOnStack(difference, minuend, subtrahend)) {
            return difference;
        }
    }
    return differenceOfLong(minuend, subtrahend);
}

Magnitude subMagnitude(const Magnitude& minuend, const Magnitude& subtrahend)
{
    const int ordering = compareMagnitude(minuend, subtrahend);
    if (ordering < 0) {
        throw std::logic_error("subMagnitude: minuend < subtrahend");
    }
    return ordering == 0 ? Magnitude() : subtractSmaller(minuend, subtrahend);
}

Magnitude mulMagnitude(const Magnitude& left, const Magnitude& right)
{
    if (left.isZero() || right.isZero()) {
        return {};
    }
    if (left.isInline() && right.isInline()) {
        const std::span<const Limb> leftLimbs = left.inlineLimbs();
        const std::span<const Limb> rightLimbs = right.inlineLimbs();
        Limb product[2 * Magnitude::inlineCapacity] = {};
        for (std::size_t leftIndex = 0; leftIndex < leftLimbs.size(); ++leftIndex) {
            Limb carry = 0;
            for (std::size_t rightIndex = 0; rightIndex < rightLimbs.size(); ++rightIndex) {
                const WordDivision split = divideByLimbBase(static_cast<Uint128>(leftLimbs[leftIndex]) * rightLimbs[rightIndex] + product[leftIndex + rightIndex] + carry);
                product[leftIndex + rightIndex] = split.remainder;
                carry = split.quotient;
            }
            product[leftIndex + rightLimbs.size()] = carry;
        }
        return Magnitude::fromFewLimbs(left.lowestPosition() + right.lowestPosition(), {product, leftLimbs.size() + rightLimbs.size()});
    }
    if (isPowerOfLimbBase(left)) {
        return movedBy(right, left.lowestPosition());
    }
    if (isPowerOfLimbBase(right)) {
        return movedBy(left, right.lowestPosition());
    }
    const PlacedLimbs wholeLeft = left.contiguousLimbs();
    const PlacedLimbs wholeRight = right.contiguousLimbs();
    if (!wholeLeft.limbs.empty() && !wholeRight.limbs.empty()) {
        return productOfLimbs(wholeLeft.position + wholeRight.position, wholeLeft.limbs, wholeRight.limbs);
    }
    if (isWorthATermByLimb(left, right)) {
        return productByTerms(left, right);
    }
    if (isWorthATermByLimb(right, left)) {
        return productByTerms(right, left);
    }
    const std::int64_t gap = fastestBlockGap(left, right);
    const OperandBlocks leftBlocks = blocksOf(left, gap);
    // The kernels know a square by the place of its operands.
    const OperandBlocks rightBlocks = &left == &right ? OperandBlocks() : blocksOf(right, gap);
    BalancedSum sum;
    for (const OperandBlock& leftBlock : leftBlocks) {
        addProductsOfBlock(sum, leftBlock, &left == &right ? leftBlocks : rightBlocks);
    }
    return sum.total();
}

void addToMagnitude(Magnitude& accumulator, const Magnitude& addend)
{
    if (addend.isZero()) {
        return;
    }
    if (accumulator.isZero()) {
        accumulator = addend;
        return;
    }
    if (!(accumulator.isInline() && addend.isInline() ? addedOnStack(accumulator, accumulator, addend) : addedInPlace(accumulator, addend))) {
        accumulator = sumOfLong(accumulator, addend);
    }
}

bool subtractFromMagnitude(Magnitude& accumulator, const Magnitude& other)
{
    if (other.isZero()) {
        return false;
    }
    if (accumulator.isZero()) {
        accumulator = other;
        return true;
    }
    const int ordering = compareMagnitude(accumulator, other);
    if (ordering == 0) {
        accumulator = Magnitude();
        return false;
    }
    const bool isOtherLarger = ordering < 0;
    const Magnitude& minuend = isOtherLarger ? other : accumulator;
    const Magnitude& subtrahend = isOtherLarger ? accumulator : other;
    if (!(accumulator.isInline() && other.isInline() ? subtractedOnStack(accumulator, minuend, subtrahend) : !isOtherLarger && subtractedInPlace(accumulator, other))) {
        accumulator = differenceOfLong(minuend, subtrahend);
    }
    return isOtherLarger;
}

namespace {

// q^n and 1 + q + ... + q^(n - 1), modulo a divisor.
struct GeometricSum {
    std::uint64_t power;
    std::uint64_t sum;
};

GeometricSum geometricSum(std::uint64_t ratio, std::uint64_t count, const PreparedDivisor& divisor) noexcept
{
    // The sums of n and of m terms make that of n + m terms.
    const auto joined = [&](const GeometricSum& first, const GeometricSum& second) {
        return GeometricSum{
            divideWide(static_cast<Uint128>(first.power) * second.power, divisor).remainder,
            divideWide(static_cast<Uint128>(first.sum) * second.power + second.sum, divisor).remainder,
        };
    };
    GeometricSum result{1, 0};
    for (GeometricSum step{ratio, 1}; count != 0; count >>= 1) {
        if ((count & 1) != 0) {
            result = joined(result, step);
        }
        step = joined(step, step);
    }
    return result;
}

}

std::uint64_t remainderOfLimbs(const Magnitude& magnitude, const PreparedDivisor& divisor) noexcept
{
    std::uint64_t remainder = 0;
    const auto append = [&](Limb limb) { remainder = divideWide(static_cast<Uint128>(remainder) * limbBase + limb, divisor).remainder; };
    // The same `block` after the digits read so far, `count` times.
    const auto appendRepeatedly = [&](std::uint64_t block, std::uint64_t weightOfBlock, std::uint64_t count) {
        const GeometricSum sum = geometricSum(weightOfBlock, count, divisor);
        const std::uint64_t blocks = divideWide(static_cast<Uint128>(block) * sum.sum, divisor).remainder;
        remainder = divideWide(static_cast<Uint128>(remainder) * sum.power + blocks, divisor).remainder;
    };
    if (magnitude.isInline()) {
        const std::span<const Limb> limbs = magnitude.inlineLimbs();
        std::for_each(limbs.rbegin(), limbs.rend(), append);
        return remainder;
    }
    const std::uint64_t base = divideWide(limbBase, divisor).remainder;
    for (PieceCursor cursor(magnitude, Direction::Descending, magnitude.highestPosition()); !cursor.exhausted(); cursor.advance(cursor.piece().length)) {
        const Piece& piece = cursor.piece();
        switch (piece.shape) {
        case PieceShape::Zero:
        case PieceShape::Repeated:
            appendRepeatedly(divideWide(piece.shape == PieceShape::Zero ? 0 : piece.repeatedLimb, divisor).remainder, base, piece.length);
            break;
        case PieceShape::Dense:
            for (std::uint64_t index = piece.length; index-- > 0;) {
                append(piece.limbs[index]);
            }
            break;
        case PieceShape::Periodic: {
            const std::uint64_t period = piece.segment->limbs.size();
            std::uint64_t index = piece.length;
            for (; index % period != 0; --index) {
                append(piece.limbAt(index - 1));
            }
            const std::uint64_t before = remainder;
            remainder = 0;
            for (std::uint64_t offset = period; offset-- > 0;) {
                append(piece.limbAt(offset));
            }
            const std::uint64_t block = remainder;
            remainder = before;
            appendRepeatedly(block, geometricSum(base, period, divisor).power, index / period);
            break;
        }
        }
    }
    return remainder;
}

namespace {

// A number below 2^64 times a power of 10^18.
struct ScaledWord {
    std::uint64_t word;
    std::int64_t position;
};

std::optional<ScaledWord> scaledWordOf(const Magnitude& magnitude) noexcept
{
    const std::span<const Limb> limbs = magnitude.inlineLimbs();
    if (limbs.empty() || limbs.size() > 2) {
        return std::nullopt;
    }
    const Uint128 value = limbs.size() == 1 ? limbs.front() : static_cast<Uint128>(limbs[1]) * limbBase + limbs[0];
    return value >> 64 == 0 ? std::optional(ScaledWord{static_cast<std::uint64_t>(value), magnitude.lowestPosition()}) : std::nullopt;
}

// Limbs found from the highest one down, in a block that is copied to a larger one when it is full.
class LimbsFromTheTop {
public:
    explicit LimbsFromTheTop(std::uint64_t mostLimbs)
        : mostLimbs_(mostLimbs)
    {
    }

    [[nodiscard]] std::uint64_t size() const noexcept { return size_; }
    // Room for the next limbs, to be written from the end that is returned.
    [[nodiscard]] Limb* extend(std::uint64_t count)
    {
        if (const std::uint64_t needed = size_ + count; needed > capacity_) {
            constexpr std::uint64_t growth = 8;
            const std::uint64_t capacity = std::min(mostLimbs_, growth * needed);
            block_ = copyOf(0, size_, capacity);
            capacity_ = capacity;
        }
        Limb* const end = block_.get()->data() + capacity_ - size_;
        size_ += count;
        return end;
    }
    // The limbs from rank `first` on, counted from the top.
    [[nodiscard]] SharedLimbs part(std::uint64_t first, std::uint64_t count) const { return first == 0 && count == capacity_ ? block_ : copyOf(first, count, count); }

private:
    std::uint64_t mostLimbs_;
    std::uint64_t capacity_ = 0;
    std::uint64_t size_ = 0;
    SharedLimbs block_;

    [[nodiscard]] SharedLimbs copyOf(std::uint64_t first, std::uint64_t count, std::uint64_t capacity) const
    {
        const SharedLimbs copy = SharedLimbs::ofSize(capacity);
        if (count != 0) {
            std::copy_n(block_.data() + capacity_ - first - count, count, copy.get()->data() + capacity - count);
        }
        return copy;
    }
};

// The division of a number by a word, limb after limb from the top. A limb of the quotient only depends on the remainder
// coming in: where the dividend repeats, the quotient repeats as soon as a remainder comes back.
class DivisionByWord {
public:
    // The limbs of the quotient from the position `lowest` on.
    DivisionByWord(const Magnitude& dividend, const ScaledWord& divisor, std::int64_t lowest)
        : divisor_(divisor.word)
        , highest_(dividend.highestPosition() - divisor.position)
    {
        for (PieceCursor cursor(dividend, Direction::Descending, dividend.highestPosition()); highest_ >= lowest;) {
            const std::uint64_t length = std::min(cursor.piece().length, static_cast<std::uint64_t>(highest_ - lowest) + 1);
            divide(cursor.piece(), length);
            cursor.advance(length);
        }
    }

    // Whether the quotient is long, and most of the dividend zeros and repetitions.
    [[nodiscard]] static bool isWorthIt(const Magnitude& dividend, std::uint64_t quotientLength) noexcept
    {
        constexpr std::uint64_t shortestQuotient = 1024;
        return quotientLength >= shortestQuotient && storedLengthsOf(dividend).explicitLimbs <= quotientLength / 2;
    }

    [[nodiscard]] Magnitude quotient() const
    {
        if (parts_.size() == 1 && parts_.front().length == parts_.front().limbs.size()) {
            return Magnitude::fromBlock(parts_.front().position, parts_.front().limbs);
        }
        Magnitude::Builder builder;
        for (auto part = parts_.rbegin(); part != parts_.rend(); ++part) {
            const std::span<const Limb> limbs(part->limbs.data(), part->limbs.size());
            if (part->length == limbs.size()) {
                builder.appendLimbs(part->position, limbs);
            } else if (limbs.size() == 1) {
                builder.appendRepeated(part->position, part->length, limbs.front());
            } else {
                builder.appendPeriodic(part->position, part->length, part->limbs, 0);
            }
        }
        return builder.finish();
    }
    // What is left of the limbs of the dividend that these ones divide.
    [[nodiscard]] std::uint64_t remainder() const noexcept { return remainder_; }

private:
    // The limbs from position on, or one period of them.
    struct Part {
        std::int64_t position;
        std::uint64_t length;
        SharedLimbs limbs;
    };

    PreparedDivisor divisor_;
    std::uint64_t remainder_ = 0;
    // The position of the next limb of the quotient.
    std::int64_t highest_;
    std::vector<Part> parts_;

    // The `length` highest limbs of a piece.
    void divide(const Piece& piece, std::uint64_t length)
    {
        // The factors 2 and 5 of a divisor below 2^64 divide the fourth power of 10^18.
        constexpr std::uint64_t periodsBeforeCycles = 4;
        constexpr std::uint64_t longestCycle = std::uint64_t{1} << 23;
        const std::uint64_t period = periodOf(piece);
        std::uint64_t left = length;
        const auto divideLimbs = [&](LimbsFromTheTop& limbs, std::uint64_t count) {
            constexpr std::uint64_t limbsBetweenChecks = std::uint64_t{1} << 20;
            Limb* next = limbs.extend(count);
            for (const std::uint64_t end = left - count; left > end; --left) {
                if (left % limbsBetweenChecks == 0) {
                    stopIfInterrupted();
                }
                const Limb limb = period == 1 ? repeatedLimbOf(piece) : piece.limbAt(piece.length - length + left - 1);
                const WordDivision division = divideWide(static_cast<Uint128>(remainder_) * limbBase + limb, divisor_);
                *--next = division.quotient;
                remainder_ = division.remainder;
            }
        };
        LimbsFromTheTop limbs(length);
        if (period != 0 && length / period > 2 * periodsBeforeCycles) {
            divideLimbs(limbs, periodsBeforeCycles * period);
            const std::uint64_t beforeCycles = limbs.size();
            const std::uint64_t cycleRemainder = remainder_;
            do {
                divideLimbs(limbs, period);
            } while (remainder_ != cycleRemainder && left >= period && limbs.size() <= longestCycle);
            if (remainder_ == cycleRemainder) {
                const std::uint64_t cycle = limbs.size() - beforeCycles;
                const std::uint64_t repeated = (length - beforeCycles) / cycle * cycle;
                write(limbs.part(0, beforeCycles), beforeCycles);
                write(limbs.part(beforeCycles, cycle), repeated);
                left = length - beforeCycles - repeated;
                limbs = LimbsFromTheTop(left);
            }
        }
        requireDenseLength(limbs.size() + left);
        if (left != 0) {
            divideLimbs(limbs, left);
        }
        if (limbs.size() != 0) {
            write(limbs.part(0, limbs.size()), limbs.size());
        }
    }

    // The next `length` limbs, or a cycle that they repeat.
    void write(SharedLimbs limbs, std::uint64_t length)
    {
        highest_ -= static_cast<std::int64_t>(length);
        parts_.push_back({highest_ + 1, length, std::move(limbs)});
    }
};

enum class Wanted {
    QuotientAndRemainder,
    Quotient,
    // The remainder is known to be zero.
    ExactQuotient,
};

// Nothing when the two span too many limbs. Precondition: dividend >= divisor.
template <std::int64_t longestSpan>
[[gnu::always_inline]] inline std::optional<DivMod> dividedOnStack(const Magnitude& dividend, const Magnitude& divisor, Wanted wanted)
{
    const LimbPair pair(dividend, divisor);
    if (pair.count == 0 || pair.count > longestSpan) {
        return std::nullopt;
    }
    Limb number[longestSpan] = {};
    std::copy(pair.left.limbs.begin(), pair.left.limbs.end(), number + pair.leftOffset);
    // The limbs below the lowest one of the divisor only go to the remainder.
    const std::span<Limb> upper(number + pair.rightOffset, static_cast<std::size_t>(pair.count - pair.rightOffset));
    Limb quotientLimbs[longestSpan];
    const std::span<Limb> quotient(quotientLimbs, upper.size() - pair.right.limbs.size() + 1);
    if (wanted == Wanted::QuotientAndRemainder) {
        divideShort(quotient, upper, pair.right.limbs);
        return DivMod{Magnitude::fromFewLimbs(0, quotient), Magnitude::fromFewLimbs(pair.position, {number, static_cast<std::size_t>(pair.rightOffset) + pair.right.limbs.size()})};
    }
    if (wanted == Wanted::ExactQuotient) {
        exactQuotientOfLimbs(quotient, upper, pair.right.limbs);
    } else {
        (void)quotientOfLimbs(quotient, upper, pair.right.limbs);
    }
    return DivMod{Magnitude::fromFewLimbs(0, quotient), {}};
}

// The remainder is left out when it is not wanted.
DivMod divide(const Magnitude& dividend, const Magnitude& divisor, Wanted wanted)
{
    assert(!divisor.isZero());
    if (dividend.isZero() || compareMagnitude(dividend, divisor) < 0) {
        return {Magnitude(), dividend};
    }
    if (std::optional<DivMod> result = dividend.isInline() && divisor.isInline() ? dividedOnStack<longestInlineSpan>(dividend, divisor, wanted) : dividedOnStack<longestShortSpan>(dividend, divisor, wanted)) {
        return std::move(*result);
    }
    if (const std::int64_t power = highestDigitPower(divisor); power == lowestDigitPower(divisor) && digitAt(divisor, power) == 1) {
        return {mulMagnitude(keepAtOrAbove(dividend, power), powerOfTen(-power)), wanted == Wanted::QuotientAndRemainder ? keepBelow(dividend, power) : Magnitude()};
    }
    if (const std::optional<ScaledWord> word = scaledWordOf(divisor); word && DivisionByWord::isWorthIt(dividend, static_cast<std::uint64_t>(dividend.highestPosition() - word->position))) {
        const DivisionByWord division(dividend, *word, 0);
        Magnitude remainder = keepBelow(dividend, word->position * digitsPerLimb);
        addToMagnitude(remainder, movedBy(fromUnsigned(division.remainder()), word->position));
        return {division.quotient(), std::move(remainder)};
    }
    Limbs numeratorStorage;
    Limbs denominatorStorage;
    if (wanted != Wanted::QuotientAndRemainder) {
        const std::int64_t base = divisor.lowestPosition();
        const std::span<const Limb> numerator = windowOf(dividend, base, dividend.highestPosition(), numeratorStorage);
        const std::span<const Limb> denominator = windowOf(divisor, base, divisor.highestPosition(), denominatorStorage);
        SharedLimbs quotient = SharedLimbs::ofSize(numerator.size() - denominator.size() + 1);
        const std::span<Limb> written(quotient.get()->data(), quotient.size());
        if (wanted == Wanted::ExactQuotient) {
            exactQuotientOfLimbs(written, numerator, denominator);
        } else {
            (void)quotientOfLimbs(written, numerator, denominator);
        }
        return {fromWrittenBlock(0, std::move(quotient)), {}};
    }
    const std::int64_t base = std::min(dividend.lowestPosition(), divisor.lowestPosition());
    const std::span<const Limb> numerator = windowOf(dividend, base, dividend.highestPosition(), numeratorStorage);
    const std::span<const Limb> denominator = windowOf(divisor, base, divisor.highestPosition(), denominatorStorage);
    Limbs quotient;
    Limbs remainder;
    divideLimbs(quotient, remainder, numerator, denominator);
    return {fromLimbs(0, quotient), fromLimbs(base, remainder)};
}

}

DivMod divModMagnitude(const Magnitude& dividend, const Magnitude& divisor) { return divide(dividend, divisor, Wanted::QuotientAndRemainder); }

Magnitude quotientMagnitude(const Magnitude& dividend, const Magnitude& divisor) { return divide(dividend, divisor, Wanted::Quotient).quotient; }

namespace {

// An integer that fits in a word.
// The integers of two limbs at most.
std::optional<Uint128> doubleWordOf(const Magnitude& magnitude) noexcept
{
    if (magnitude.isZero() || !magnitude.isInline() || magnitude.lowestPosition() < 0 || magnitude.highestPosition() > 1) {
        return std::nullopt;
    }
    return static_cast<Uint128>(magnitude.limbAt(1)) * limbBase + magnitude.limbAt(0);
}

std::optional<std::uint64_t> wordOf(const Magnitude& magnitude) noexcept
{
    const std::optional<Uint128> value = doubleWordOf(magnitude);
    return value && *value >> 64 == 0 ? std::optional(static_cast<std::uint64_t>(*value)) : std::nullopt;
}

// Precondition: an integer that is not zero.
std::uint64_t remainderOfInteger(const Magnitude& integer, std::uint64_t word) noexcept
{
    const PreparedDivisor divisor(word);
    const std::uint64_t remainder = remainderOfLimbs(integer, divisor);
    const std::int64_t position = integer.lowestPosition();
    if (position == 0) {
        return remainder;
    }
    const std::uint64_t base = divideWide(limbBase, divisor).remainder;
    return divideWide(static_cast<Uint128>(remainder) * geometricSum(base, static_cast<std::uint64_t>(position), divisor).power, divisor).remainder;
}

}

Magnitude remainderMagnitude(const Magnitude& dividend, const Magnitude& divisor)
{
    if (const std::optional<std::uint64_t> word = wordOf(divisor); word && !dividend.isZero() && dividend.lowestPosition() >= 0) {
        return fromUnsigned(remainderOfInteger(dividend, *word));
    }
    return divModMagnitude(dividend, divisor).remainder;
}

Magnitude divideMagnitude(const Magnitude& dividend, const Magnitude& divisor, std::int64_t significantDigits)
{
    return divideMagnitudeTruncated(dividend, divisor, significantDigits).quotient;
}

namespace {

// Zeros instead of the digits of a quotient beyond significantDigits. Returns whether they were zeros.
bool cutDigits(std::span<Limb> quotient, std::int64_t significantDigits) noexcept
{
    const std::size_t length = significantLength(quotient);
    const std::int64_t drop = static_cast<std::int64_t>(length - 1) * digitsPerLimb + digitCount(quotient[length - 1]) - significantDigits;
    if (drop <= 0) {
        return true;
    }
    const std::span<Limb> dropped = quotient.first(static_cast<std::size_t>(drop / digitsPerLimb));
    bool wereZeros = isZero(dropped);
    std::fill(dropped.begin(), dropped.end(), 0);
    if (const auto partial = static_cast<unsigned>(drop % digitsPerLimb); partial != 0) {
        Limb& lowest = quotient[dropped.size()];
        const Limb rest = lowest % powerOfTenAsUint64(partial);
        wereZeros = wereZeros && rest == 0;
        lowest -= rest;
    }
    return wereZeros;
}

// The first digits of the quotient from the first limbs of both numbers, unless what is left out could change them.
std::optional<Magnitude> quotientFromTheTop(const Magnitude& dividend, const Magnitude& divisor, std::int64_t significantDigits, std::int64_t divisorLimbs)
{
    constexpr std::int64_t guardDigits = digitsPerLimb;
    const Magnitude dividendTop = keepAtOrAbove(dividend, (dividend.highestPosition() + 1 - 2 * divisorLimbs) * digitsPerLimb);
    const Magnitude divisorTop = keepAtOrAbove(divisor, (divisor.highestPosition() + 1 - divisorLimbs) * digitsPerLimb);
    const Magnitude quotient = divideMagnitudeTruncated(dividendTop, divisorTop, significantDigits + guardDigits).quotient;

    // The divisor without its low limbs is right within 1 / 10^(18 (divisorLimbs - 1)), at most a unit of the last guard
    // digit: the whole quotient lies between a unit below this one and two units above it.
    const std::int64_t lastPower = highestDigitPower(quotient) - significantDigits + 1;
    const std::int64_t guardPosition = floorDiv(lastPower - guardDigits, digitsPerLimb);
    const std::uint64_t unit = powerOfTenAsUint64(static_cast<unsigned>(floorMod(lastPower, digitsPerLimb)));
    const std::uint64_t guard = quotient.limbAt(guardPosition) / unit + quotient.limbAt(guardPosition + 1) % unit * (limbBase / unit);
    if (guard < 2 || guard > limbBase - 3) {
        return std::nullopt;
    }
    return keepAtOrAbove(quotient, lastPower);
}

}

TruncatedQuotient divideMagnitudeTruncated(const Magnitude& dividend, const Magnitude& divisor, std::int64_t significantDigits)
{
    assert(!divisor.isZero() && significantDigits >= 1);
    if (dividend.isZero()) {
        return {};
    }
    // More digits than any number can have are as good as this many.
    significantDigits = std::min(significantDigits, 4 * maximumDecimalExponent);
    // The highest digit of the quotient has this weight or the one below: the digits asked are in the limbs from the position
    // `lowest` on.
    const std::int64_t highestPower = highestDigitPower(dividend) - highestDigitPower(divisor);
    const std::int64_t lowest = floorDiv(highestPower - significantDigits, digitsPerLimb);
    const std::uint64_t limbsAsked = (static_cast<std::uint64_t>(significantDigits) + digitsPerLimb - 1) / digitsPerLimb + 2;
    if (const std::optional<ScaledWord> word = scaledWordOf(divisor); word && DivisionByWord::isWorthIt(dividend, limbsAsked)) {
        const DivisionByWord division(dividend, *word, lowest);
        const Magnitude quotient = division.quotient();
        const std::int64_t lastPower = highestDigitPower(quotient) - significantDigits + 1;
        const bool isExact = division.remainder() == 0 && dividend.lowestPosition() - word->position >= lowest && lowestDigitPower(quotient) >= lastPower;
        return {keepAtOrAbove(quotient, lastPower), isExact};
    }
    requireDenseLength(limbsAsked);
    const std::int64_t divisorLowest = divisor.lowestPosition();
    const std::int64_t divisorHighest = divisor.highestPosition();
    const std::uint64_t divisorLength = static_cast<std::uint64_t>(divisorHighest - divisorLowest) + 1;
    if (constexpr std::uint64_t limbsWorthLeavingOut = 16; divisorLength > limbsAsked + limbsWorthLeavingOut) {
        if (std::optional<Magnitude> quotient = quotientFromTheTop(dividend, divisor, significantDigits, static_cast<std::int64_t>(limbsAsked))) {
            return {std::move(*quotient), false};
        }
    }

    // Keeps only the limbs of the dividend that affect the requested digits, since
    // floor(floor(dividend / b^t) / divisor) = floor(dividend / (divisor * b^t)), or pads it with zeros.
    const std::int64_t dividendHighest = dividend.highestPosition();
    const std::int64_t numeratorPosition = lowest + divisorLowest;
    const std::uint64_t numeratorLimbs = static_cast<std::uint64_t>(dividendHighest - numeratorPosition) + 1;
    const bool holdsWholeDividend = dividend.lowestPosition() >= numeratorPosition;

    if (const PlacedLimbs wholeDivisor = divisor.contiguousLimbs(); !wholeDivisor.limbs.empty() && numeratorLimbs <= static_cast<std::uint64_t>(longestShortSpan)) {
        Limb numberOnStack[longestShortSpan];
        const std::span<Limb> number(numberOnStack, static_cast<std::size_t>(numeratorLimbs));
        writeLimbs(number, dividend, numeratorPosition);
        Limb quotientOnStack[longestShortSpan];
        const std::span<Limb> quotient(quotientOnStack, number.size() + 1 - wholeDivisor.limbs.size());
        const bool hasNoRemainder = quotientOfLimbs(quotient, number, wholeDivisor.limbs);
        const bool hasNoMoreDigits = cutDigits(quotient, significantDigits);
        return {Magnitude::fromFewLimbs(lowest, quotient), holdsWholeDividend && hasNoRemainder && hasNoMoreDigits};
    }

    Limbs numeratorStorage;
    Limbs denominatorStorage;
    const std::span<const Limb> numerator = windowOf(dividend, numeratorPosition, dividendHighest, numeratorStorage);
    const std::span<const Limb> denominator = windowOf(divisor, divisorLowest, divisorHighest, denominatorStorage);
    SharedLimbs quotient = SharedLimbs::ofSize(numerator.size() - denominator.size() + 1);
    const std::span<Limb> written(quotient.get()->data(), quotient.size());
    const bool hasNoRemainder = quotientOfLimbs(written, numerator, denominator);
    const bool hasNoMoreDigits = cutDigits(written, significantDigits);
    return {fromWrittenBlock(lowest, std::move(quotient)), holdsWholeDividend && hasNoRemainder && hasNoMoreDigits};
}

Magnitude greatestCommonDivisor(const Magnitude& first, const Magnitude& second)
{
    if (first.isZero()) {
        return second;
    }
    if (second.isZero()) {
        return first;
    }
    assert(first.lowestPosition() >= 0 && second.lowestPosition() >= 0);
    if (const std::optional<Uint128> firstValue = doubleWordOf(first), secondValue = doubleWordOf(second); firstValue && secondValue) {
        const WordDivision limbs = divideByLimbBase(wideGreatestCommonDivisor(*firstValue, *secondValue));
        return Magnitude::fromFewLimbs(0, std::array{limbs.remainder, limbs.quotient});
    }
    if (const std::optional<std::uint64_t> word = wordOf(second)) {
        return fromUnsigned(wordGreatestCommonDivisor(*word, remainderOfInteger(first, *word)));
    }
    if (const std::optional<std::uint64_t> word = wordOf(first)) {
        return fromUnsigned(wordGreatestCommonDivisor(*word, remainderOfInteger(second, *word)));
    }
    Limbs firstStorage;
    Limbs secondStorage;
    return fromLimbs(0, greatestCommonDivisor(windowOf(first, 0, first.highestPosition(), firstStorage), windowOf(second, 0, second.highestPosition(), secondStorage)));
}

Magnitude divideExactly(const Magnitude& dividend, const Magnitude& divisor) { return divide(dividend, divisor, Wanted::ExactQuotient).quotient; }

Magnitude powerOfSmallBase(std::uint64_t base, std::uint64_t exponent)
{
    return raiseMagnitude(fromUnsigned(base), exponent);
}

Magnitude raiseMagnitude(const Magnitude& base, std::uint64_t exponent)
{
    if (exponent == 0) {
        return fromUnsigned(1);
    }
    // From the highest bit of the exponent down: the products that are not squares are by the base, which is short most
    // of the time.
    Magnitude result = base;
    for (int bit = std::bit_width(exponent) - 1; bit-- > 0;) {
        result = mulMagnitude(result, result);
        if ((exponent >> bit & 1) != 0) {
            result = mulMagnitude(result, base);
        }
    }
    return result;
}

PowerSplit splitOffPowersOf(const Magnitude& integer, const Magnitude& base)
{
    assert(!integer.isZero() && integer.lowestPosition() >= 0);
    PowerSplit split{integer, 0};
    std::vector<Magnitude> squares{base};
    const auto dividesOut = [&](std::size_t index) {
        if (compareMagnitude(split.remainingFactor, squares[index]) < 0) {
            return false;
        }
        DivMod division = divModMagnitude(split.remainingFactor, squares[index]);
        if (!division.remainder.isZero()) {
            return false;
        }
        split.remainingFactor = std::move(division.quotient);
        split.count += std::uint64_t{1} << index;
        return true;
    };
    // Up the ladder base, base^2, base^4, ... until one of them does not divide: fewer than 2^k factors are left when
    // base^(2^k) fails, and the way down takes them out.
    std::size_t index = 0;
    for (; dividesOut(index); ++index) {
        squares.push_back(mulMagnitude(squares.back(), squares.back()));
    }
    while (index-- > 0) {
        (void)dividesOut(index);
    }
    return split;
}

FactorsOfTwoAndFive splitOffFactorsOfTwoAndFive(const Magnitude& integer)
{
    assert(!integer.isZero() && integer.lowestPosition() >= 0);
    // The factors of ten are the zeros at the end; what is left holds twos or fives, never both.
    const std::int64_t tenCount = lowestDigitPower(integer);
    const Magnitude withoutTens = tenCount == 0 ? integer : mulMagnitude(integer, powerOfTen(-tenCount));
    constexpr std::int64_t longestNumberDividedLimbByLimb = 64;

    FactorsOfTwoAndFive result;
    if (withoutTens.highestPosition() >= longestNumberDividedLimbByLimb) {
        const int lastDigit = digitAt(withoutTens, 0);
        if (lastDigit % 2 == 0) {
            PowerSplit twos = splitOffPowersOf(withoutTens, fromUnsigned(2));
            result.twoCount = twos.count;
            result.remainingFactor = std::move(twos.remainingFactor);
        } else if (lastDigit == 5) {
            PowerSplit fives = splitOffPowersOf(withoutTens, fromUnsigned(5));
            result.fiveCount = fives.count;
            result.remainingFactor = std::move(fives.remainingFactor);
        } else {
            result.remainingFactor = withoutTens;
        }
    } else {
        Limbs limbs = toLimbs(withoutTens, 0, withoutTens.highestPosition());
        removeLeadingZeros(limbs);
        result.twoCount = stripAllFactors(limbs, std::uint64_t{1} << 63, 63, 2);
        result.fiveCount = stripAllFactors(limbs, 7450580596923828125u, 27, 5); // 5^27
        result.remainingFactor = fromLimbs(0, limbs);
    }
    result.twoCount += static_cast<std::uint64_t>(tenCount);
    result.fiveCount += static_cast<std::uint64_t>(tenCount);
    return result;
}

int digitAt(const Magnitude& magnitude, std::int64_t power) noexcept
{
    const Limb limb = magnitude.limbAt(floorDiv(power, digitsPerLimb));
    return static_cast<int>((limb / powerOfTenAsUint64(static_cast<unsigned>(floorMod(power, digitsPerLimb)))) % 10);
}

std::int64_t highestDigitPower(const Magnitude& magnitude) noexcept
{
    const std::int64_t position = magnitude.highestPosition();
    return position * digitsPerLimb + digitCount(magnitude.limbAt(position)) - 1;
}

std::int64_t lowestDigitPower(const Magnitude& magnitude) noexcept
{
    const std::int64_t position = magnitude.lowestPosition();
    return position * digitsPerLimb + trailingZeroDigits(magnitude.limbAt(position));
}

Magnitude keepAtOrAbove(const Magnitude& magnitude, std::int64_t power)
{
    if (magnitude.isZero()) {
        return magnitude;
    }
    const std::int64_t boundary = floorDiv(power, digitsPerLimb);
    const std::uint64_t unit = powerOfTenAsUint64(static_cast<unsigned>(floorMod(power, digitsPerLimb)));
    if (boundary < magnitude.lowestPosition() || (boundary == magnitude.lowestPosition() && magnitude.limbAt(boundary) % unit == 0)) {
        return magnitude;
    }
    if (boundary > magnitude.highestPosition()) {
        return {};
    }
    if (magnitude.isInline()) {
        const std::span<const Limb> limbs = magnitude.inlineLimbs();
        Limb kept[Magnitude::inlineCapacity];
        const auto skipped = static_cast<std::size_t>(boundary - magnitude.lowestPosition());
        const std::size_t count = limbs.size() - skipped;
        std::copy(limbs.begin() + static_cast<std::ptrdiff_t>(skipped), limbs.end(), kept);
        kept[0] -= kept[0] % unit;
        return Magnitude::fromFewLimbs(boundary, std::span<const Limb>(kept, count));
    }
    Magnitude::Builder builder;
    PieceCursor cursor(magnitude, Direction::Ascending, boundary);
    const Limb boundaryLimb = cursor.piece().limbAt(0);
    builder.appendLimb(boundary, boundaryLimb - boundaryLimb % unit);
    appendPiece(builder, cursor.piece(), 1, cursor.piece().length - 1);
    cursor.advance(cursor.piece().length);
    while (!cursor.exhausted()) {
        appendPiece(builder, cursor.piece(), 0, cursor.piece().length);
        cursor.advance(cursor.piece().length);
    }
    return builder.finish();
}

Magnitude keepBelow(const Magnitude& magnitude, std::int64_t power)
{
    if (magnitude.isZero()) {
        return magnitude;
    }
    const std::int64_t boundary = floorDiv(power, digitsPerLimb);
    const std::uint64_t unit = powerOfTenAsUint64(static_cast<unsigned>(floorMod(power, digitsPerLimb)));
    if (boundary > magnitude.highestPosition()) {
        return magnitude;
    }
    if (boundary < magnitude.lowestPosition()) {
        return {};
    }
    if (magnitude.isInline()) {
        const std::span<const Limb> limbs = magnitude.inlineLimbs();
        Limb kept[Magnitude::inlineCapacity];
        const auto count = static_cast<std::size_t>(boundary - magnitude.lowestPosition()) + 1;
        std::copy(limbs.begin(), limbs.begin() + static_cast<std::ptrdiff_t>(count), kept);
        kept[count - 1] %= unit;
        return Magnitude::fromFewLimbs(magnitude.lowestPosition(), std::span<const Limb>(kept, count));
    }
    Magnitude::Builder builder;
    PieceCursor cursor(magnitude, Direction::Ascending, magnitude.lowestPosition());
    while (cursor.piece().position < boundary) {
        const Piece& piece = cursor.piece();
        const std::uint64_t length = std::min(piece.length, static_cast<std::uint64_t>(boundary - piece.position));
        appendPiece(builder, piece, 0, length);
        cursor.advance(length);
    }
    builder.appendLimb(boundary, cursor.piece().limbAt(0) % unit);
    return builder.finish();
}

}
