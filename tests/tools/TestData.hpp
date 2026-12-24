#pragma once

#include "Testing.hpp"

#include <format>
#include <fstream>
#include <source_location>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace Testing {

// The fields of every line of tests/data/<fileName> but blank lines and # comments, read from the project root,
// where the test runner is started.
struct DataLine {
    int lineNumber;
    std::string text;
    std::vector<std::string> fields;
};

inline std::vector<DataLine> readTestData(std::string_view fileName, std::source_location location = std::source_location::current())
{
    const std::string path = std::format("tests/data/{}", fileName);
    std::ifstream input(path);
    if (!input) {
        fail(std::format("{} not found: run the tests from the project root", path), location);
    }
    std::vector<DataLine> lines;
    int lineNumber = 0;
    for (std::string text; std::getline(input, text);) {
        ++lineNumber;
        if (text.empty() || text.front() == '#') {
            continue;
        }
        DataLine line{lineNumber, text, {}};
        std::istringstream words(text);
        for (std::string field; words >> field;) {
            line.fields.push_back(std::move(field));
        }
        lines.push_back(std::move(line));
    }
    return lines;
}

class MismatchReport {
public:
    static constexpr std::size_t reportedMismatches = 10;

    void record(const DataLine& line, std::string_view actual, std::string_view expected)
    {
        if (++mismatchCount_ <= reportedMismatches) {
            report_ += std::format("\n  line {}: {}\n    got:      {}\n    expected: {}", line.lineNumber, clipped(line.text), clipped(actual), clipped(expected));
        }
    }

    void expectNone(std::source_location location = std::source_location::current()) const
    {
        if (mismatchCount_ != 0) {
            fail(std::format("{} lines differ from the reference{}", mismatchCount_, report_), location);
        }
    }

private:
    std::size_t mismatchCount_ = 0;
    std::string report_;

    static std::string clipped(std::string_view text)
    {
        constexpr std::size_t longestShown = 120;
        return text.size() <= longestShown ? std::string(text) : std::format("{}... ({} characters)", text.substr(0, longestShown), text.size());
    }
};

}
