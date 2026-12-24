#include "NewType/Codec.hpp"

#include "NewType/Interruption.hpp"
#include "NewType/Magnitude.hpp"
#include "NewType/TextStream.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace NewType::Internal {

namespace {

[[noreturn]] void invalidFormat(std::string_view text, const char* reason)
{
    throw std::invalid_argument(std::string("NewType: invalid number (") + reason + "): " + quoted(text));
}

// The bytes of the readable character that starts a text in UTF-8, 0 for another byte.
std::size_t lengthOfReadableCharacter(std::string_view text) noexcept
{
    const auto first = static_cast<unsigned char>(text.front());
    if (first < 0x80) {
        return first >= 0x20 && first != 0x7F ? 1 : 0;
    }
    const std::size_t length = first < 0xC2 || first > 0xF4 ? 0 : first < 0xE0 ? 2
        : first < 0xF0                                                         ? 3
                                                                               : 4;
    const std::string_view character = text.substr(0, length);
    const bool isWhole = character.size() == length && std::all_of(character.begin() + (length != 0 ? 1 : 0), character.end(), [](char byte) { return (static_cast<unsigned char>(byte) & 0xC0) == 0x80; });
    return isWhole ? length : 0;
}

constexpr bool isDigit(char c) noexcept { return c >= '0' && c <= '9'; }
constexpr bool isSpace(char c) noexcept
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

// Eight digits are read and written at once, side by side in a word whose lowest byte is the first character.
constexpr std::size_t digitsPerWord = 8;
constexpr bool canUseWords = std::endian::native == std::endian::little;

std::uint64_t wordOfCharacters(const char* text) noexcept
{
    std::uint64_t word = 0;
    std::memcpy(&word, text, digitsPerWord);
    return word;
}

bool areEightDigits(std::uint64_t characters) noexcept
{
    // The high halves of the bytes are 3, and still are once 6 is added: no digit is above 9.
    constexpr std::uint64_t highHalves = 0xF0F0F0F0F0F0F0F0;
    constexpr std::uint64_t threes = 0x3030303030303030;
    return (characters & highHalves) == threes && ((characters + 0x0606060606060606) & highHalves) == threes;
}

// The number of digits that a text begins with.
std::size_t countLeadingDigits(std::string_view text) noexcept
{
    std::size_t count = 0;
    while (text.size() - count >= digitsPerWord && areEightDigits(wordOfCharacters(text.data() + count))) {
        count += digitsPerWord;
    }
    while (count < text.size() && isDigit(text[count])) {
        ++count;
    }
    return count;
}

std::uint64_t numberOfDigits(const char* digits, std::size_t count) noexcept
{
    std::uint64_t number = 0;
    for (std::size_t index = 0; index < count; ++index) {
        number = number * 10 + static_cast<unsigned>(digits[index] - '0');
    }
    return number;
}

std::uint64_t numberOfEightDigits(const char* digits) noexcept
{
    if constexpr (!canUseWords) {
        return numberOfDigits(digits, digitsPerWord);
    }
    std::uint64_t word = wordOfCharacters(digits) - 0x3030303030303030;
    // Two digits in every other byte, then the four pairs together: 10^6 and 10^4, 100 and 1 being their weights.
    word = word * 10 + (word >> 8);
    constexpr std::uint64_t firstAndThirdPairs = 0x000000FF000000FF;
    const std::uint64_t fromFirstAndThird = (word & firstAndThirdPairs) * ((std::uint64_t{1'000'000} << 32) + 100);
    const std::uint64_t fromSecondAndFourth = ((word >> 16) & firstAndThirdPairs) * ((std::uint64_t{10'000} << 32) + 1);
    return (fromFirstAndThird + fromSecondAndFourth) >> 32;
}

Limb limbOfDigits(const char* digits) noexcept
{
    return numberOfEightDigits(digits) * 10'000'000'000 + numberOfEightDigits(digits + digitsPerWord) * 100 + numberOfDigits(digits + 2 * digitsPerWord, digitsPerLimb - 2 * digitsPerWord);
}

// number < 10^count.
void writeDigits(char* text, std::uint64_t number, std::size_t count) noexcept
{
    for (; count != 0; --count) {
        text[count - 1] = static_cast<char>('0' + number % 10);
        number /= 10;
    }
}

// number < 10^8.
void writeEightDigits(char* text, std::uint64_t number) noexcept
{
    if constexpr (!canUseWords) {
        writeDigits(text, number, digitsPerWord);
        return;
    }
    // Halves of 32 bits, quarters of 16 bits, then bytes, the first digits in the low ones. The quotients by 100 and by 10
    // are products by nearly 2^20 / 100 and 2^10 / 10.
    const std::uint64_t halves = number / 10'000 + ((number % 10'000) << 32);
    const std::uint64_t hundreds = ((halves * 10'486) >> 20) & 0x0000007F0000007F;
    const std::uint64_t quarters = hundreds + ((halves - 100 * hundreds) << 16);
    const std::uint64_t tens = ((quarters * 103) >> 10) & 0x000F000F000F000F;
    const std::uint64_t characters = tens + ((quarters - 10 * tens) << 8) + 0x3030303030303030;
    std::memcpy(text, &characters, digitsPerWord);
}

void writeLimb(char* text, Limb limb) noexcept
{
    constexpr std::uint64_t unitOfWord = 100'000'000;
    const std::uint64_t upper = limb / unitOfWord;
    writeDigits(text, upper / unitOfWord, digitsPerLimb - 2 * digitsPerWord);
    writeEightDigits(text + digitsPerLimb - 2 * digitsPerWord, upper % unitOfWord);
    writeEightDigits(text + digitsPerLimb - digitsPerWord, limb % unitOfWord);
}

}

std::string readable(std::string_view text)
{
    std::string shown;
    while (!text.empty()) {
        const std::size_t length = lengthOfReadableCharacter(text);
        if (length != 0) {
            shown += text.substr(0, length);
        } else {
            constexpr std::string_view digits = "0123456789ABCDEF";
            const auto byte = static_cast<unsigned char>(text.front());
            shown += {'\\', 'x', digits[byte / 16], digits[byte % 16]};
        }
        text.remove_prefix(std::max<std::size_t>(length, 1));
    }
    return shown;
}

std::string quoted(std::string_view text)
{
    constexpr std::size_t longestShown = 60;
    if (text.size() <= longestShown) {
        return "\"" + readable(text) + "\"";
    }
    // Not in the middle of a character.
    std::size_t end = longestShown;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) {
        --end;
    }
    return "\"" + readable(text.substr(0, end)) + "...\"";
}

ParsedNumber parseDecimal(std::string_view text)
{
    std::size_t textPosition = 0;
    std::size_t textEnd = text.size();
    while (textPosition < textEnd && isSpace(text[textPosition])) {
        ++textPosition;
    }
    while (textEnd > textPosition && isSpace(text[textEnd - 1])) {
        --textEnd;
    }
    if (textPosition == textEnd) {
        invalidFormat(text, "empty text");
    }

    bool negative = false;
    if (text[textPosition] == '+' || text[textPosition] == '-') {
        negative = text[textPosition] == '-';
        ++textPosition;
    }

    const auto takeDigits = [&] {
        const std::string_view rest = text.substr(textPosition, textEnd - textPosition);
        const std::string_view digits = rest.substr(0, countLeadingDigits(rest));
        textPosition += digits.size();
        return digits;
    };
    std::string_view integerDigits = takeDigits();
    std::string_view fractionDigits;
    if (textPosition < textEnd && text[textPosition] == '.') {
        ++textPosition;
        fractionDigits = takeDigits();
    }
    if (integerDigits.empty() && fractionDigits.empty()) {
        invalidFormat(text, "no digit");
    }

    // The exponent saturates: it is only rejected when the number is not zero.
    std::int64_t exponent = 0;
    bool exponentOverflow = false;
    if (textPosition < textEnd && (text[textPosition] == 'e' || text[textPosition] == 'E')) {
        ++textPosition;
        bool exponentNegative = false;
        if (textPosition < textEnd && (text[textPosition] == '+' || text[textPosition] == '-')) {
            exponentNegative = text[textPosition] == '-';
            ++textPosition;
        }
        if (textPosition == textEnd || !isDigit(text[textPosition])) {
            invalidFormat(text, "incomplete exponent");
        }
        constexpr std::int64_t exponentCap = maximumDecimalExponent * 4;
        for (; textPosition < textEnd && isDigit(text[textPosition]); ++textPosition) {
            exponent = exponent * 10 + (text[textPosition] - '0');
            if (exponent > exponentCap) {
                exponent = exponentCap;
                exponentOverflow = true;
            }
        }
        if (exponentNegative) {
            exponent = -exponent;
        }
    }
    if (textPosition != textEnd) {
        invalidFormat(text, "unexpected character");
    }

    // The digits without the point. Leading zeros go away and trailing zeros become exponent.
    integerDigits.remove_prefix(std::min(integerDigits.find_first_not_of('0'), integerDigits.size()));
    std::string joinedDigits;
    std::string_view digits = integerDigits.empty() ? fractionDigits : integerDigits;
    if (!integerDigits.empty() && !fractionDigits.empty()) {
        joinedDigits.reserve(integerDigits.size() + fractionDigits.size());
        joinedDigits.append(integerDigits).append(fractionDigits);
        digits = joinedDigits;
    }
    digits.remove_prefix(std::min(digits.find_first_not_of('0'), digits.size()));
    if (digits.empty()) {
        return {};
    }
    const std::size_t trailingZeros = digits.size() - digits.find_last_not_of('0') - 1;
    digits.remove_suffix(trailingZeros);
    const auto length = static_cast<std::int64_t>(digits.size());

    if (exponentOverflow) {
        throw std::out_of_range("NewType: exponent out of range");
    }
    const std::int64_t lowPower = exponent - static_cast<std::int64_t>(fractionDigits.size()) + static_cast<std::int64_t>(trailingZeros);
    const std::int64_t highPower = lowPower + length - 1;
    if (lowPower > maximumDecimalExponent || lowPower < -maximumDecimalExponent || highPower > maximumDecimalExponent || highPower < -maximumDecimalExponent) {
        throw std::out_of_range("NewType: exponent out of range");
    }

    // Limbs of 18 digits from the least significant one, which ends with zeros.
    const std::int64_t lowLimb = floorDiv(lowPower, digitsPerLimb);
    const auto shift = static_cast<unsigned>(floorMod(lowPower, digitsPerLimb));
    const auto readLimbs = [&](std::span<Limb> limbs) {
        const char* end = digits.data() + digits.size();
        std::size_t left = digits.size();
        std::size_t room = digitsPerLimb - shift;
        for (Limb& limb : limbs) {
            const std::size_t count = std::min(room, left);
            end -= count;
            left -= count;
            limb = count == digitsPerLimb ? limbOfDigits(end) : numberOfDigits(end, count);
            room = digitsPerLimb;
        }
        limbs.front() *= powerOfTenAsUint64(shift);
    };
    const std::size_t limbCount = (digits.size() + shift + digitsPerLimb - 1) / digitsPerLimb;
    if (std::array<Limb, Magnitude::inlineCapacity + 1> few; limbCount <= few.size()) {
        readLimbs(std::span(few).first(limbCount));
        return {negative, Magnitude::fromFewLimbs(lowLimb, std::span(few).first(limbCount))};
    }
    SharedLimbs block = SharedLimbs::ofSize(limbCount);
    readLimbs({block.get()->data(), limbCount});
    return {negative, fromWrittenBlock(lowLimb, std::move(block))};
}

std::optional<ShortDecimal> shortDecimalOf(std::string_view text) noexcept
{
    constexpr unsigned mostDigits = 18;
    ShortDecimal decimal{text.starts_with('-'), 0, 0};
    text.remove_prefix(decimal.negative ? 1 : 0);
    if (text.size() > mostDigits + 1) {
        return std::nullopt;
    }
    unsigned digitCount = 0;
    bool sawPoint = false;
    for (const char character : text) {
        if (isDigit(character)) {
            decimal.digits = decimal.digits * 10 + static_cast<std::uint64_t>(character - '0');
            decimal.fractionDigits += sawPoint ? 1 : 0;
            ++digitCount;
        } else if (character == '.' && !sawPoint) {
            sawPoint = true;
        } else {
            return std::nullopt;
        }
    }
    return digitCount != 0 && digitCount <= mostDigits ? std::optional(decimal) : std::nullopt;
}

std::optional<PowerNotation> splitPowerNotation(std::string_view text)
{
    std::size_t operatorPosition = text.find('^');
    std::size_t operatorLength = 1;
    if (operatorPosition == std::string_view::npos) {
        operatorPosition = text.find("**");
        operatorLength = 2;
        if (operatorPosition == std::string_view::npos) {
            return std::nullopt;
        }
    }
    PowerNotation notation;
    notation.base = text.substr(0, operatorPosition);
    while (!notation.base.empty() && isSpace(notation.base.front())) {
        notation.base.remove_prefix(1);
    }
    if (!notation.base.empty() && (notation.base.front() == '+' || notation.base.front() == '-')) {
        notation.negative = notation.base.front() == '-';
        notation.base.remove_prefix(1);
    }
    if (!notation.base.empty() && (notation.base.front() == '+' || notation.base.front() == '-')) {
        invalidFormat(text, "two signs");
    }
    std::string_view exponentText = text.substr(operatorPosition + operatorLength);
    while (!exponentText.empty() && isSpace(exponentText.front())) {
        exponentText.remove_prefix(1);
    }
    while (!exponentText.empty() && isSpace(exponentText.back())) {
        exponentText.remove_suffix(1);
    }
    bool negative = false;
    if (!exponentText.empty() && (exponentText.front() == '+' || exponentText.front() == '-')) {
        negative = exponentText.front() == '-';
        exponentText.remove_prefix(1);
    }
    if (exponentText.empty() || !std::all_of(exponentText.begin(), exponentText.end(), isDigit)) {
        invalidFormat(text, "the exponent of a power must be an integer");
    }
    constexpr std::int64_t exponentCap = maximumDecimalExponent * 4;
    for (const char digit : exponentText) {
        notation.exponent = notation.exponent * 10 + (digit - '0');
        if (notation.exponent > exponentCap) {
            notation.exponent = exponentCap;
            notation.exponentIsClamped = true;
        }
    }
    if (negative) {
        notation.exponent = -notation.exponent;
    }
    return notation;
}

namespace {

// Output buffer that can skip leading digits, stop after N digits and insert a point after I digits.
class DigitWriter {
public:
    DigitWriter(const Sink& sink, std::uint64_t skip, std::uint64_t total, std::int64_t dotAfter)
        : sink_(sink)
        , skip_(skip)
        , remaining_(total)
        , dotAfter_(dotAfter)
        , dotPending_(dotAfter > 0)
    {
        // A small buffer for a small number, at most one flush block for a large one.
        buffer_.reserve(static_cast<std::size_t>(std::min<std::uint64_t>(total + 64, flushSize + 4096)));
    }

    void put(std::string_view text)
    {
        buffer_.append(text);
        if (buffer_.size() >= flushSize) {
            flush();
        }
    }

    void putZeros(std::uint64_t count)
    {
        static constexpr std::array<char, 4096> zeros = [] {
            std::array<char, 4096> text;
            text.fill('0');
            return text;
        }();
        while (count > 0) {
            const std::uint64_t length = std::min<std::uint64_t>(count, zeros.size());
            put(std::string_view(zeros.data(), static_cast<std::size_t>(length)));
            count -= length;
        }
    }

    // The 18 digits of a limb.
    void limb(Limb value)
    {
        char text[digitsPerLimb];
        writeLimb(text, value);
        digits(text, digitsPerLimb);
    }

    // `count` limbs equal to value.
    void repeatedLimbs(Limb value, std::uint64_t count)
    {
        if (count == 1) {
            limb(value);
            return;
        }
        constexpr std::uint64_t maximumLimbsPerBlock = 256;
        const std::uint64_t limbsPerBlock = std::min(count, maximumLimbsPerBlock);
        std::string block(static_cast<std::size_t>(limbsPerBlock) * digitsPerLimb, '0');
        for (std::uint64_t index = 0; index < limbsPerBlock; ++index) {
            writeLimb(block.data() + index * digitsPerLimb, value);
        }
        while (count > 0 && remaining_ > 0) {
            const std::uint64_t now = std::min(count, limbsPerBlock);
            digits(block.data(), static_cast<std::size_t>(now) * digitsPerLimb);
            count -= now;
        }
    }

    // Limbs from the highest: limbs[count - 1] first.
    void limbsFromTop(const Limb* limbs, std::uint64_t count)
    {
        constexpr std::uint64_t limbsPerBlock = 256;
        char block[limbsPerBlock * digitsPerLimb];
        while (count > 0 && remaining_ > 0) {
            const std::uint64_t now = std::min(count, limbsPerBlock);
            for (std::uint64_t index = 0; index < now; ++index) {
                writeLimb(block + index * digitsPerLimb, limbs[count - 1 - index]);
            }
            digits(block, static_cast<std::size_t>(now) * digitsPerLimb);
            count -= now;
        }
    }

    [[nodiscard]] bool wantsMore() const noexcept { return remaining_ > 0; }

    void flush()
    {
        stopIfInterrupted();
        if (!buffer_.empty()) {
            sink_(buffer_);
            buffer_.clear();
        }
    }

private:
    static constexpr std::size_t flushSize = 1 << 16;

    const Sink& sink_;
    std::string buffer_;
    std::uint64_t skip_;
    std::uint64_t remaining_;
    std::int64_t dotAfter_;
    bool dotPending_;
    std::uint64_t emitted_ = 0;

    void digits(const char* digitStart, std::size_t length)
    {
        if (skip_ > 0) {
            const std::size_t s = static_cast<std::size_t>(std::min<std::uint64_t>(skip_, length));
            digitStart += s;
            length -= s;
            skip_ -= s;
        }
        if (length > remaining_) {
            length = static_cast<std::size_t>(remaining_);
        }
        if (length == 0) {
            return;
        }
        remaining_ -= length;

        if (dotPending_ && emitted_ <= static_cast<std::uint64_t>(dotAfter_) && static_cast<std::uint64_t>(dotAfter_) < emitted_ + length) {
            const std::size_t offset = static_cast<std::size_t>(static_cast<std::uint64_t>(dotAfter_) - emitted_);
            put(std::string_view(digitStart, offset));
            put(".");
            put(std::string_view(digitStart + offset, length - offset));
            dotPending_ = false;
        } else {
            put(std::string_view(digitStart, length));
        }
        emitted_ += length;
    }
};

}

namespace {

// The text of an inline number whose limbs are all near the point.
class ShortText {
public:
    ShortText(const Magnitude& magnitude, bool negative) noexcept
    {
        if (!magnitude.isInline() || (!magnitude.isZero() && (magnitude.lowestPosition() < -mostLimbsOnASide || magnitude.highestPosition() >= mostLimbsOnASide))) {
            return;
        }
        char* end = characters_;
        if (negative) {
            *end++ = '-';
        }
        std::int64_t position = magnitude.isZero() ? 0 : std::max<std::int64_t>(magnitude.highestPosition(), 0);
        end = std::to_chars(end, characters_ + sizeof characters_, magnitude.limbAt(position)).ptr;
        const auto writeLimbsDownTo = [&](std::int64_t lowest) {
            while (position > lowest) {
                writeLimb(end, magnitude.limbAt(--position));
                end += digitsPerLimb;
            }
        };
        writeLimbsDownTo(0);
        if (!magnitude.isZero() && magnitude.lowestPosition() < 0) {
            *end++ = '.';
            writeLimbsDownTo(magnitude.lowestPosition());
            while (end[-1] == '0') {
                --end;
            }
        }
        length_ = static_cast<std::size_t>(end - characters_);
    }
    // Empty for the other numbers.
    [[nodiscard]] std::string_view view() const noexcept { return {characters_, length_}; }

private:
    static constexpr std::int64_t mostLimbsOnASide = Magnitude::inlineCapacity;

    char characters_[2 * mostLimbsOnASide * digitsPerLimb + 3];
    std::size_t length_ = 0;
};

}

void formatDecimal(const Magnitude& magnitude, bool negative, bool scientific, const Sink& sink)
{
    if (magnitude.isZero()) {
        sink(scientific ? "0e0" : "0");
        return;
    }
    if (!scientific) {
        if (const ShortText text(magnitude, negative); !text.view().empty()) {
            sink(text.view());
            return;
        }
    }

    const std::int64_t highPower = highestDigitPower(magnitude);
    const std::int64_t lowPower = lowestDigitPower(magnitude);
    const std::uint64_t total = static_cast<std::uint64_t>(highPower - lowPower) + 1; // significant digits

    const std::int64_t highLimb = magnitude.highestPosition();
    const auto skip = static_cast<std::uint64_t>(digitsPerLimb - digitCount(magnitude.limbAt(highLimb)));

    std::int64_t dotAfter = -1;
    if (scientific) {
        if (total > 1) {
            dotAfter = 1;
        }
    } else if (highPower >= 0 && total > static_cast<std::uint64_t>(highPower) + 1) {
        dotAfter = highPower + 1;
    }

    DigitWriter writer(sink, skip, total, dotAfter);
    if (negative) {
        writer.put("-");
    }
    if (!scientific && highPower < 0) {
        writer.put("0.");
        writer.putZeros(static_cast<std::uint64_t>(-highPower - 1));
    }

    for (PieceCursor cursor(magnitude, Direction::Descending, highLimb); !cursor.exhausted(); cursor.advance(cursor.piece().length)) {
        const Piece& piece = cursor.piece();
        switch (piece.shape) {
        case PieceShape::Zero:
            writer.repeatedLimbs(0, piece.length);
            break;
        case PieceShape::Repeated:
            writer.repeatedLimbs(piece.repeatedLimb, piece.length);
            break;
        case PieceShape::Dense:
            writer.limbsFromTop(piece.limbs, piece.length);
            break;
        case PieceShape::Periodic:
            for (std::uint64_t index = piece.length; index-- > 0 && writer.wantsMore();) {
                writer.limb(piece.limbAt(index));
            }
            break;
        }
        if (!writer.wantsMore()) {
            break;
        }
    }

    if (scientific) {
        writer.put("e");
        char buffer[24];
        const auto result = std::to_chars(buffer, buffer + sizeof buffer, highPower);
        writer.put(std::string_view(buffer, static_cast<std::size_t>(result.ptr - buffer)));
    } else if (highPower >= 0 && total < static_cast<std::uint64_t>(highPower) + 1) {
        writer.putZeros(static_cast<std::uint64_t>(highPower) + 1 - total);
    }
    writer.flush();
}

std::uint64_t textLengthOf(const Magnitude& magnitude, bool scientific) noexcept
{
    if (magnitude.isZero()) {
        return 1;
    }
    const std::int64_t highestPower = highestDigitPower(magnitude);
    const std::int64_t lowestPower = lowestDigitPower(magnitude);
    if (constexpr std::uint64_t charactersOfAnExponent = 20; scientific) {
        return static_cast<std::uint64_t>(highestPower - lowestPower) + charactersOfAnExponent;
    }
    const std::uint64_t integerCharacters = highestPower >= 0 ? static_cast<std::uint64_t>(highestPower) + 1 : 1;
    const std::uint64_t fractionCharacters = lowestPower < 0 ? static_cast<std::uint64_t>(-lowestPower) + 1 : 0;
    return integerCharacters + fractionCharacters + 1; // + sign
}

std::string formatDecimalString(const Magnitude& magnitude, bool negative, bool scientific)
{
    if (!scientific) {
        if (const ShortText text(magnitude, negative); !text.view().empty()) {
            return std::string(text.view());
        }
    }
    if (const std::uint64_t length = textLengthOf(magnitude, scientific); length > NewType::defaultMaximumStringLength) {
        const char* const advice = scientific ? "" : " or use scientific notation";
        throw std::length_error("NewType: the text of this number would have about " + std::to_string(length) + " characters, too many for a string; write it with writeTo(std::ostream&)" + advice);
    }
    std::string out;
    formatDecimal(magnitude, negative, scientific, [&](std::string_view piece) { out.append(piece); });
    return out;
}

std::optional<double> parseDouble(std::string_view text)
{
#if defined(__cpp_lib_to_chars)
    double value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size() || !std::isfinite(value)) {
        return std::nullopt;
    }
#else
    // libc++ before LLVM 20 (Apple, older Emscripten) has no floating-point from_chars. strtod reads the point of the
    // locale: it gets the digits without a point, and an exponent that makes up for it.
    const std::size_t marker = std::min(text.find_first_of("eE"), text.size());
    std::string digits(text.substr(0, marker));
    if (digits.find_first_not_of("-.0123456789") != std::string::npos) {
        return std::nullopt;
    }
    std::int64_t exponent = 0;
    if (marker != text.size()) {
        const std::string_view exponentText = text.substr(marker + (text.substr(marker + 1).starts_with('+') ? 2 : 1));
        const auto [end, error] = std::from_chars(exponentText.data(), exponentText.data() + exponentText.size(), exponent);
        if (error != std::errc() || end != exponentText.data() + exponentText.size()) {
            return std::nullopt;
        }
    }
    if (const std::size_t point = digits.find('.'); point != std::string::npos) {
        exponent -= static_cast<std::int64_t>(digits.size() - point - 1);
        digits.erase(point, 1);
        if (digits.find('.') != std::string::npos) {
            return std::nullopt;
        }
    }
    const bool isZero = digits.find_first_of("123456789") == std::string::npos;
    const std::string integerText = digits + "e" + std::to_string(exponent);
    char* end = nullptr;
    const double value = std::strtod(integerText.c_str(), &end);
    if (end != integerText.c_str() + integerText.size() || !std::isfinite(value) || (value == 0 && !isZero)) {
        return std::nullopt;
    }
#endif
    return value;
}

}
