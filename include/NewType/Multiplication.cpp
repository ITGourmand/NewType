#include "NewType/Multiplication.hpp"

#include "NewType/NumberTheoreticTransform.hpp"
#include "NewType/SharedLimbs.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cassert>
#include <utility>

namespace NewType::Internal {

namespace {

class AtomicThresholds {
public:
    explicit AtomicThresholds(AlgorithmThresholds initial) noexcept
        : karatsuba(initial.karatsuba)
        , transform(initial.transform)
    {
    }

    AlgorithmThresholds load() const noexcept { return {karatsuba.load(std::memory_order_relaxed), transform.load(std::memory_order_relaxed)}; }

    void store(AlgorithmThresholds thresholds) noexcept
    {
        karatsuba.store(thresholds.karatsuba, std::memory_order_relaxed);
        transform.store(thresholds.transform, std::memory_order_relaxed);
    }

    std::atomic<std::size_t> karatsuba;
    std::atomic<std::size_t> transform;
};

AtomicThresholds productThresholds{measuredMultiplicationThresholds(vectorRegisters()).products};
AtomicThresholds squareThresholds{measuredMultiplicationThresholds(vectorRegisters()).squares};

// A spin lock, since some platforms have no std::mutex: it only guards the copy of a pointer.
class InstalledBackend {
public:
    InstalledBackend() noexcept = default;
    // The static objects destroyed later still multiply their numbers, without it.
    ~InstalledBackend() { present.store(false, std::memory_order_relaxed); }
    InstalledBackend(const InstalledBackend&) = delete;
    InstalledBackend& operator=(const InstalledBackend&) = delete;

    std::shared_ptr<LargeMultiplicationBackend> load() noexcept
    {
        lock();
        std::shared_ptr<LargeMultiplicationBackend> copy = backend;
        unlock();
        return copy;
    }

    void replace(std::shared_ptr<LargeMultiplicationBackend>& replacement) noexcept
    {
        lock();
        backend.swap(replacement);
        present.store(backend != nullptr, std::memory_order_relaxed);
        unlock();
    }

    bool isPresent() const noexcept { return present.load(std::memory_order_relaxed); }

private:
    void lock() noexcept
    {
        while (busy.test_and_set(std::memory_order_acquire)) {
        }
    }

    void unlock() noexcept { busy.clear(std::memory_order_release); }

    std::atomic_flag busy;
    std::atomic<bool> present{false};
    std::shared_ptr<LargeMultiplicationBackend> backend;
};

InstalledBackend installedBackend;

bool multipliedByBackend(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right) noexcept
{
    if (!installedBackend.isPresent()) {
        return false;
    }
    const std::shared_ptr<LargeMultiplicationBackend> backend = installedBackend.load();
    return backend && std::min(left.size(), right.size()) >= backend->minimumShorterOperandLength() && backend->tryMultiply(product, left, right);
}

// Below it the columns are used, so it never exceeds longestColumn + 1.
std::size_t productColumnsEnd() noexcept { return std::clamp<std::size_t>(productThresholds.karatsuba.load(std::memory_order_relaxed), 2, longestColumn + 1); }
std::size_t squareColumnsEnd() noexcept { return std::clamp<std::size_t>(squareThresholds.karatsuba.load(std::memory_order_relaxed), 3, longestColumn + 1); }

// A column sum is remainder + B (low + B high): the divisions that split the sums do not depend on one another,
// and only carries of at most 2 link a column to the next.
class ColumnNormalizer {
public:
    explicit ColumnNormalizer(Limb* output) noexcept
        : output(output)
    {
    }

    void store(std::size_t column, Uint128 sum) noexcept
    {
        const WideDivision split = divideAnyByLimbBase(sum);
        Limb quotientLow;
        Limb quotientHigh;
        if ((split.quotient >> 64) == 0) {
            const auto quotient = static_cast<std::uint64_t>(split.quotient);
            quotientHigh = quotient / limbBase;
            quotientLow = quotient - quotientHigh * limbBase;
        } else {
            const WordDivision quotientSplit = divideByLimbBase(split.quotient);
            quotientHigh = quotientSplit.quotient;
            quotientLow = quotientSplit.remainder;
        }
        const Limb total = split.remainder + pendingLow + pendingHighFromTwoColumnsBack + carry;
        const Limb overflow = static_cast<Limb>(total >= limbBase) + static_cast<Limb>(total >= 2 * limbBase);
        output[column] = total - overflow * limbBase;
        carry = overflow;
        pendingHighFromTwoColumnsBack = pendingHigh;
        pendingLow = quotientLow;
        pendingHigh = quotientHigh;
    }

    // Writes the limb after the last column; nothing goes further.
    void finish(std::size_t column) noexcept
    {
        const Limb total = pendingLow + pendingHighFromTwoColumnsBack + carry;
        assert(total < limbBase && pendingHigh == 0);
        output[column] = total;
    }

private:
    Limb* output;
    Limb pendingLow = 0;
    Limb pendingHigh = 0;
    Limb pendingHighFromTwoColumnsBack = 0;
    Limb carry = 0;
};

// The same for columns of at most fifteen products: the quotient by B of a column and the limb of the next one add up
// in a word.
class NarrowColumnNormalizer {
public:
    static constexpr std::size_t longestColumn = 15;

    explicit NarrowColumnNormalizer(Limb* output) noexcept
        : output(output)
    {
    }

    void store(std::size_t column, Uint128 sum) noexcept
    {
        const WordDivision split = divideByLimbBase(sum);
        const Limb total = split.remainder + pending + carry;
        carry = total / limbBase;
        output[column] = total - carry * limbBase;
        pending = split.quotient;
    }

    void finish(std::size_t column) noexcept
    {
        assert(pending + carry < limbBase);
        output[column] = pending + carry;
    }

private:
    Limb* output;
    Limb pending = 0;
    Limb carry = 0;
};

// leftLength >= rightLength, rightLength in [1, longestColumn]. The limbs of the columns from firstColumn on.
template <class Normalizer>
[[gnu::always_inline]] inline void multiplyColumns(Limb* product, const Limb* left, std::size_t leftLength, const Limb* right, std::size_t rightLength, std::size_t firstColumn) noexcept
{
    Normalizer normalizer(product);
    const std::size_t columnCount = leftLength + rightLength - 1;
    for (std::size_t column = firstColumn; column < columnCount; ++column) {
        const std::size_t firstLeftIndex = column >= rightLength ? column - rightLength + 1 : 0;
        const std::size_t lastLeftIndex = std::min(column, leftLength - 1);
        Uint128 sum = 0;
        for (std::size_t leftIndex = firstLeftIndex; leftIndex <= lastLeftIndex; ++leftIndex) {
            sum += static_cast<Uint128>(left[leftIndex]) * right[column - leftIndex];
        }
        normalizer.store(column - firstColumn, sum);
    }
    normalizer.finish(columnCount - firstColumn);
}

// length in [1, longestColumn]: each product of two different limbs is computed once and doubled.
template <class Normalizer>
[[gnu::always_inline]] inline void squareColumns(Limb* square, const Limb* value, std::size_t length, std::size_t firstColumn) noexcept
{
    Normalizer normalizer(square);
    const std::size_t columnCount = 2 * length - 1;
    for (std::size_t column = firstColumn; column < columnCount; ++column) {
        const std::size_t firstIndex = column >= length ? column - length + 1 : 0;
        Uint128 sum = 0;
        for (std::size_t index = firstIndex; 2 * index < column; ++index) {
            sum += static_cast<Uint128>(value[index]) * value[column - index];
        }
        sum <<= 1;
        if (column % 2 == 0) {
            sum += static_cast<Uint128>(value[column / 2]) * value[column / 2];
        }
        normalizer.store(column - firstColumn, sum);
    }
    normalizer.finish(columnCount - firstColumn);
}

void multiplyByColumns(Limb* product, const Limb* left, std::size_t leftLength, const Limb* right, std::size_t rightLength, std::size_t firstColumn = 0) noexcept
{
    if (rightLength <= NarrowColumnNormalizer::longestColumn) {
        multiplyColumns<NarrowColumnNormalizer>(product, left, leftLength, right, rightLength, firstColumn);
    } else {
        multiplyColumns<ColumnNormalizer>(product, left, leftLength, right, rightLength, firstColumn);
    }
}

void squareByColumns(Limb* square, const Limb* value, std::size_t length, std::size_t firstColumn = 0) noexcept
{
    if (length <= NarrowColumnNormalizer::longestColumn) {
        squareColumns<NarrowColumnNormalizer>(square, value, length, firstColumn);
    } else {
        squareColumns<ColumnNormalizer>(square, value, length, firstColumn);
    }
}

// The columns of the products of two short numbers of the same length, written out by the compiler: a column is a sum
// of products, without a loop.
template <std::size_t length>
struct ShortColumns {
    static_assert(length <= NarrowColumnNormalizer::longestColumn);
    static constexpr std::size_t count = 2 * length - 1;

    template <std::size_t column>
    [[gnu::always_inline]] static Uint128 sumOfProducts(const Limb* left, const Limb* right) noexcept
    {
        constexpr std::size_t first = column >= length ? column - length + 1 : 0;
        return [&]<std::size_t... offsets>(std::index_sequence<offsets...>) { return ((static_cast<Uint128>(left[first + offsets]) * right[column - first - offsets]) + ...); }(std::make_index_sequence<column + 1 - 2 * first>());
    }

    template <std::size_t column>
    [[gnu::always_inline]] static Uint128 sumOfSquares(const Limb* value) noexcept
    {
        constexpr std::size_t first = column >= length ? column - length + 1 : 0;
        Uint128 sum = [&]<std::size_t... offsets>(std::index_sequence<offsets...>) { return (Uint128{0} + ... + (static_cast<Uint128>(value[first + offsets]) * value[column - first - offsets])); }(std::make_index_sequence<(column + 1) / 2 - first>());
        sum <<= 1;
        if constexpr (column % 2 == 0) {
            sum += static_cast<Uint128>(value[column / 2]) * value[column / 2];
        }
        return sum;
    }

    // The limbs of the columns from length - 2 on.
    static void multiplyHigh(Limb* product, const Limb* left, const Limb* right) noexcept
    {
        NarrowColumnNormalizer normalizer(product);
        [&]<std::size_t... columns>(std::index_sequence<columns...>) { (normalizer.store(columns, sumOfProducts<length - 2 + columns>(left, right)), ...); }(std::make_index_sequence<length + 1>());
        normalizer.finish(length + 1);
    }
    static void squareHigh(Limb* square, const Limb* value) noexcept
    {
        NarrowColumnNormalizer normalizer(square);
        [&]<std::size_t... columns>(std::index_sequence<columns...>) { (normalizer.store(columns, sumOfSquares<length - 2 + columns>(value)), ...); }(std::make_index_sequence<length + 1>());
        normalizer.finish(length + 1);
    }
};

constexpr std::size_t shortestHighProduct = 3;
constexpr std::size_t longestShortHighProduct = 12;
using ShortLengths = std::make_index_sequence<longestShortHighProduct - shortestHighProduct + 1>;

// difference = |first - second|, difference at least as long as both; returns whether first < second.
bool subtractMagnitudes(std::span<Limb> difference, std::span<const Limb> first, std::span<const Limb> second) noexcept
{
    const bool firstIsSmaller = compareLimbs(first, second) < 0;
    const std::span<const Limb> larger = firstIsSmaller ? second : first;
    const std::span<const Limb> smaller = firstIsSmaller ? first : second;
    assert(larger.size() <= difference.size());
    std::copy(larger.begin(), larger.end(), difference.begin());
    std::fill(difference.begin() + static_cast<std::ptrdiff_t>(larger.size()), difference.end(), 0);
    [[maybe_unused]] const Limb borrow = subtractLimbs(difference, difference, smaller.first(significantLength(smaller)));
    assert(borrow == 0);
    return firstIsSmaller;
}

// target += addend, where the sum fits in target.
void addInto(std::span<Limb> target, std::span<const Limb> addend) noexcept
{
    const std::size_t addendLength = significantLength(addend);
    assert(addendLength <= target.size());
    [[maybe_unused]] const Limb carry = addLimbs(target, target, addend.first(addendLength));
    assert(carry == 0);
}

// target -= subtrahend, where subtrahend <= target.
void subtractFrom(std::span<Limb> target, std::span<const Limb> subtrahend) noexcept
{
    const std::size_t subtrahendLength = significantLength(subtrahend);
    assert(subtrahendLength <= target.size());
    [[maybe_unused]] const Limb borrow = subtractLimbs(target, target, subtrahend.first(subtrahendLength));
    assert(borrow == 0);
}

// Room for the parts of a product or of a square, whatever the thresholds: Karatsuba takes 4 halves of the length, some
// limbs more for the carries, then the parts take their own.
std::size_t roomForParts(std::size_t length) noexcept { return 4 * length + 16 * static_cast<std::size_t>(std::bit_width(length)); }

SharedLimbs scratchForProduct(std::size_t longerLength, std::size_t shorterLength)
{
    // An unbalanced product goes by pieces as long as the shorter operand, each one written apart.
    const bool isUnbalanced = 2 * shorterLength <= longerLength + 1;
    return SharedLimbs::ofSize(isUnbalanced ? 2 * shorterLength + roomForParts(shorterLength) : roomForParts(longerLength));
}

SharedLimbs scratchForSquare(std::size_t length) { return SharedLimbs::ofSize(roomForParts(length)); }

std::span<Limb> limbsOf(const SharedLimbs& scratch) noexcept { return {scratch.get()->data(), scratch.size()}; }

// The time of a transform goes with the sum of the lengths, the one of the other products with the shorter length for each
// limb of the longer one: the threshold bears on the harmonic mean of the lengths.
bool isForTransform(const AtomicThresholds& thresholds, std::size_t longerLength, std::size_t shorterLength) noexcept
{
    const std::size_t threshold = thresholds.transform.load(std::memory_order_relaxed);
    const std::size_t productLength = longerLength + shorterLength;
    return productLength <= longestTransformProduct && 2 * shorterLength >= threshold && 2 * static_cast<double>(longerLength) * static_cast<double>(shorterLength) >= static_cast<double>(threshold) * static_cast<double>(productLength);
}

void multiplyUsingScratch(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right, std::span<Limb> scratch);
void squareUsingScratch(std::span<Limb> square, std::span<const Limb> value, std::span<Limb> scratch);

// leftLength >= rightLength > ceil(leftLength / 2), with the subtractive middle product:
// left0 right1 + left1 right0 = left0 right0 + left1 right1 + (left0 - left1)(right1 - right0).
void karatsubaUsingScratch(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right, std::span<Limb> scratch)
{
    const std::size_t lowLength = (left.size() + 1) / 2;
    assert(right.size() > lowLength && left.size() >= right.size());
    assert(scratch.size() >= 4 * lowLength + 1);
    const std::span<const Limb> leftLow = left.first(lowLength);
    const std::span<const Limb> leftHigh = left.subspan(lowLength);
    const std::span<const Limb> rightLow = right.first(lowLength);
    const std::span<const Limb> rightHigh = right.subspan(lowLength);

    multiplyUsingScratch(product.first(2 * lowLength), leftLow, rightLow, scratch);
    multiplyUsingScratch(product.subspan(2 * lowLength), leftHigh, rightHigh, scratch);

    const std::span<Limb> leftDifference = scratch.first(lowLength);
    const std::span<Limb> rightDifference = scratch.subspan(lowLength, lowLength);
    const bool leftDifferenceIsNegative = subtractMagnitudes(leftDifference, leftLow, leftHigh);
    const bool rightDifferenceIsNegative = subtractMagnitudes(rightDifference, rightHigh, rightLow);
    const std::span<Limb> differenceProduct = scratch.subspan(2 * lowLength + 1, 2 * lowLength);
    multiplyUsingScratch(differenceProduct, leftDifference, rightDifference, scratch.subspan(4 * lowLength + 1));

    const std::span<Limb> middle = scratch.first(2 * lowLength + 1);
    std::copy_n(product.begin(), 2 * lowLength, middle.begin());
    middle.back() = 0;
    addInto(middle, product.subspan(2 * lowLength));
    if (leftDifferenceIsNegative == rightDifferenceIsNegative) {
        addInto(middle, differenceProduct);
    } else {
        subtractFrom(middle, differenceProduct);
    }
    addInto(product.subspan(lowLength), middle);
}

void karatsubaSquareUsingScratch(std::span<Limb> square, std::span<const Limb> value, std::span<Limb> scratch)
{
    const std::size_t lowLength = (value.size() + 1) / 2;
    assert(scratch.size() >= 4 * lowLength + 1);
    const std::span<const Limb> low = value.first(lowLength);
    const std::span<const Limb> high = value.subspan(lowLength);

    squareUsingScratch(square.first(2 * lowLength), low, scratch);
    squareUsingScratch(square.subspan(2 * lowLength), high, scratch);

    const std::span<Limb> difference = scratch.first(lowLength);
    (void)subtractMagnitudes(difference, low, high);
    const std::span<Limb> differenceSquare = scratch.subspan(2 * lowLength + 1, 2 * lowLength);
    squareUsingScratch(differenceSquare, difference, scratch.subspan(4 * lowLength + 1));

    const std::span<Limb> middle = scratch.first(2 * lowLength + 1);
    std::copy_n(square.begin(), 2 * lowLength, middle.begin());
    middle.back() = 0;
    addInto(middle, square.subspan(2 * lowLength));
    subtractFrom(middle, differenceSquare);
    addInto(square.subspan(lowLength), middle);
}

// rightLength <= ceil(leftLength / 2): left is cut in pieces as long as right.
void multiplyUnbalancedUsingScratch(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right, std::span<Limb> scratch)
{
    const std::size_t pieceLength = right.size();
    const std::size_t firstPieceLength = std::min(pieceLength, left.size());
    multiplyUsingScratch(product.first(firstPieceLength + pieceLength), left.first(firstPieceLength), right, scratch);
    const std::span<Limb> pieceProduct = scratch.first(2 * pieceLength);
    const std::span<Limb> rest = scratch.subspan(2 * pieceLength);
    for (std::size_t offset = pieceLength; offset < left.size(); offset += pieceLength) {
        const std::size_t length = std::min(pieceLength, left.size() - offset);
        const std::span<Limb> currentProduct = pieceProduct.first(length + pieceLength);
        multiplyUsingScratch(currentProduct, left.subspan(offset, length), right, rest);
        // The previous pieces wrote up to offset + pieceLength.
        const Limb carry = addLimbs(product.subspan(offset, pieceLength), product.subspan(offset, pieceLength), currentProduct.first(pieceLength));
        const std::span<Limb> fresh = product.subspan(offset + pieceLength, length);
        [[maybe_unused]] const Limb overflow = addLimb(fresh, currentProduct.subspan(pieceLength), carry);
        assert(overflow == 0);
    }
}

void multiplyUsingScratch(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right, std::span<Limb> scratch)
{
    if (left.size() < right.size()) {
        std::swap(left, right);
    }
    const std::size_t leftLength = left.size();
    const std::size_t rightLength = right.size();
    assert(product.size() == leftLength + rightLength);
    if (rightLength == 0) {
        std::fill(product.begin(), product.end(), 0);
        return;
    }
    if (left.data() == right.data() && leftLength == rightLength) {
        squareUsingScratch(product, left, scratch);
        return;
    }
    if (rightLength == 1) {
        product[leftLength] = multiplyByLimb(product.first(leftLength), left, right[0]);
        return;
    }
    if (rightLength < productColumnsEnd()) {
        multiplyByColumns(product.data(), left.data(), leftLength, right.data(), rightLength);
        return;
    }
    if (isForTransform(productThresholds, leftLength, rightLength)) {
        multiplyByTransform(product, left, right);
        return;
    }
    if (2 * rightLength <= leftLength + 1) {
        multiplyUnbalancedUsingScratch(product, left, right, scratch);
        return;
    }
    karatsubaUsingScratch(product, left, right, scratch);
}

void squareUsingScratch(std::span<Limb> square, std::span<const Limb> value, std::span<Limb> scratch)
{
    const std::size_t length = value.size();
    assert(square.size() == 2 * length);
    if (length == 0) {
        return;
    }
    if (length < squareColumnsEnd()) {
        squareByColumns(square.data(), value.data(), length);
        return;
    }
    if (isForTransform(squareThresholds, length, length)) {
        squareByTransform(square, value);
        return;
    }
    karatsubaSquareUsingScratch(square, value, scratch);
}

}

MultiplicationThresholds measuredMultiplicationThresholds(VectorRegisters registers) noexcept
{
    switch (registers) {
    case VectorRegisters::Bits256:
        return {{64, 130}, {112, 170}};
    case VectorRegisters::Bits128:
        return {{64, 320}, {112, 350}};
    case VectorRegisters::None:
        break;
    }
    return {{64, 800}, {112, 900}};
}

MultiplicationThresholds multiplicationThresholds() noexcept
{
    return {productThresholds.load(), squareThresholds.load()};
}

void setMultiplicationThresholds(MultiplicationThresholds thresholds) noexcept
{
    productThresholds.store(thresholds.products);
    squareThresholds.store(thresholds.squares);
}

void setLargeMultiplicationBackend(std::shared_ptr<LargeMultiplicationBackend> backend) noexcept { installedBackend.replace(backend); }

void multiplyLimbs(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right)
{
    if (std::min(left.size(), right.size()) < productColumnsEnd()) {
        multiplyUsingScratch(product, left, right, {});
        return;
    }
    if (left.data() == right.data() && left.size() == right.size()) {
        squareLimbs(product, left);
        return;
    }
    if (multipliedByBackend(product, left, right)) {
        return;
    }
    const auto [shorterLength, longerLength] = std::minmax({left.size(), right.size()});
    if (isForTransform(productThresholds, longerLength, shorterLength)) {
        multiplyByTransform(product, left, right);
        return;
    }
    const SharedLimbs scratch = scratchForProduct(longerLength, shorterLength);
    multiplyUsingScratch(product, left, right, limbsOf(scratch));
}

void squareLimbs(std::span<Limb> square, std::span<const Limb> value)
{
    if (value.size() < squareColumnsEnd()) {
        squareUsingScratch(square, value, {});
        return;
    }
    if (multipliedByBackend(square, value, value)) {
        return;
    }
    if (isForTransform(squareThresholds, value.size(), value.size())) {
        squareByTransform(square, value);
        return;
    }
    const SharedLimbs scratch = scratchForSquare(value.size());
    squareUsingScratch(square, value, limbsOf(scratch));
}

Limbs multiplyLimbs(std::span<const Limb> left, std::span<const Limb> right)
{
    left = left.first(significantLength(left));
    right = right.first(significantLength(right));
    if (left.empty() || right.empty()) {
        return {};
    }
    Limbs product(left.size() + right.size());
    multiplyLimbs(product, left, right);
    removeLeadingZeros(product);
    return product;
}

void multiplySchoolbook(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right)
{
    if (left.size() < right.size()) {
        std::swap(left, right);
    }
    if (right.empty()) {
        std::fill(product.begin(), product.end(), 0);
        return;
    }
    const std::size_t firstBlockLength = std::min(right.size(), longestColumn);
    multiplyByColumns(product.data(), left.data(), left.size(), right.data(), firstBlockLength);
    std::fill(product.begin() + static_cast<std::ptrdiff_t>(left.size() + firstBlockLength), product.end(), 0);
    Limbs blockProduct;
    for (std::size_t offset = firstBlockLength; offset < right.size(); offset += longestColumn) {
        const std::size_t blockLength = std::min(longestColumn, right.size() - offset);
        blockProduct.assign(left.size() + blockLength, 0);
        multiplyByColumns(blockProduct.data(), left.data(), left.size(), right.data() + offset, blockLength);
        addInto(product.subspan(offset), blockProduct);
    }
}

void squareSchoolbook(std::span<Limb> square, std::span<const Limb> value)
{
    if (value.empty()) {
        return;
    }
    if (value.size() <= longestColumn) {
        squareByColumns(square.data(), value.data(), value.size());
        return;
    }
    multiplySchoolbook(square, value, Limbs(value.begin(), value.end()));
}

void multiplyHigh(Limb* product, const Limb* left, const Limb* right, std::size_t length) noexcept
{
    static constexpr auto shortProducts = []<std::size_t... indices>(std::index_sequence<indices...>) { return std::array{ShortColumns<shortestHighProduct + indices>::multiplyHigh...}; }(ShortLengths());
    if (length <= longestShortHighProduct) {
        shortProducts[length - shortestHighProduct](product, left, right);
    } else {
        multiplyByColumns(product, left, length, right, length, length - 2);
    }
}

void squareHigh(Limb* square, const Limb* value, std::size_t length) noexcept
{
    static constexpr auto shortSquares = []<std::size_t... indices>(std::index_sequence<indices...>) { return std::array{ShortColumns<shortestHighProduct + indices>::squareHigh...}; }(ShortLengths());
    if (length <= longestShortHighProduct) {
        shortSquares[length - shortestHighProduct](square, value);
    } else {
        squareByColumns(square, value, length, length - 2);
    }
}

void multiplyKaratsuba(std::span<Limb> product, std::span<const Limb> left, std::span<const Limb> right)
{
    if (left.size() < right.size()) {
        std::swap(left, right);
    }
    if (right.size() < 2 || 2 * right.size() <= left.size() + 1) {
        multiplyLimbs(product, left, right);
        return;
    }
    const SharedLimbs scratch = scratchForProduct(left.size(), right.size());
    karatsubaUsingScratch(product, left, right, limbsOf(scratch));
}

void squareKaratsuba(std::span<Limb> square, std::span<const Limb> value)
{
    if (value.size() < 2) {
        squareLimbs(square, value);
        return;
    }
    const SharedLimbs scratch = scratchForSquare(value.size());
    karatsubaSquareUsingScratch(square, value, limbsOf(scratch));
}

}
