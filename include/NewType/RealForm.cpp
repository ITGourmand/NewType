#include "NewType/RealForm.hpp"

#include "NewType/Errors.hpp"
#include "NewType/Immortal.hpp"
#include "NewType/IntegerFactorization.hpp"
#include "NewType/IntegerRoots.hpp"
#include "NewType/Magnitude.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/RealFormParts.hpp"
#include "NewType/RealSettings.hpp"
#include "NewType/ValueArithmetic.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <stdexcept>
#include <utility>

namespace NewType::Internal {

namespace {

// A power of a sum is written out when it has at most this many terms.
constexpr std::size_t mostTermsOfAnExpansion = 2000;
// A product of two sums with more pairs of terms than this is refused.
constexpr std::size_t mostPairsOfAProduct = 4'000'000;
// A sum of square roots is divided by through its conjugates up to this many distinct roots.
constexpr std::size_t mostRadicalsOfAConjugateInverse = 6;

}

const Rational& rationalOne()
{
    static const Immortal one{Rational(1)};
    return *one;
}

const RealForm& oneForm()
{
    static const Immortal one{RealForm(rationalOne())};
    return *one;
}

Rational half() { return Rational(Integer(1), Integer(2)); }

Integer greatestCommonDivisorOf(const Integer& left, const Integer& right)
{
    return Integer::fromInternalValue(Value(false, greatestCommonDivisor(left.internalValue().magnitude(), right.internalValue().magnitude())));
}

Integer leastCommonMultipleOf(const Integer& left, const Integer& right) { return left / greatestCommonDivisorOf(left, right) * right; }

AtomPointer radicalAtom(Integer base) { return sharedAtom(AtomKind::Radical, FunctionKind::Sine, std::move(base), {}); }
AtomPointer logarithmAtom(Integer base) { return sharedAtom(AtomKind::Logarithm, FunctionKind::Sine, std::move(base), {}); }
AtomPointer functionAtom(FunctionKind function, RealForm argument) { return sharedAtom(AtomKind::Function, function, {}, std::move(argument)); }
AtomPointer compoundAtom(RealForm sum) { return sharedAtom(AtomKind::Compound, FunctionKind::Sine, {}, std::move(sum)); }

const AtomPointer& piAtom()
{
    static const Immortal atom{sharedAtom(AtomKind::Pi, FunctionKind::Sine, {}, {})};
    return *atom;
}

const AtomPointer& eulerAtom()
{
    static const Immortal atom{sharedAtom(AtomKind::Euler, FunctionKind::Sine, {}, {})};
    return *atom;
}

RealForm termForm(Rational coefficient, std::vector<Factor> factors)
{
    return RealForm(Term{std::move(coefficient), Monomial{std::move(factors)}});
}

RealForm atomForm(AtomPointer atom) { return termForm(rationalOne(), {Factor{std::move(atom), rationalOne()}}); }

RealForm scaled(const RealForm& form, const Rational& scale)
{
    if (scale.isZero()) {
        return {};
    }
    std::vector<Term> terms = form.terms();
    for (Term& term : terms) {
        term.coefficient *= scale;
    }
    const RealForm result = RealForm::fromSortedTerms(std::move(terms));
    const RealForm::WrittenOutPower* const origin = form.writtenOutPower();
    return origin != nullptr ? result.asWrittenOutPower(origin->scale * scale, origin->sum, origin->exponent) : result;
}

bool isMultipleOfLogarithm(const Term& term)
{
    const std::vector<Factor>& factors = term.monomial.factors;
    return factors.size() == 1 && factors.front().exponent == rationalOne()
        && (factors.front().atom->kind == AtomKind::Logarithm || isFunction(*factors.front().atom, FunctionKind::Logarithm));
}

bool leavesExponentials(const Term& term)
{
    if (term.monomial.isOne()) {
        return true;
    }
    if (!isMultipleOfLogarithm(term)) {
        return false;
    }
    constexpr int mostDigits = 1'000'000;
    const Atom& logarithm = *term.monomial.factors.front().atom;
    return logarithm.kind != AtomKind::Logarithm || Math::abs(term.coefficient).rounded(RoundingMode::Ceiling) * (logarithm.base.leadingDigitExponent() + 1) <= mostDigits;
}

namespace {

// Terms in any order, summed on equal monomials.
class TermSum {
public:
    void add(const Term& term)
    {
        const auto [position, inserted] = terms_.try_emplace(term.monomial, term.coefficient);
        if (!inserted) {
            position->second += term.coefficient;
            if (position->second.isZero()) {
                terms_.erase(position);
            }
        }
    }
    void add(const RealForm& form)
    {
        for (const Term& term : form.terms()) {
            add(term);
        }
    }
    [[nodiscard]] RealForm finish()
    {
        std::vector<Term> terms;
        terms.reserve(terms_.size());
        for (auto& [monomial, coefficient] : terms_) {
            terms.push_back(Term{std::move(coefficient), monomial});
        }
        return RealForm::fromSortedTerms(std::move(terms));
    }

private:
    std::map<Monomial, Rational, MonomialOrder> terms_;
};

std::vector<Factor> mergedFactors(const std::vector<Factor>& left, const std::vector<Factor>& right)
{
    std::vector<Factor> merged;
    merged.reserve(left.size() + right.size());
    std::size_t leftIndex = 0;
    std::size_t rightIndex = 0;
    while (leftIndex < left.size() && rightIndex < right.size()) {
        const int order = compareAtoms(*left[leftIndex].atom, *right[rightIndex].atom);
        if (order < 0) {
            merged.push_back(left[leftIndex++]);
        } else if (order > 0) {
            merged.push_back(right[rightIndex++]);
        } else {
            Rational exponent = left[leftIndex].exponent + right[rightIndex].exponent;
            if (!exponent.isZero()) {
                merged.push_back(Factor{left[leftIndex].atom, std::move(exponent)});
            }
            ++leftIndex;
            ++rightIndex;
        }
    }
    merged.insert(merged.end(), left.begin() + static_cast<std::ptrdiff_t>(leftIndex), left.end());
    merged.insert(merged.end(), right.begin() + static_cast<std::ptrdiff_t>(rightIndex), right.end());
    return merged;
}

bool staysAnExponential(const RealForm& argument) { return !argument.isZero() && std::none_of(argument.terms().begin(), argument.terms().end(), leavesExponentials); }

// The number of terms of sum^exponent is small enough to write them out.
bool expansionIsSmall(const RealForm& sum, const Integer& exponent)
{
    if (sum.terms().size() <= 1) {
        return true;
    }
    if (exponent > Integer(static_cast<std::uint64_t>(mostTermsOfAnExpansion))) {
        // Sums of square roots stay in a field of bounded dimension, whatever the power.
        std::vector<const Atom*> radicals;
        for (const Term& term : sum.terms()) {
            for (const Factor& factor : term.monomial.factors) {
                if (factor.atom->kind != AtomKind::Radical || !(factor.exponent == half())) {
                    return false;
                }
                if (std::none_of(radicals.begin(), radicals.end(), [&](const Atom* seen) { return compareAtoms(*seen, *factor.atom) == 0; })) {
                    radicals.push_back(factor.atom.get());
                }
            }
        }
        return radicals.size() <= mostRadicalsOfAConjugateInverse && exponent < Integer(100'000);
    }
    return termCountOfPower(sum, exponent) <= static_cast<double>(mostTermsOfAnExpansion);
}

RealForm expandedPower(const RealForm& sum, std::uint64_t exponent)
{
    RealForm result = oneForm();
    RealForm square = sum;
    for (std::uint64_t remaining = exponent; remaining != 0;) {
        if ((remaining & 1) != 0) {
            result = multiply(result, square);
        }
        remaining >>= 1;
        if (remaining != 0) {
            square = multiply(square, square);
        }
    }
    return sum.terms().size() > 1 && exponent > 1 ? result.asWrittenOutPower(rationalOne(), sum, Integer(exponent)) : result;
}

// coefficient times the product of the factors, which are sorted and on distinct atoms: the rules of the form.
RealForm normalizedProduct(Rational coefficient, std::vector<Factor> factors)
{
    if (coefficient.isZero()) {
        return {};
    }
    std::vector<Factor> kept;
    kept.reserve(factors.size());
    RealForm expanded = oneForm();
    bool hasExpanded = false;
    RealForm exponentialArgument;
    std::optional<Factor> onlyExponential;
    std::size_t exponentialCount = 0;

    for (Factor& factor : factors) {
        const Atom& atom = *factor.atom;
        if (atom.kind == AtomKind::Radical) {
            const Integer whole = factor.exponent.rounded(RoundingMode::Floor);
            if (!whole.isZero()) {
                coefficient *= Math::power(Rational(atom.base), whole);
                factor.exponent -= Rational(whole);
            }
            if (!factor.exponent.isZero()) {
                kept.push_back(std::move(factor));
            }
        } else if (isFunction(atom, FunctionKind::Exponential)) {
            exponentialArgument = add(exponentialArgument, scaled(atom.argument, factor.exponent));
            ++exponentialCount;
            onlyExponential = factor;
        } else if (isFunction(atom, FunctionKind::Cosine) && factor.exponent >= Rational(2)) {
            // cos^2 = 1 - sin^2.
            const Integer degree = factor.exponent.numerator();
            const RealForm sine = atomForm(functionAtom(FunctionKind::Sine, atom.argument));
            expanded = multiply(expanded, power(subtract(oneForm(), multiply(sine, sine)), Rational(degree / Integer(2))));
            hasExpanded = true;
            if (!(degree % Integer(2)).isZero()) {
                kept.push_back(Factor{factor.atom, rationalOne()});
            }
        } else if (atom.kind == AtomKind::Compound && factor.exponent.isInteger() && factor.exponent >= rationalOne() && expansionIsSmall(atom.argument, factor.exponent.numerator())) {
            expanded = multiply(expanded, expandedPower(atom.argument, factor.exponent.numerator().toUint64()));
            hasExpanded = true;
        } else {
            kept.push_back(std::move(factor));
        }
    }
    if (exponentialCount == 1 && onlyExponential->exponent == rationalOne() && staysAnExponential(exponentialArgument)) {
        const auto position = std::lower_bound(kept.begin(), kept.end(), *onlyExponential, [](const Factor& left, const Factor& right) { return compareAtoms(*left.atom, *right.atom) < 0; });
        kept.insert(position, std::move(*onlyExponential));
    } else if (exponentialCount != 0 && !exponentialArgument.isZero()) {
        expanded = multiply(expanded, exponentialOf(exponentialArgument));
        hasExpanded = true;
    }
    RealForm result = termForm(std::move(coefficient), std::move(kept));
    return hasExpanded ? multiply(result, expanded) : result;
}

RealForm multiplyTerms(const Term& left, const Term& right)
{
    if (left.monomial.isOne() && right.monomial.isOne()) {
        return RealForm(left.coefficient * right.coefficient);
    }
    return normalizedProduct(left.coefficient * right.coefficient, mergedFactors(left.monomial.factors, right.monomial.factors));
}

// The ratio form / sum when the form is that sum times a rational.
std::optional<Rational> ratioIfProportional(const RealForm& form, const RealForm& sum)
{
    const std::vector<Term>& formTerms = form.terms();
    const std::vector<Term>& sumTerms = sum.terms();
    if (formTerms.size() != sumTerms.size() || formTerms.empty()) {
        return std::nullopt;
    }
    const Rational ratio = formTerms.front().coefficient / sumTerms.front().coefficient;
    for (std::size_t index = 0; index < formTerms.size(); ++index) {
        if (compareMonomials(formTerms[index].monomial, sumTerms[index].monomial) != 0 || !(formTerms[index].coefficient == sumTerms[index].coefficient * ratio)) {
            return std::nullopt;
        }
    }
    return ratio;
}

std::optional<RealForm> productOfFactoredSumWithItsOwnPower(const RealForm& sum, const Term& term);

// sum * term when the term holds a power of that very sum, up to the factors that its terms share: the powers
// add up, so that (pi + pi^2) / (1 + pi) is pi.
std::optional<RealForm> productWithItsOwnPower(const RealForm& sum, const Term& term)
{
    if (sum.terms().size() < 2) {
        return std::nullopt;
    }
    const RealForm::WrittenOutPower* const origin = sum.writtenOutPower();
    for (const Factor& factor : term.monomial.factors) {
        if (factor.atom->kind != AtomKind::Compound) {
            continue;
        }
        if (const std::optional<Rational> ratio = ratioIfProportional(sum, factor.atom->argument)) {
            const Term sumAsPower{*ratio, Monomial{{Factor{factor.atom, rationalOne()}}}};
            return multiplyTerms(sumAsPower, term);
        }
        if (origin != nullptr) {
            if (const std::optional<Rational> ratio = ratioIfProportional(origin->sum, factor.atom->argument)) {
                const Term sumAsPower{origin->scale * Math::power(*ratio, origin->exponent), Monomial{{Factor{factor.atom, Rational(origin->exponent)}}}};
                return multiplyTerms(sumAsPower, term);
            }
        }
    }
    return productOfFactoredSumWithItsOwnPower(sum, term);
}

RealForm multiplyByTerm(const RealForm& form, const Term& term);

// The rational r when every term of `part` times r is a term of the sum.
std::optional<Rational> ratioInside(const RealForm& sum, const RealForm& part)
{
    std::optional<Rational> ratio;
    auto candidate = sum.terms().begin();
    for (const Term& term : part.terms()) {
        while (candidate != sum.terms().end() && compareMonomials(candidate->monomial, term.monomial) < 0) {
            ++candidate;
        }
        if (candidate == sum.terms().end() || compareMonomials(candidate->monomial, term.monomial) != 0) {
            return std::nullopt;
        }
        const Rational ratioOfTerms = candidate->coefficient / term.coefficient;
        if (ratio && !(*ratio == ratioOfTerms)) {
            return std::nullopt;
        }
        ratio = ratioOfTerms;
    }
    return ratio;
}

// sum * term when the term divides by a sum whose terms are all in this one: (3 a + 3 b + c) / (a + b) is
// 3 + c / (a + b), so that log10(1000 pi) is 3 + log10(pi).
std::optional<RealForm> productOfASumHoldingItsDivisor(const RealForm& sum, const Term& term)
{
    for (const Factor& factor : term.monomial.factors) {
        if (factor.atom->kind != AtomKind::Compound || !factor.exponent.isNegative() || factor.atom->argument.terms().size() >= sum.terms().size()) {
            continue;
        }
        if (const std::optional<Rational> ratio = ratioInside(sum, factor.atom->argument)) {
            const RealForm rest = subtract(sum, scaled(factor.atom->argument, *ratio));
            const Term divisorAsPower{*ratio, Monomial{{Factor{factor.atom, rationalOne()}}}};
            return add(multiplyTerms(divisorAsPower, term), multiplyByTerm(rest, term));
        }
    }
    return std::nullopt;
}

RealForm multiplyByTerm(const RealForm& form, const Term& term)
{
    if (std::optional<RealForm> product = productWithItsOwnPower(form, term)) {
        return std::move(*product);
    }
    if (std::optional<RealForm> product = productOfASumHoldingItsDivisor(form, term)) {
        return std::move(*product);
    }
    if (form.terms().size() == 1) {
        return multiplyTerms(form.terms().front(), term);
    }
    TermSum sum;
    for (const Term& formTerm : form.terms()) {
        sum.add(multiplyTerms(formTerm, term));
    }
    return sum.finish();
}

bool hasCompound(const RealForm& form)
{
    for (const Term& term : form.terms()) {
        for (const Factor& factor : term.monomial.factors) {
            if (factor.atom->kind == AtomKind::Compound) {
                return true;
            }
        }
    }
    return false;
}

// The integers of a positive sum made coprime: sum = content * primitive.
struct Primitive {
    Rational content;
    RealForm sum;
};

Primitive primitiveOf(const RealForm& positiveSum)
{
    Integer numeratorDivisor;
    Integer denominatorMultiple(1);
    for (const Term& term : positiveSum.terms()) {
        numeratorDivisor = greatestCommonDivisorOf(numeratorDivisor, Math::abs(term.coefficient.numerator()));
        const Integer denominator = term.coefficient.denominator();
        denominatorMultiple = denominatorMultiple * denominator / greatestCommonDivisorOf(denominatorMultiple, denominator);
    }
    const Rational content(numeratorDivisor, denominatorMultiple);
    return {content, scaled(positiveSum, content.reciprocal())};
}

}

double termCountOfPower(const RealForm& sum, const Integer& exponent)
{
    // The number of monomials of degree n in t variables: C(n + t - 1, t - 1).
    constexpr double enough = 1e18;
    double count = 1;
    const double degree = exponent.toDouble();
    for (std::size_t index = 1; index < sum.terms().size() && count < enough; ++index) {
        count = count * (degree + static_cast<double>(index)) / static_cast<double>(index);
    }
    return count;
}

std::vector<Factor> sharedFactorsOf(const RealForm& form, bool everyAtom)
{
    struct Shared {
        Rational leastExponent;
        std::size_t termCount = 0;
    };
    std::map<AtomPointer, Shared, AtomOrder> seen;
    for (const Term& term : form.terms()) {
        for (const Factor& factor : term.monomial.factors) {
            if (!everyAtom && !takesAnyPower(*factor.atom)) {
                continue;
            }
            Shared& shared = seen[factor.atom];
            if (shared.termCount == 0 || factor.exponent < shared.leastExponent) {
                shared.leastExponent = factor.exponent;
            }
            ++shared.termCount;
        }
    }
    std::vector<Factor> factors;
    for (auto& [atom, shared] : seen) {
        if (shared.termCount != form.terms().size() && !shared.leastExponent.isNegative()) {
            continue;
        }
        factors.push_back(Factor{atom, std::move(shared.leastExponent)});
    }
    return factors;
}

RealForm multipliedByFactors(const RealForm& form, const std::vector<Factor>& factors)
{
    const Term multiplier{rationalOne(), Monomial{factors}};
    if (form.terms().size() == 1) {
        return multiplyTerms(form.terms().front(), multiplier);
    }
    TermSum sum;
    for (const Term& term : form.terms()) {
        sum.add(multiplyTerms(term, multiplier));
    }
    return sum.finish();
}

namespace {

std::vector<Factor> withExponentsTimes(std::vector<Factor> factors, const Rational& scale)
{
    for (Factor& factor : factors) {
        factor.exponent *= scale;
    }
    return factors;
}

}

FactoredSum factoredSum(const RealForm& sum, bool everyAtom)
{
    constexpr int mostRounds = 16;
    FactoredSum factored{rationalOne(), {}, sum};
    for (int round = 0; round < mostRounds; ++round) {
        const std::vector<Factor> shared = sharedFactorsOf(factored.primitive, everyAtom);
        if (shared.empty()) {
            break;
        }
        factored.primitive = multipliedByFactors(factored.primitive, withExponentsTimes(shared, Rational(-1)));
        factored.shared = mergedFactors(factored.shared, shared);
    }
    Primitive primitive = primitiveOf(factored.primitive);
    factored.content = std::move(primitive.content);
    factored.primitive = std::move(primitive.sum);
    return factored;
}

namespace {

std::optional<RealForm> productOfFactoredSumWithItsOwnPower(const RealForm& sum, const Term& term)
{
    const auto holdsCompound = [](const Factor& factor) { return factor.atom->kind == AtomKind::Compound; };
    if (std::none_of(term.monomial.factors.begin(), term.monomial.factors.end(), holdsCompound)) {
        return std::nullopt;
    }
    const FactoredSum factored = factoredSum(sum, true);
    if (factored.shared.empty()) {
        return std::nullopt;
    }
    for (const Factor& factor : term.monomial.factors) {
        if (factor.atom->kind != AtomKind::Compound) {
            continue;
        }
        if (const std::optional<Rational> ratio = ratioIfProportional(factored.primitive, factor.atom->argument)) {
            const Term sumAsPower{factored.content * *ratio, Monomial{mergedFactors(factored.shared, {Factor{factor.atom, rationalOne()}})}};
            return multiplyTerms(sumAsPower, term);
        }
    }
    return std::nullopt;
}

std::optional<RealForm> inverseBySquareRootConjugates(const RealForm& sum);

// form^exponent with the form kept as the base of the power. A negative form only has integer powers.
RealForm compoundPower(const RealForm& form, const Rational& exponent)
{
    const int sign = signOf(form, decisionDigits());
    if (const RealForm::WrittenOutPower* const origin = form.writtenOutPower(); origin != nullptr && (sign > 0 || (sign < 0 && exponent.isInteger()))) {
        // (c sum^n)^q = c^q sum^(n q), and |c|^q |sum|^(n q) for a form above zero.
        const bool byAbsoluteValues = !exponent.isInteger();
        const Rational scale = byAbsoluteValues ? Math::abs(origin->scale) : origin->scale;
        const RealForm sum = byAbsoluteValues && signOf(origin->sum, decisionDigits()) < 0 ? negated(origin->sum) : origin->sum;
        return multiply(rationalPower(scale, exponent), power(sum, exponent * Rational(origin->exponent)));
    }
    if (sign == 0) {
        if (exponent.isNegative()) {
            throw DivisionByZero("NewType: division by zero");
        }
        return {};
    }
    if (sign < 0 && !exponent.isInteger()) {
        throw std::domain_error("NewType: a negative number raised to a power that is not an integer");
    }
    // The factors shared by the terms leave the base; those that may be below zero only for an integer power.
    FactoredSum factored = factoredSum(form, exponent.isInteger());
    RealForm result = power(RealForm(factored.content), exponent);
    if (!factored.shared.empty()) {
        result = multiply(result, normalizedProduct(rationalOne(), withExponentsTimes(std::move(factored.shared), exponent)));
    }
    if (factored.primitive.isRational()) {
        return multiply(result, power(factored.primitive, exponent));
    }
    if (exponent.isInteger() && exponent.isNegative()) {
        if (const std::optional<RealForm> inverted = inverseBySquareRootConjugates(factored.primitive)) {
            return multiply(result, power(*inverted, -exponent));
        }
    }
    const bool negativeBase = signOf(factored.primitive, decisionDigits()) < 0;
    const bool negativeResult = negativeBase && !(exponent.numerator() % Integer(2)).isZero();
    const AtomPointer base = compoundAtom(negativeBase ? negated(factored.primitive) : std::move(factored.primitive));
    return multiply(result, normalizedProduct(Rational(negativeResult ? -1 : 1), {Factor{base, exponent}}));
}

// 1 / sum for a sum of products of square roots: with sum = u + v sqrt(p), 1 / sum = (u - v sqrt(p)) / (u^2 - p v^2)
// and the divisor has lost sqrt(p).
std::optional<RealForm> inverseBySquareRootConjugates(const RealForm& sum)
{
    std::vector<const Atom*> radicals;
    for (const Term& term : sum.terms()) {
        for (const Factor& factor : term.monomial.factors) {
            if (factor.atom->kind != AtomKind::Radical || !(factor.exponent == half())) {
                return std::nullopt;
            }
            if (std::none_of(radicals.begin(), radicals.end(), [&](const Atom* seen) { return compareAtoms(*seen, *factor.atom) == 0; })) {
                radicals.push_back(factor.atom.get());
            }
        }
    }
    if (radicals.empty() || radicals.size() > mostRadicalsOfAConjugateInverse) {
        return std::nullopt;
    }
    RealForm numerator = oneForm();
    RealForm divisor = sum;
    for (const Atom* radical : radicals) {
        if (divisor.isRational()) {
            break;
        }
        std::vector<Term> conjugateTerms = divisor.terms();
        bool radicalIsLeft = false;
        for (Term& term : conjugateTerms) {
            const bool hasRadical = std::any_of(term.monomial.factors.begin(), term.monomial.factors.end(), [&](const Factor& factor) { return compareAtoms(*factor.atom, *radical) == 0; });
            if (hasRadical) {
                term.coefficient = -term.coefficient;
                radicalIsLeft = true;
            }
        }
        if (!radicalIsLeft) {
            continue;
        }
        const RealForm conjugate = RealForm::fromSortedTerms(std::move(conjugateTerms));
        numerator = multiply(numerator, conjugate);
        divisor = multiply(divisor, conjugate);
        if (divisor.isZero()) {
            // Roots of numbers that could not be factored may depend on each other.
            return std::nullopt;
        }
    }
    return multiply(numerator, inverse(divisor));
}

}

namespace {

int signOfAtom(const AtomPointer& atom) { return takesAnyPower(*atom) ? 1 : signOf(atomForm(atom), decisionDigits()); }

// The value of a function may be zero although its form is not.
void requireNoZeroFactor(const Monomial& monomial)
{
    if (std::any_of(monomial.factors.begin(), monomial.factors.end(), [](const Factor& factor) { return signOfAtom(factor.atom) == 0; })) {
        throw DivisionByZero("NewType: division by zero");
    }
}

// term^exponent when the atoms take the power one by one: every atom for an integer exponent, and otherwise those
// above zero and those that end with an integer power, like sqrt(sin(1)^2).
std::optional<RealForm> powerOfTerm(const Term& term, const Rational& exponent)
{
    std::vector<Factor> factors = withExponentsTimes(term.monomial.factors, exponent);
    if (exponent.isInteger()) {
        if (exponent.isNegative()) {
            requireNoZeroFactor(term.monomial);
        }
        return multiply(rationalPower(term.coefficient, exponent), normalizedProduct(rationalOne(), std::move(factors)));
    }
    if (std::any_of(factors.begin(), factors.end(), [](const Factor& factor) { return !takesAnyPower(*factor.atom) && !factor.exponent.isInteger(); })) {
        return std::nullopt;
    }
    int signOfTerm = term.coefficient.signum();
    int signOfResult = 1;
    for (std::size_t index = 0; index < factors.size(); ++index) {
        const int sign = signOfAtom(factors[index].atom);
        if (sign == 0) {
            return std::nullopt;
        }
        if (sign < 0) {
            signOfTerm *= (term.monomial.factors[index].exponent.numerator() % Integer(2)).isZero() ? 1 : -1;
            signOfResult *= (factors[index].exponent.numerator() % Integer(2)).isZero() ? 1 : -1;
        }
    }
    if (signOfTerm < 0) {
        return std::nullopt;
    }
    return multiply(rationalPower(Math::abs(term.coefficient), exponent), normalizedProduct(Rational(signOfResult), std::move(factors)));
}

}

RealForm rationalPower(const Rational& value, const Rational& exponent)
{
    if (exponent.isInteger()) {
        return RealForm(Math::power(value, exponent.numerator()));
    }
    if (value.isNegative()) {
        throw std::domain_error("NewType: a negative number raised to a power that is not an integer");
    }
    if (value.isZero()) {
        if (exponent.isNegative()) {
            throw DivisionByZero("NewType: zero raised to a negative power");
        }
        return {};
    }
    if (value == rationalOne()) {
        return oneForm();
    }
    const Integer numerator = value.numerator();
    const Integer denominator = value.denominator();
    const Integer degree = exponent.denominator();
    // 10^(q n) goes out of the root as 10^q.
    const std::int64_t tens = lowestDigitPower(numerator.internalValue().magnitude()) - lowestDigitPower(denominator.internalValue().magnitude());
    if (const std::int64_t multiple = Math::abs(Integer(tens)) < degree ? 0 : tens / degree.toInt64(); multiple != 0) {
        const std::int64_t shift = multiple * degree.toInt64();
        const Integer smallerNumerator = Integer::fromInternalValue(shifted(numerator.internalValue(), -std::max<std::int64_t>(shift, 0)));
        const Integer smallerDenominator = Integer::fromInternalValue(shifted(denominator.internalValue(), std::min<std::int64_t>(shift, 0)));
        return scaled(rationalPower(Rational(smallerNumerator, smallerDenominator), exponent), Math::power(Rational(10), exponent.numerator() * multiple));
    }
    // Exact roots need no factoring.
    if (degree < Integer(std::uint64_t{1} << 32)) {
        if (const std::optional<Value> numeratorRoot = exactRoot(numerator.internalValue(), degree.toUint64())) {
            if (const std::optional<Value> denominatorRoot = exactRoot(denominator.internalValue(), degree.toUint64())) {
                const Rational root(Integer::fromInternalValue(*numeratorRoot), Integer::fromInternalValue(*denominatorRoot));
                return RealForm(Math::power(root, exponent.numerator()));
            }
        }
    }
    std::vector<Factor> factors;
    for (const IntegerFactor& factor : factorsOf(numerator)) {
        factors.push_back(Factor{radicalAtom(factor.base), exponent * Rational(Integer(factor.exponent))});
    }
    for (const IntegerFactor& factor : factorsOf(denominator)) {
        factors.push_back(Factor{radicalAtom(factor.base), -(exponent * Rational(Integer(factor.exponent)))});
    }
    std::sort(factors.begin(), factors.end(), [](const Factor& left, const Factor& right) { return compareAtoms(*left.atom, *right.atom) < 0; });
    return normalizedProduct(rationalOne(), std::move(factors));
}

RealForm::RealForm(const Rational& value)
{
    if (!value.isZero()) {
        terms_.push_back(Term{value, Monomial{}});
    }
}

RealForm::RealForm(Term term)
{
    if (!term.coefficient.isZero()) {
        terms_.push_back(std::move(term));
    }
}

RealForm RealForm::fromSortedTerms(std::vector<Term> terms)
{
    RealForm form;
    form.terms_ = std::move(terms);
    return form;
}

RealForm RealForm::asWrittenOutPower(Rational scale, const RealForm& sum, Integer exponent) const
{
    RealForm form = fromSortedTerms(terms_);
    if (const WrittenOutPower* const origin = sum.writtenOutPower()) {
        // The power of a power.
        scale *= Math::power(origin->scale, exponent);
        form.writtenOutPower_ = std::make_shared<const WrittenOutPower>(WrittenOutPower{std::move(scale), origin->sum, origin->exponent * exponent});
    } else {
        form.writtenOutPower_ = std::make_shared<const WrittenOutPower>(WrittenOutPower{std::move(scale), sum, std::move(exponent)});
    }
    return form;
}

int compareAtoms(const Atom& left, const Atom& right)
{
    if (&left == &right) {
        return 0;
    }
    if (left.kind != right.kind) {
        return left.kind < right.kind ? -1 : 1;
    }
    switch (left.kind) {
    case AtomKind::Radical:
    case AtomKind::Logarithm:
        return left.base.compare(right.base);
    case AtomKind::Pi:
    case AtomKind::Euler:
        return 0;
    case AtomKind::Function:
        if (left.function != right.function) {
            return left.function < right.function ? -1 : 1;
        }
        return compareForms(left.argument, right.argument);
    case AtomKind::Compound:
        return compareForms(left.argument, right.argument);
    }
    return 0;
}

int compareMonomials(const Monomial& left, const Monomial& right)
{
    const std::size_t common = std::min(left.factors.size(), right.factors.size());
    for (std::size_t index = 0; index < common; ++index) {
        if (const int order = compareAtoms(*left.factors[index].atom, *right.factors[index].atom); order != 0) {
            return order;
        }
        if (const int order = left.factors[index].exponent.compare(right.factors[index].exponent); order != 0) {
            return order;
        }
    }
    return left.factors.size() == right.factors.size() ? 0 : (left.factors.size() < right.factors.size() ? -1 : 1);
}

int compareForms(const RealForm& left, const RealForm& right)
{
    const std::vector<Term>& leftTerms = left.terms();
    const std::vector<Term>& rightTerms = right.terms();
    const std::size_t common = std::min(leftTerms.size(), rightTerms.size());
    for (std::size_t index = 0; index < common; ++index) {
        if (const int order = compareMonomials(leftTerms[index].monomial, rightTerms[index].monomial); order != 0) {
            return order;
        }
        if (const int order = leftTerms[index].coefficient.compare(rightTerms[index].coefficient); order != 0) {
            return order;
        }
    }
    return leftTerms.size() == rightTerms.size() ? 0 : (leftTerms.size() < rightTerms.size() ? -1 : 1);
}

RealForm piForm() { return atomForm(piAtom()); }
RealForm eulerForm() { return atomForm(eulerAtom()); }

RealForm negated(const RealForm& form) { return scaled(form, Rational(-1)); }

RealForm add(const RealForm& left, const RealForm& right)
{
    if (left.isZero()) {
        return right;
    }
    if (right.isZero()) {
        return left;
    }
    const std::vector<Term>& leftTerms = left.terms();
    const std::vector<Term>& rightTerms = right.terms();
    std::vector<Term> merged;
    merged.reserve(leftTerms.size() + rightTerms.size());
    std::size_t leftIndex = 0;
    std::size_t rightIndex = 0;
    while (leftIndex < leftTerms.size() && rightIndex < rightTerms.size()) {
        const int order = compareMonomials(leftTerms[leftIndex].monomial, rightTerms[rightIndex].monomial);
        if (order < 0) {
            merged.push_back(leftTerms[leftIndex++]);
        } else if (order > 0) {
            merged.push_back(rightTerms[rightIndex++]);
        } else {
            Rational coefficient = leftTerms[leftIndex].coefficient + rightTerms[rightIndex].coefficient;
            if (!coefficient.isZero()) {
                merged.push_back(Term{std::move(coefficient), leftTerms[leftIndex].monomial});
            }
            ++leftIndex;
            ++rightIndex;
        }
    }
    merged.insert(merged.end(), leftTerms.begin() + static_cast<std::ptrdiff_t>(leftIndex), leftTerms.end());
    merged.insert(merged.end(), rightTerms.begin() + static_cast<std::ptrdiff_t>(rightIndex), rightTerms.end());
    return RealForm::fromSortedTerms(std::move(merged));
}

RealForm subtract(const RealForm& left, const RealForm& right) { return add(left, negated(right)); }

RealForm multiply(const RealForm& left, const RealForm& right)
{
    if (left.isZero() || right.isZero()) {
        return {};
    }
    if (left.isRational()) {
        return scaled(right, left.rational());
    }
    if (right.isRational()) {
        return scaled(left, right.rational());
    }
    if (left.terms().size() > mostPairsOfAProduct / right.terms().size()) {
        throw std::length_error("NewType: the exact form of this product has too many terms");
    }
    // A sum times a power of itself: the side that holds the power is taken term by term.
    const bool leftByTerms = right.terms().size() > 1 && hasCompound(left) && !hasCompound(right);
    const RealForm& whole = leftByTerms ? right : left;
    const RealForm& byTerms = leftByTerms ? left : right;
    if (byTerms.terms().size() == 1) {
        return multiplyByTerm(whole, byTerms.terms().front());
    }
    TermSum sum;
    for (const Term& term : byTerms.terms()) {
        sum.add(multiplyByTerm(whole, term));
    }
    return sum.finish();
}

RealForm inverse(const RealForm& form)
{
    if (form.isZero()) {
        throw DivisionByZero("NewType: division by zero");
    }
    if (form.terms().size() > 1) {
        return compoundPower(form, Rational(-1));
    }
    const Term& term = form.terms().front();
    requireNoZeroFactor(term.monomial);
    return normalizedProduct(term.coefficient.reciprocal(), withExponentsTimes(term.monomial.factors, Rational(-1)));
}

RealForm divide(const RealForm& dividend, const RealForm& divisor) { return multiply(dividend, inverse(divisor)); }

RealForm power(const RealForm& base, const Rational& exponent)
{
    if (exponent.isZero()) {
        return oneForm();
    }
    if (base.isZero()) {
        if (exponent.isNegative()) {
            throw DivisionByZero("NewType: zero raised to a negative power");
        }
        return {};
    }
    if (exponent == rationalOne()) {
        return base;
    }
    if (base.isRational()) {
        return rationalPower(base.rational(), exponent);
    }
    if (base.terms().size() == 1) {
        if (std::optional<RealForm> result = powerOfTerm(base.terms().front(), exponent)) {
            return std::move(*result);
        }
    } else if (exponent.isInteger() && !exponent.isNegative() && expansionIsSmall(base, exponent.numerator())) {
        return expandedPower(base, exponent.numerator().toUint64());
    }
    return compoundPower(base, exponent);
}

RealForm power(const RealForm& base, const RealForm& exponent)
{
    if (exponent.isRational()) {
        return power(base, exponent.rational());
    }
    const int sign = signOf(base, decisionDigits());
    if (sign < 0) {
        throw std::domain_error("NewType: a negative number raised to a power that is not an integer");
    }
    if (sign == 0) {
        if (signOf(exponent, decisionDigits()) < 0) {
            throw DivisionByZero("NewType: zero raised to a negative power");
        }
        return {};
    }
    return exponentialOf(multiply(exponent, logarithmOf(base)));
}

RealForm root(const RealForm& radicand, std::uint64_t degree)
{
    if (degree == 0) {
        throw std::domain_error("NewType: a root of degree zero");
    }
    const Rational exponent(Integer(1), Integer(degree));
    if (signOf(radicand, decisionDigits()) < 0) {
        if (degree % 2 == 0) {
            throw std::domain_error("NewType: an even root of a negative number");
        }
        return negated(power(negated(radicand), exponent));
    }
    return power(radicand, exponent);
}

}
