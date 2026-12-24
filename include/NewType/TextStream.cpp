#include "NewType/TextStream.hpp"

#include "NewType/Interruption.hpp"

#include <algorithm>
#include <ostream>
#include <stdexcept>
#include <utility>

namespace NewType {

namespace {
constexpr std::size_t copyChunkSize = std::size_t{1} << 16;
}

std::uint64_t copyTextStream(TextStream& source, std::ostream& destination, std::uint64_t characterLimit)
{
    std::uint64_t written = 0;
    std::string chunk;
    chunk.reserve(copyChunkSize);
    while (written < characterLimit) {
        Internal::stopIfInterrupted();
        chunk.clear();
        const std::uint64_t remaining = characterLimit - written;
        const std::size_t request = static_cast<std::size_t>(std::min<std::uint64_t>(remaining, copyChunkSize));
        if (!source.readNextCharacters(chunk, request)) {
            break;
        }
        if (!destination.write(chunk.data(), static_cast<std::streamsize>(chunk.size()))) {
            break;
        }
        written += chunk.size();
    }
    destination.flush();
    return written;
}

std::string readTextStreamPrefix(TextStream& source, std::size_t characterLimit)
{
    std::string prefix;
    while (prefix.size() < characterLimit) {
        if (!source.readNextCharacters(prefix, characterLimit - prefix.size())) {
            break;
        }
    }
    return prefix;
}

void Internal::requireStringLength(std::uint64_t length)
{
    if (length > defaultMaximumStringLength) {
        throw std::length_error("NewType: " + std::to_string(length) + " digits do not fit in a string; ask for fewer of them, or write the number through a stream");
    }
}

Internal::TextStreamReader::TextStreamReader(std::unique_ptr<TextStream> source) noexcept
    : source_(std::move(source))
{
}

std::string Internal::TextStreamReader::read(std::size_t count)
{
    constexpr std::size_t charactersReadAhead = 4096;
    while (!hasRead(count)) {
        pending_.erase(0, std::exchange(offset_, 0));
        if (!source_->readNextCharacters(pending_, charactersReadAhead)) {
            break;
        }
    }
    if (offset_ == 0 && pending_.size() <= count) {
        return std::exchange(pending_, {});
    }
    std::string text = pending_.substr(offset_, count);
    offset_ += text.size();
    return text;
}

}
