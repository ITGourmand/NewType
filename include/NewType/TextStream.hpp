#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <limits>
#include <memory>
#include <string>

namespace NewType {

// The text of a number produced on demand, for numbers too large to store or to print into a std::string:
// reading goes on as long as the caller wants, in constant memory.
class TextStream {
public:
    virtual ~TextStream() = default;

    // Appends the next characters (at most `maxCharacters`, at least one unless the stream is over)
    // to `destination`. Returns false, without appending anything, once the stream is exhausted.
    [[nodiscard]] virtual bool readNextCharacters(std::string& destination, std::size_t maxCharacters) = 0;
};

inline constexpr std::uint64_t unlimitedCharacters = std::numeric_limits<std::uint64_t>::max();

// Longest text that toString()-like functions agree to build in memory (64 MiB).
// Longer numbers must be written through a stream (writeTo, TextStream).
inline constexpr std::size_t defaultMaximumStringLength = std::size_t{1} << 26;

// Copies characters from `source` to `destination` until the stream ends, `characterLimit` characters have been
// written, or the destination fails. Returns the number of characters written.
std::uint64_t copyTextStream(TextStream& source, std::ostream& destination,
    std::uint64_t characterLimit = unlimitedCharacters);

// Reads at most `characterLimit` characters of the stream into a string. When the stream throws, those that it has
// already given are lost: readNextCharacters() leaves them in the string of the caller.
[[nodiscard]] std::string readTextStreamPrefix(TextStream& source, std::size_t characterLimit);

}

namespace NewType::Internal {

// Throws std::length_error for a text of more characters than defaultMaximumStringLength.
void requireStringLength(std::uint64_t length);

// Reads a stream by lengths. A reading that throws reads nothing: the next one starts from the same character.
class TextStreamReader {
public:
    explicit TextStreamReader(std::unique_ptr<TextStream> source) noexcept;

    // Whether the next `count` characters are already there.
    [[nodiscard]] bool hasRead(std::size_t count) const noexcept { return pending_.size() - offset_ >= count; }
    // At most `count` characters, less than that at the end of the stream only.
    [[nodiscard]] std::string read(std::size_t count);

private:
    std::unique_ptr<TextStream> source_;
    // The characters read in advance, of which the first ones have been given.
    std::string pending_;
    std::size_t offset_ = 0;
};

}
