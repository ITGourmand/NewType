#include "NewType/Immortal.hpp"
#include "NewType/IntegerFactorization.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/RealForm.hpp"
#include "NewType/RealFormParts.hpp"
#include "NewType/RealSettings.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace NewType::Internal {

namespace {

// The sum of the logarithms of the prime factors: ln(n / d) for a positive rational.
RealForm logarithmOfRational(const Rational& value)
{
    RealForm sum;
    for (const IntegerFactor& factor : factorsOf(value.numerator())) {
        sum = add(sum, scaled(atomForm(logarithmAtom(factor.base)), Rational(Integer(factor.exponent))));
    }
    for (const IntegerFactor& factor : factorsOf(value.denominator())) {
        sum = subtract(sum, scaled(atomForm(logarithmAtom(factor.base)), Rational(Integer(factor.exponent))));
    }
    return sum;
}

}

AtomPointer onlyAtomOf(const RealForm& form)
{
    if (form.terms().size() != 1 || !(form.terms().front().coefficient == rationalOne())) {
        return nullptr;
    }
    const std::vector<Factor>& factors = form.terms().front().monomial.factors;
    return factors.size() == 1 && factors.front().exponent == rationalOne() ? factors.front().atom : nullptr;
}

std::optional<Rational> turnsOfPi(const RealForm& angle)
{
    if (angle.terms().size() != 1) {
        return std::nullopt;
    }
    const Term& term = angle.terms().front();
    if (term.monomial.factors.size() != 1 || term.monomial.factors.front().atom->kind != AtomKind::Pi || !(term.monomial.factors.front().exponent == rationalOne())) {
        return std::nullopt;
    }
    return term.coefficient;
}

namespace {

RealForm squareRootOfInteger(std::int64_t value) { return rationalPower(Rational(value), half()); }

// sin(q pi) for 0 <= q <= 1/2: the angles whose sine is written with square roots, an atom for the others.
RealForm sineOfFirstQuadrantTurns(const Rational& turns)
{
    const auto is = [&](std::int64_t numerator, std::int64_t denominator) { return turns == Rational(Integer(numerator), Integer(denominator)); };
    const Rational quarter(Integer(1), Integer(4));
    if (turns.isZero()) {
        return {};
    }
    if (is(1, 2)) {
        return oneForm();
    }
    if (is(1, 6)) {
        return RealForm(half());
    }
    if (is(1, 4)) {
        return scaled(squareRootOfInteger(2), half());
    }
    if (is(1, 3)) {
        return scaled(squareRootOfInteger(3), half());
    }
    if (is(1, 12)) {
        return scaled(subtract(squareRootOfInteger(6), squareRootOfInteger(2)), quarter);
    }
    if (is(5, 12)) {
        return scaled(add(squareRootOfInteger(6), squareRootOfInteger(2)), quarter);
    }
    if (is(1, 10)) {
        return scaled(subtract(squareRootOfInteger(5), oneForm()), quarter);
    }
    if (is(3, 10)) {
        return scaled(add(squareRootOfInteger(5), oneForm()), quarter);
    }
    if (is(1, 5)) {
        return scaled(power(subtract(RealForm(Rational(10)), scaled(squareRootOfInteger(5), Rational(2))), half()), quarter);
    }
    if (is(2, 5)) {
        return scaled(power(add(RealForm(Rational(10)), scaled(squareRootOfInteger(5), Rational(2))), half()), quarter);
    }
    // The other angles keep a sine up to pi / 4 and a cosine beyond: sin(q pi)^2 + cos(q pi)^2 is 1 for them too.
    if (turns > quarter) {
        return atomForm(functionAtom(FunctionKind::Cosine, scaled(piForm(), half() - turns)));
    }
    return atomForm(functionAtom(FunctionKind::Sine, scaled(piForm(), turns)));
}

RealForm sineOfTurns(const Rational& turns)
{
    // sin((q + 2) pi) = sin(q pi), sin((q + 1) pi) = -sin(q pi), sin((1 - q) pi) = sin(q pi).
    Rational reduced = turns - Math::floor(turns / 2) * 2;
    bool negative = false;
    if (reduced >= rationalOne()) {
        reduced -= rationalOne();
        negative = true;
    }
    if (reduced > half()) {
        reduced = rationalOne() - reduced;
    }
    const RealForm sine = sineOfFirstQuadrantTurns(reduced);
    return negative ? negated(sine) : sine;
}

RealForm cosineOfTurns(const Rational& turns) { return sineOfTurns(half() - turns); }

// sin and cos of an angle that is not zero and has no multiple of pi: sin(-x) = -sin(x), cos(-x) = cos(x).
CosineAndSine cosineAndSineAtoms(const RealForm& angle)
{
    const bool negative = startsNegative(angle);
    const RealForm positiveAngle = negative ? negated(angle) : angle;
    const RealForm sine = atomForm(functionAtom(FunctionKind::Sine, positiveAngle));
    return {atomForm(functionAtom(FunctionKind::Cosine, positiveAngle)), negative ? negated(sine) : sine};
}

// cos and sin of a + b.
CosineAndSine ofSum(const CosineAndSine& a, const CosineAndSine& b)
{
    return {subtract(multiply(a.cosine, b.cosine), multiply(a.sine, b.sine)), add(multiply(a.sine, b.cosine), multiply(a.cosine, b.sine))};
}

CosineAndSine ofMultiple(CosineAndSine square, std::uint64_t multiple)
{
    CosineAndSine result{oneForm(), {}};
    for (; multiple != 0; multiple >>= 1) {
        if ((multiple & 1) != 0) {
            result = ofSum(result, square);
        }
        if (multiple > 1) {
            square = ofSum(square, square);
        }
    }
    return result;
}

// cos and sin of n atan(x) or n asin(x) for an integer n that keeps them short.
std::optional<CosineAndSine> ofInverseFunction(const Term& term)
{
    const std::vector<Factor>& factors = term.monomial.factors;
    if (factors.size() != 1 || !(factors.front().exponent == rationalOne()) || !term.coefficient.isInteger()) {
        return std::nullopt;
    }
    const Atom& atom = *factors.front().atom;
    const Integer mostMultiples(atom.argument.isRational() ? 64 : (atom.argument.terms().size() == 1 ? 4 : 2));
    if (Math::abs(term.coefficient.numerator()) > mostMultiples) {
        return std::nullopt;
    }
    CosineAndSine single;
    if (isFunction(atom, FunctionKind::Arctangent)) {
        // cos(atan(x)) = 1 / sqrt(1 + x^2), sin(atan(x)) = x / sqrt(1 + x^2).
        single.cosine = power(add(oneForm(), multiply(atom.argument, atom.argument)), -half());
        single.sine = multiply(atom.argument, single.cosine);
    } else if (isFunction(atom, FunctionKind::Arcsine)) {
        single.cosine = power(subtract(oneForm(), multiply(atom.argument, atom.argument)), half());
        single.sine = atom.argument;
    } else {
        return std::nullopt;
    }
    CosineAndSine result = ofMultiple(std::move(single), Math::abs(term.coefficient.numerator()).toUint64());
    if (term.coefficient.isNegative()) {
        result.sine = negated(result.sine);
    }
    return result;
}

// The integer nearest to angle / unit.
Rational nearestMultiple(const RealForm& angle, const RealForm& unit)
{
    return Rational(Integer::fromInternalValue(roundedValue(divide(angle, unit), Precision::decimalPlaces(0), decisionDigits())));
}

RealForm absoluteValueOf(const RealForm& form) { return signOf(form, decisionDigits()) < 0 ? negated(form) : form; }

// The angle between -pi/2 and pi/2 whose sine the form is, when it is written sin(a) or cos(a).
std::optional<RealForm> angleWithSine(const RealForm& form)
{
    const AtomPointer atom = onlyAtomOf(form);
    if (atom == nullptr || (!isFunction(*atom, FunctionKind::Sine) && !isFunction(*atom, FunctionKind::Cosine))) {
        return std::nullopt;
    }
    if (atom->function == FunctionKind::Sine) {
        // sin(a - k pi) = (-1)^k sin(a).
        const Rational multiple = nearestMultiple(atom->argument, piForm());
        const RealForm reduced = subtract(atom->argument, scaled(piForm(), multiple));
        return (multiple.numerator() % Integer(2)).isZero() ? reduced : negated(reduced);
    }
    // cos(a) = sin(pi/2 - |a - 2 k pi|).
    const RealForm fullTurn = scaled(piForm(), Rational(2));
    const RealForm reduced = subtract(atom->argument, scaled(fullTurn, nearestMultiple(atom->argument, fullTurn)));
    return subtract(scaled(piForm(), half()), absoluteValueOf(reduced));
}

// The angle between -pi/2 and pi/2 whose tangent the form is, when it is written sin(a) / cos(a) or cos(a) / sin(a).
std::optional<RealForm> angleWithTangent(const RealForm& form)
{
    if (form.terms().size() != 1 || !(form.terms().front().coefficient == rationalOne()) || form.terms().front().monomial.factors.size() != 2) {
        return std::nullopt;
    }
    const Factor& sine = form.terms().front().monomial.factors.front();
    const Factor& cosine = form.terms().front().monomial.factors.back();
    if (!isFunction(*sine.atom, FunctionKind::Sine) || !isFunction(*cosine.atom, FunctionKind::Cosine) || !sameForm(sine.atom->argument, cosine.atom->argument)) {
        return std::nullopt;
    }
    RealForm angle = sine.atom->argument;
    if (sine.exponent == Rational(-1) && cosine.exponent == rationalOne()) {
        angle = subtract(scaled(piForm(), half()), angle);
    } else if (!(sine.exponent == rationalOne()) || !(cosine.exponent == Rational(-1))) {
        return std::nullopt;
    }
    return subtract(angle, scaled(piForm(), nearestMultiple(angle, piForm())));
}

}

bool startsNegative(const RealForm& form) { return !form.isZero() && form.terms().front().coefficient.isNegative(); }

RealForm exponentialOf(const RealForm& argument)
{
    if (argument.isZero()) {
        return oneForm();
    }
    // exp(q + sum of r ln(x) + rest) = e^q * product of x^r * exp(rest).
    RealForm result = oneForm();
    std::vector<Term> rest;
    for (const Term& term : argument.terms()) {
        if (term.monomial.isOne()) {
            result = multiply(result, termForm(rationalOne(), {Factor{eulerAtom(), term.coefficient}}));
        } else if (leavesExponentials(term)) {
            const Atom& logarithm = *term.monomial.factors.front().atom;
            result = multiply(result, logarithm.kind == AtomKind::Logarithm ? rationalPower(Rational(logarithm.base), term.coefficient) : power(logarithm.argument, term.coefficient));
        } else {
            rest.push_back(term);
        }
    }
    if (rest.empty()) {
        return result;
    }
    const AtomPointer exponential = functionAtom(FunctionKind::Exponential, RealForm::fromSortedTerms(std::move(rest)));
    return multiply(result, atomForm(exponential));
}

RealForm logarithmOf(const RealForm& argument)
{
    if (signOf(argument, decisionDigits()) <= 0) {
        throw std::domain_error("NewType: logarithm of a number that is not positive");
    }
    if (argument.isRational()) {
        return logarithmOfRational(argument.rational());
    }
    if (const RealForm::WrittenOutPower* const origin = argument.writtenOutPower()) {
        // ln(c sum^n) = ln|c| + n ln|sum|.
        const RealForm sum = signOf(origin->sum, decisionDigits()) < 0 ? negated(origin->sum) : origin->sum;
        return add(logarithmOfRational(Math::abs(origin->scale)), scaled(logarithmOf(sum), Rational(origin->exponent)));
    }
    // ln(c * product of a^r * sum) = ln(c) + sum of r ln(a) + ln(sum), for the factors a that are above zero.
    const FactoredSum factored = factoredSum(argument, false);
    RealForm sum = logarithmOfRational(factored.content);
    for (const Factor& factor : factored.shared) {
        const Atom& atom = *factor.atom;
        RealForm logarithm;
        if (atom.kind == AtomKind::Radical) {
            logarithm = logarithmOfRational(Rational(atom.base));
        } else if (atom.kind == AtomKind::Euler) {
            logarithm = oneForm();
        } else if (atom.kind == AtomKind::Compound) {
            logarithm = atomForm(functionAtom(FunctionKind::Logarithm, atom.argument));
        } else if (atom.kind == AtomKind::Function) {
            logarithm = atom.argument;
        } else {
            logarithm = atomForm(functionAtom(FunctionKind::Logarithm, atomForm(factor.atom)));
        }
        sum = add(sum, scaled(logarithm, factor.exponent));
    }
    if (factored.primitive.isRational()) {
        // 1, or -1 next to a content that carried the sign away.
        return sum;
    }
    return add(sum, atomForm(functionAtom(FunctionKind::Logarithm, factored.primitive)));
}

CosineAndSine cosineAndSineOf(const RealForm& angle)
{
    CosineAndSine result{oneForm(), {}};
    std::vector<Term> rest;
    for (const Term& term : angle.terms()) {
        if (const std::optional<Rational> turns = turnsOfPi(RealForm(term))) {
            result = ofSum(result, {cosineOfTurns(*turns), sineOfTurns(*turns)});
        } else if (const std::optional<CosineAndSine> known = ofInverseFunction(term)) {
            result = ofSum(result, *known);
        } else {
            rest.push_back(term);
        }
    }
    return rest.empty() ? result : ofSum(result, cosineAndSineAtoms(RealForm::fromSortedTerms(std::move(rest))));
}

RealForm sineOf(const RealForm& angle) { return cosineAndSineOf(angle).sine; }
RealForm cosineOf(const RealForm& angle) { return cosineAndSineOf(angle).cosine; }

RealForm tangentOf(const RealForm& angle)
{
    const auto [cosine, sine] = cosineAndSineOf(angle);
    if (signOf(cosine, decisionDigits()) == 0) {
        throw std::domain_error("NewType: the tangent is not defined at this angle");
    }
    return divide(sine, cosine);
}

RealForm arctangentOf(const RealForm& argument)
{
    if (argument.isZero()) {
        return {};
    }
    if (startsNegative(argument)) {
        return negated(arctangentOf(negated(argument)));
    }
    static const Immortal knownAngles([] {
        const RealForm rootOfThree = squareRootOfInteger(3);
        return std::vector<std::pair<RealForm, Rational>>{
            {oneForm(), Rational(Integer(1), Integer(4))},
            {rootOfThree, Rational(Integer(1), Integer(3))},
            {scaled(rootOfThree, Rational(Integer(1), Integer(3))), Rational(Integer(1), Integer(6))},
            {subtract(RealForm(Rational(2)), rootOfThree), Rational(Integer(1), Integer(12))},
            {add(RealForm(Rational(2)), rootOfThree), Rational(Integer(5), Integer(12))},
        };
    }());
    for (const auto& [tangent, turns] : *knownAngles) {
        if (sameForm(argument, tangent)) {
            return scaled(piForm(), turns);
        }
    }
    if (std::optional<RealForm> angle = angleWithTangent(argument)) {
        return std::move(*angle);
    }
    return atomForm(functionAtom(FunctionKind::Arctangent, argument));
}

RealForm arcsineOf(const RealForm& argument)
{
    if (argument.isZero()) {
        return {};
    }
    if (startsNegative(argument)) {
        return negated(arcsineOf(negated(argument)));
    }
    const int room = signOf(subtract(oneForm(), argument), decisionDigits());
    if (room < 0 || signOf(add(oneForm(), argument), decisionDigits()) < 0) {
        throw std::domain_error("NewType: asin() and acos() take a number between -1 and 1");
    }
    // The sines of the multiples of pi / 12 and of pi / 10.
    static const Immortal knownSines([] {
        std::vector<std::pair<RealForm, Rational>> sines;
        for (const auto& [numerator, denominator] : std::initializer_list<std::pair<int, int>>{{1, 2}, {1, 6}, {1, 4}, {1, 3}, {1, 12}, {5, 12}, {1, 10}, {3, 10}, {1, 5}, {2, 5}}) {
            const Rational turns{Integer(numerator), Integer(denominator)};
            sines.emplace_back(sineOfFirstQuadrantTurns(turns), turns);
        }
        return sines;
    }());
    for (const auto& [sine, turns] : *knownSines) {
        if (sameForm(argument, sine)) {
            return scaled(piForm(), turns);
        }
    }
    if (std::optional<RealForm> angle = angleWithSine(argument)) {
        return std::move(*angle);
    }
    return atomForm(functionAtom(FunctionKind::Arcsine, argument));
}

RealForm arccosineOf(const RealForm& argument)
{
    return subtract(scaled(piForm(), half()), arcsineOf(argument));
}

}
