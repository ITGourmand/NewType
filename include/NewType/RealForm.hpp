#pragma once

#include "NewType/Ball.hpp"
#include "NewType/Rational.hpp"
#include "NewType/Rounding.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace NewType::Internal {

class Atom;
using AtomPointer = std::shared_ptr<const Atom>;

// An atom raised to a rational power that is not zero.
struct Factor {
    AtomPointer atom;
    Rational exponent;
};

// A product of factors on distinct atoms, in the order of the atoms. Empty: 1.
struct Monomial {
    std::vector<Factor> factors;

    [[nodiscard]] bool isOne() const noexcept { return factors.empty(); }
};

struct Term {
    Rational coefficient; // not zero
    Monomial monomial;
};

// The exact form of a real number: a sum of rationals times monomials, on distinct monomials in their order. No
// term: zero. One term without atoms: a rational. Two numbers with the same form are equal; two numbers with
// different forms are compared through their digits, then by a proof.
//
// The atoms are numbers that arithmetic does not reduce: roots of primes, pi, e, logarithms of primes, values of
// functions, and sums that are raised to a power or divided by. The rules applied when forms are combined:
//   radicals: p^(a/b) keeps 0 < a/b < 1, the rest goes to the coefficient, so that sqrt(2) sqrt(2) = 2 and
//   sqrt(8) = 2 sqrt(2); exponentials: exp(a) exp(b) = exp(a + b), exp(q) = e^q, exp(q ln(p)) = p^q,
//   exp(ln(x)) = x and ln(exp(x)) = x; trigonometry: exact values at the multiples of pi/12 and pi/10,
//   cos(x)^2 = 1 - sin(x)^2; a sum raised to a small power is expanded; a sum of square roots is divided by
//   through its conjugates.
class RealForm {
public:
    // The sum whose power was written out to give this form, up to a scale: 1 / (1 + pi)^3 is then the power -3 of
    // 1 + pi, and the square root of 4 (1 + pi)^2 is 2 (1 + pi).
    struct WrittenOutPower;

    RealForm() = default;
    explicit RealForm(const Rational& value);
    explicit RealForm(Term term);

    [[nodiscard]] const std::vector<Term>& terms() const noexcept { return terms_; }
    [[nodiscard]] bool isZero() const noexcept { return terms_.empty(); }
    [[nodiscard]] bool isRational() const noexcept { return terms_.empty() || (terms_.size() == 1 && terms_.front().monomial.isOne()); }
    // Precondition: isRational().
    [[nodiscard]] Rational rational() const { return terms_.empty() ? Rational() : terms_.front().coefficient; }

    // Sorted terms on distinct monomials, coefficients that are not zero.
    [[nodiscard]] static RealForm fromSortedTerms(std::vector<Term> terms);

    // Null for most forms. Only the terms count when two forms are compared.
    [[nodiscard]] const WrittenOutPower* writtenOutPower() const noexcept { return writtenOutPower_.get(); }
    // The same form, known to be scale * sum^exponent.
    [[nodiscard]] RealForm asWrittenOutPower(Rational scale, const RealForm& sum, Integer exponent) const;

private:
    std::vector<Term> terms_;
    std::shared_ptr<const WrittenOutPower> writtenOutPower_;
};

struct RealForm::WrittenOutPower {
    Rational scale; // not zero
    RealForm sum;
    Integer exponent; // at least 2
};

enum class AtomKind : std::uint8_t {
    Radical, // an integer >= 2 under a root: a prime whenever it could be factored
    Pi,
    Euler,
    Logarithm, // ln of an integer >= 2
    Function,
    Compound, // a positive sum used as the base of a power
};

enum class FunctionKind : std::uint8_t {
    Sine,
    Cosine,
    Arctangent,
    Arcsine,
    Exponential,
    Logarithm,
};

// Functions and powers of sums inside one another: the computations follow them down the stack, which has to hold
// them all on the smallest stacks that threads have.
inline constexpr std::size_t deepestNesting = 250;

// There is one object for each atom of the program, however many forms hold it: its digits are computed once.
class Atom {
public:
    Atom(AtomKind kind, FunctionKind function, Integer base, RealForm argument);

    const AtomKind kind;
    const FunctionKind function; // Function
    const Integer base; // Radical, Logarithm
    const RealForm argument; // Function: its argument; Compound: the sum
    const std::size_t hash;
    const std::size_t depth; // 1 for sin(1), 2 for exp(sin(1))
    const bool isAlgebraic; // made of roots and of the sines of the rational multiples of pi
    const int toldSign; // the sign of the number when its writing tells it, 0 otherwise
    const std::int64_t constantDigits; // those of the longest rational inside: 5 for sin(12345), 100 for exp(10^-100)

    // The most precise value computed so far.
    mutable std::mutex mutex;
    mutable std::int64_t cachedDigits = 0;
    mutable Ball cached;
};

// The order of the forms and of their parts, which has nothing to do with the order of the numbers.
[[nodiscard]] int compareAtoms(const Atom& left, const Atom& right);
[[nodiscard]] int compareMonomials(const Monomial& left, const Monomial& right);
[[nodiscard]] int compareForms(const RealForm& left, const RealForm& right);
[[nodiscard]] inline bool sameForm(const RealForm& left, const RealForm& right) { return compareForms(left, right) == 0; }

[[nodiscard]] RealForm piForm();
[[nodiscard]] RealForm eulerForm();

[[nodiscard]] RealForm negated(const RealForm& form);
[[nodiscard]] RealForm add(const RealForm& left, const RealForm& right);
[[nodiscard]] RealForm subtract(const RealForm& left, const RealForm& right);
[[nodiscard]] RealForm multiply(const RealForm& left, const RealForm& right);
// Throws DivisionByZero for a zero divisor.
[[nodiscard]] RealForm inverse(const RealForm& form);
[[nodiscard]] RealForm divide(const RealForm& dividend, const RealForm& divisor);
// Throws std::domain_error for zero to a negative power and for a negative number to a power that is not an integer.
[[nodiscard]] RealForm power(const RealForm& base, const Rational& exponent);
// base^exponent for any exponent: exp(exponent ln(base)) when the exponent is not rational.
[[nodiscard]] RealForm power(const RealForm& base, const RealForm& exponent);
// The real root of an odd degree of a negative number is negative.
[[nodiscard]] RealForm root(const RealForm& radicand, std::uint64_t degree);

[[nodiscard]] RealForm exponentialOf(const RealForm& argument);
[[nodiscard]] RealForm logarithmOf(const RealForm& argument);
[[nodiscard]] RealForm sineOf(const RealForm& angle);
[[nodiscard]] RealForm cosineOf(const RealForm& angle);
[[nodiscard]] RealForm tangentOf(const RealForm& angle);
[[nodiscard]] RealForm arctangentOf(const RealForm& argument);
[[nodiscard]] RealForm arcsineOf(const RealForm& argument);
[[nodiscard]] RealForm arccosineOf(const RealForm& argument);

// A ball that holds the number, computed with about `digits` significant digits. Throws InsufficientPrecision when
// a division inside the form needs more of them.
[[nodiscard]] Ball evaluate(const RealForm& form, std::int64_t digits);
// True only when an exact computation proves that the number is zero.
[[nodiscard]] bool isProvenZero(const RealForm& form);
// The rational that the number is, when its first digits suggest one and a proof confirms it.
[[nodiscard]] std::optional<Rational> provenRationalOf(const RealForm& form);
// -1, 0 or 1. Throws Undecidable when neither decisionDigits digits nor a proof tell the number from zero.
[[nodiscard]] int signOf(const RealForm& form, std::int64_t decisionDigits);
// The exact value rounded once. Throws Undecidable when the value sits on a rounding boundary as far as
// decisionDigits digits can tell, and no proof says that it does.
[[nodiscard]] Value roundedValue(const RealForm& form, const Precision& precision, std::int64_t decisionDigits);

// An expression that the calculator reads back into the same number: "2*sqrt(2)", "pi/6", "1/2 + sqrt(3)/2". Throws
// std::length_error for a text longer than maximumLength: a form that holds a function twice in each of its levels
// doubles at each one.
[[nodiscard]] std::string describe(const RealForm& form, std::size_t maximumLength);

}
