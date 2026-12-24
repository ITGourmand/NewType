#pragma once

#include <utility>

namespace NewType::Internal {

// A static object of the library, made at the first need and never destroyed: the numbers that other static objects
// hold, and the threads that still compute while the program ends, go on working.
template <class Type>
class Immortal {
public:
    explicit Immortal(Type value)
        : object(new Type(std::move(value)))
    {
    }

    [[nodiscard]] const Type& operator*() const noexcept { return *object; }

private:
    const Type* const object;
};

}
