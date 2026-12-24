#pragma once

#include "NewType/RealForm.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace NewType::Internal {

// The pieces of the exact forms that the files behind RealForm.hpp share.

[[nodiscard]] const Rational& rationalOne();
[[nodiscard]] const RealForm& oneForm();
[[nodiscard]] Rational half();
// Throws std::length_error: these exponents belong to powers that are written out.
[[nodiscard]] Integer greatestCommonDivisorOf(const Integer& left, const Integer& right);
[[nodiscard]] Integer leastCommonMultipleOf(const Integer& left, const Integer& right);

// The atom that already exists with these parts, or a new one.
[[nodiscard]] AtomPointer sharedAtom(AtomKind kind, FunctionKind function, Integer base, RealForm argument);
[[nodiscard]] AtomPointer radicalAtom(Integer base);
[[nodiscard]] AtomPointer logarithmAtom(Integer base);
[[nodiscard]] AtomPointer functionAtom(FunctionKind function, RealForm argument);
[[nodiscard]] AtomPointer compoundAtom(RealForm sum);
[[nodiscard]] const AtomPointer& eulerAtom();

struct AtomOrder {
    bool operator()(const AtomPointer& left, const AtomPointer& right) const { return compareAtoms(*left, *right) < 0; }
};
struct MonomialOrder {
    bool operator()(const Monomial& left, const Monomial& right) const { return compareMonomials(left, right) < 0; }
};

[[nodiscard]] inline bool isFunction(const Atom& atom, FunctionKind function) noexcept { return atom.kind == AtomKind::Function && atom.function == function; }
// The numbers above zero, whose every rational power is a real number.
[[nodiscard]] inline bool takesAnyPower(const Atom& atom) noexcept { return atom.kind != AtomKind::Function || atom.function == FunctionKind::Exponential; }
// A term q ln(x): the logarithm of an integer or of a form, times a rational.
[[nodiscard]] bool isMultipleOfLogarithm(const Term& term);
// A term of the argument of exp() that becomes a factor beside it: a rational, or a multiple q ln(x) of a logarithm,
// unless x^q is a rational too long to be written.
[[nodiscard]] bool leavesExponentials(const Term& term);
// The atom when the form is that atom alone, null otherwise.
[[nodiscard]] AtomPointer onlyAtomOf(const RealForm& form);
// The rational q when the angle is q pi.
[[nodiscard]] std::optional<Rational> turnsOfPi(const RealForm& angle);
[[nodiscard]] bool startsNegative(const RealForm& form);
// The sign of the number when its writing tells it, 0 otherwise.
[[nodiscard]] int signToldByAtoms(const RealForm& form);
[[nodiscard]] bool isAlgebraic(const RealForm& form);
// The digits of the longest rational that the form holds, at any depth, before or after the point.
[[nodiscard]] std::int64_t constantDigitsOf(const RealForm& form) noexcept;

// One term whose factors already follow the rules of the form.
[[nodiscard]] RealForm termForm(Rational coefficient, std::vector<Factor> factors);
[[nodiscard]] RealForm atomForm(AtomPointer atom);
[[nodiscard]] RealForm scaled(const RealForm& form, const Rational& scale);
[[nodiscard]] RealForm rationalPower(const Rational& value, const Rational& exponent);
// About the number of terms of sum^exponent written out.
[[nodiscard]] double termCountOfPower(const RealForm& sum, const Integer& exponent);

// The power of each atom that every term holds or that some term divides by: its least exponent, an atom missing
// from a term counting for zero. With everyAtom false, only the atoms that are above zero.
[[nodiscard]] std::vector<Factor> sharedFactorsOf(const RealForm& form, bool everyAtom);
[[nodiscard]] RealForm multipliedByFactors(const RealForm& form, const std::vector<Factor>& factors);

// sum = content * product of the shared factors * primitive: the primitive sum has coprime integers and no power
// of an atom left that all its terms hold or that one of them divides by, so that 1/(pi + pi^2), 1/(pi (1 + pi))
// and (1/pi)/(1 + pi) are the same form.
struct FactoredSum {
    Rational content;
    std::vector<Factor> shared;
    RealForm primitive;
};
[[nodiscard]] FactoredSum factoredSum(const RealForm& sum, bool everyAtom);

struct CosineAndSine {
    RealForm cosine;
    RealForm sine;
};
// Written without the multiples of pi and the whole multiples of arctangents and arcsines that the angle holds.
[[nodiscard]] CosineAndSine cosineAndSineOf(const RealForm& angle);

}
