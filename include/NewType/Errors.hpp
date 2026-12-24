#pragma once

#include <stdexcept>
#include <string>

namespace NewType {

// A division by zero, a fraction whose denominator is zero, or zero raised to a negative power.
class DivisionByZero : public std::domain_error {
public:
    explicit DivisionByZero(const std::string& message)
        : std::domain_error(message)
    {
    }
};

// Thrown when a question about a real number is not settled by the digits that were allowed for it: whether it is
// zero, which of two numbers is the larger, which way it rounds. The numbers agree to that many digits, and
// nothing says that they are equal.
class Undecidable : public std::runtime_error {
public:
    explicit Undecidable(const std::string& message)
        : std::runtime_error(message)
    {
    }
};

}
