#include "NewType/BallFunctions.hpp"
#include "NewType/Errors.hpp"
#include "NewType/LimbArithmetic.hpp"
#include "NewType/MemoryBudget.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/NumberTheory.hpp"
#include "NewType/RealFormParts.hpp"
#include "NewType/RealSettings.hpp"
#include "NewType/ValueArithmetic.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <utility>

namespace NewType::Internal {

namespace {

constexpr std::int64_t firstDigits = 30;
// A proof that would write a form with more terms than this is given up.
constexpr double mostTermsOfAProof = 10'000;
// Proofs ask for others: how deep, and how many for one question.
constexpr int deepestProof = 10;
constexpr int mostProofsPerQuestion = 300;

bool isCertainlyNotZero(const RealForm& form)
{
    try {
        const std::optional<int> sign = evaluate(form, firstDigits).sign();
        return sign && *sign != 0;
    } catch (const InsufficientPrecision&) {
        return false;
    }
}

// ─── Rewriting ───────────────────────────────────────────────────────────────

// Each sum raised to a power like 3/2 becomes that sum, written out, times its power 1/2.
RealForm withWholePowersWrittenOut(const RealForm& form)
{
    RealForm result;
    for (const Term& term : form.terms()) {
        RealForm wholePowers = oneForm();
        std::vector<Factor> factors;
        for (const Factor& factor : term.monomial.factors) {
            const Integer whole = factor.exponent.rounded(RoundingMode::Floor);
            if (factor.atom->kind == AtomKind::Compound && !factor.exponent.isInteger() && whole > 0 && termCountOfPower(factor.atom->argument, whole) <= mostTermsOfAProof) {
                wholePowers = multiply(wholePowers, power(factor.atom->argument, Rational(whole)));
                factors.push_back(Factor{factor.atom, factor.exponent - Rational(whole)});
            } else {
                factors.push_back(factor);
            }
        }
        result = add(result, scaled(multipliedByFactors(wholePowers, factors), term.coefficient));
    }
    return result;
}

// About the number of terms of form * divisors: a term that holds a divisor to a negative power keeps less of it.
double termCountOfProduct(const RealForm& form, const std::vector<Factor>& divisors)
{
    double count = 0;
    for (const Term& term : form.terms()) {
        double countOfTerm = 1;
        for (const Factor& divisor : divisors) {
            if (divisor.atom->kind != AtomKind::Compound) {
                continue;
            }
            Rational exponent = divisor.exponent;
            for (const Factor& factor : term.monomial.factors) {
                if (compareAtoms(*factor.atom, *divisor.atom) == 0) {
                    exponent += factor.exponent;
                }
            }
            countOfTerm *= termCountOfPower(divisor.atom->argument, exponent.rounded(RoundingMode::Ceiling));
        }
        count += countOfTerm;
    }
    return count;
}

// The form times every power that it divides by: 1/(a + b) + 1/(a - b) - 2a/(a^2 - b^2) gives 0.
std::optional<RealForm> clearedOfDivisions(RealForm form)
{
    constexpr int mostRounds = 8;
    for (int round = 0; round < mostRounds; ++round) {
        std::vector<Factor> divisors;
        for (Factor& shared : sharedFactorsOf(form, true)) {
            if (shared.exponent.isNegative()) {
                shared.exponent = -shared.exponent;
                divisors.push_back(std::move(shared));
            }
        }
        if (divisors.empty()) {
            return withWholePowersWrittenOut(form);
        }
        if (termCountOfProduct(form, divisors) > mostTermsOfAProof) {
            return std::nullopt;
        }
        form = multipliedByFactors(form, divisors);
    }
    return std::nullopt;
}

// The value of an atom that is a function at zero, or the logarithm of one, under a writing that hides it.
std::optional<RealForm> valueAtZero(const Atom& atom)
{
    if (atom.kind != AtomKind::Function) {
        return std::nullopt;
    }
    if (atom.function == FunctionKind::Logarithm) {
        return isProvenZero(subtract(atom.argument, oneForm())) ? std::optional<RealForm>(RealForm()) : std::nullopt;
    }
    if (!isProvenZero(atom.argument)) {
        return std::nullopt;
    }
    return atom.function == FunctionKind::Cosine || atom.function == FunctionKind::Exponential ? oneForm() : RealForm();
}

std::optional<Rational> suspectedRationalOf(const Ball& ball);

// The atom written with another one of the same kind, when their arguments are the same number or opposite ones,
// or when two sums are multiples of each other.
std::optional<RealForm> writtenWith(const Atom& atom, const AtomPointer& other)
{
    if (atom.kind != other->kind || atom.function != other->function) {
        return std::nullopt;
    }
    if (atom.kind == AtomKind::Compound) {
        const Ball ratioBall = Ball::divide(evaluate(atom.argument, firstDigits), evaluate(other->argument, firstDigits), firstDigits);
        const std::optional<Rational> ratio = suspectedRationalOf(ratioBall);
        if (ratio && !ratio->isZero() && isProvenZero(subtract(atom.argument, scaled(other->argument, *ratio)))) {
            return scaled(atomForm(other), *ratio);
        }
        return std::nullopt;
    }
    if (atom.function == FunctionKind::Exponential) {
        // exp(a) = e^(a - b) exp(b) = e^(a + b) / exp(b), written when the sum or the difference is a rational.
        if (const std::optional<Rational> difference = provenRationalOf(subtract(atom.argument, other->argument))) {
            return multiply(atomForm(other), exponentialOf(RealForm(*difference)));
        }
        if (const std::optional<Rational> sum = provenRationalOf(add(atom.argument, other->argument))) {
            return multiply(inverse(atomForm(other)), exponentialOf(RealForm(*sum)));
        }
        return std::nullopt;
    }
    if (isProvenZero(subtract(atom.argument, other->argument))) {
        return atomForm(other);
    }
    if (atom.function == FunctionKind::Logarithm || !isProvenZero(add(atom.argument, other->argument))) {
        return std::nullopt;
    }
    return atom.function == FunctionKind::Cosine ? atomForm(other) : negated(atomForm(other));
}

// The form with one writing for the atoms that are the same number, nothing when they were all different.
std::optional<RealForm> withAtomsUnified(const RealForm& form)
{
    constexpr std::size_t mostAtoms = 48;
    std::vector<AtomPointer> atoms;
    for (const Term& term : form.terms()) {
        for (const Factor& factor : term.monomial.factors) {
            if ((factor.atom->kind == AtomKind::Function || factor.atom->kind == AtomKind::Compound)
                && std::none_of(atoms.begin(), atoms.end(), [&](const AtomPointer& seen) { return compareAtoms(*seen, *factor.atom) == 0; })) {
                atoms.push_back(factor.atom);
            }
        }
    }
    if (atoms.size() > mostAtoms) {
        return std::nullopt;
    }
    std::map<AtomPointer, RealForm, AtomOrder> replacements;
    std::vector<AtomPointer> kept;
    for (const AtomPointer& atom : atoms) {
        std::optional<RealForm> value = valueAtZero(*atom);
        for (std::size_t index = 0; index < kept.size() && !value; ++index) {
            value = writtenWith(*atom, kept[index]);
        }
        if (value) {
            replacements.emplace(atom, std::move(*value));
        } else {
            kept.push_back(atom);
        }
    }
    if (replacements.empty()) {
        return std::nullopt;
    }
    RealForm result;
    for (const Term& term : form.terms()) {
        RealForm product(term.coefficient);
        for (const Factor& factor : term.monomial.factors) {
            const auto replacement = replacements.find(factor.atom);
            product = multiply(product, replacement == replacements.end() ? termForm(rationalOne(), {factor}) : power(replacement->second, factor.exponent));
        }
        result = add(result, product);
    }
    return result;
}

struct Wave {
    Rational height;
    bool isSine;
    RealForm angle;
};

// height sin(angle) or height cos(angle), times the sine or the cosine of another angle, as two waves.
void appendProduct(const Wave& wave, const Atom& other, std::vector<Wave>& products)
{
    const bool otherIsSine = other.function == FunctionKind::Sine;
    const RealForm sum = add(wave.angle, other.argument);
    const RealForm difference = subtract(wave.angle, other.argument);
    const Rational halfHeight = wave.height * half();
    if (wave.isSine == otherIsSine) {
        // sin(a) sin(b) = (cos(a - b) - cos(a + b)) / 2, cos(a) cos(b) = (cos(a - b) + cos(a + b)) / 2.
        products.push_back({halfHeight, false, difference});
        products.push_back({otherIsSine ? -halfHeight : halfHeight, false, sum});
    } else {
        // sin(a) cos(b) = (sin(a + b) + sin(a - b)) / 2, cos(a) sin(b) = (sin(a + b) - sin(a - b)) / 2.
        products.push_back({halfHeight, true, sum});
        products.push_back({wave.isSine ? halfHeight : -halfHeight, true, difference});
    }
}

// The form with the products of sines and cosines written as sums, nothing when it holds none. The sines and the
// cosines of the multiples of pi stay: they are algebraic numbers.
std::optional<RealForm> withProductsOfSinesAsSums(const RealForm& form)
{
    constexpr std::size_t mostWavesInAProduct = 10;
    RealForm result;
    bool changed = false;
    for (const Term& term : form.terms()) {
        std::vector<Factor> others;
        std::vector<const Atom*> waves;
        for (const Factor& factor : term.monomial.factors) {
            const Atom& atom = *factor.atom;
            const bool isWave = (isFunction(atom, FunctionKind::Sine) || isFunction(atom, FunctionKind::Cosine)) && factor.exponent.isInteger() && !factor.exponent.isNegative() && !turnsOfPi(atom.argument);
            if (!isWave) {
                others.push_back(factor);
                continue;
            }
            if (factor.exponent > Rational(mostWavesInAProduct)) {
                return std::nullopt;
            }
            waves.insert(waves.end(), factor.exponent.numerator().toUint64(), &atom);
        }
        if (waves.size() < 2) {
            result = add(result, RealForm(term));
            continue;
        }
        if (waves.size() > mostWavesInAProduct) {
            return std::nullopt;
        }
        changed = true;
        std::vector<Wave> sum{{rationalOne(), waves.front()->function == FunctionKind::Sine, waves.front()->argument}};
        for (std::size_t index = 1; index < waves.size(); ++index) {
            std::vector<Wave> products;
            products.reserve(2 * sum.size());
            for (const Wave& wave : sum) {
                appendProduct(wave, *waves[index], products);
            }
            sum = std::move(products);
        }
        RealForm written;
        for (const Wave& wave : sum) {
            written = add(written, scaled(wave.isSine ? sineOf(wave.angle) : cosineOf(wave.angle), wave.height));
        }
        result = add(result, multiply(termForm(term.coefficient, std::move(others)), written));
    }
    if (!changed) {
        return std::nullopt;
    }
    return result;
}

// ─── Algebraic numbers ───────────────────────────────────────────────────────

// An algebraic number is a quotient of two algebraic integers. The decimal logarithms of bounds of these two and of
// all their conjugates.
struct ConjugateBounds {
    double numerator = 0;
    double denominator = 0;
};

double logarithmAbove(const Integer& atLeastOne)
{
    constexpr std::int64_t largestExponentOfADouble = 300;
    const std::int64_t exponent = atLeastOne.leadingDigitExponent();
    return exponent < largestExponentOfADouble ? std::log10(atLeastOne.toDouble()) + 1e-9 : static_cast<double>(exponent) + 1;
}

// The bounds of the sums already read, by their atom: a form may hold the same sum many times.
using KnownBounds = std::map<const Atom*, ConjugateBounds>;

ConjugateBounds conjugateBoundsOf(const RealForm& form, KnownBounds& known);

ConjugateBounds conjugateBoundsOf(const Factor& factor, KnownBounds& known)
{
    const Atom& atom = *factor.atom;
    ConjugateBounds base;
    if (atom.kind == AtomKind::Radical) {
        base.numerator = logarithmAbove(atom.base);
    } else if (atom.kind == AtomKind::Compound) {
        const auto position = known.find(&atom);
        base = position != known.end() ? position->second : known.emplace(&atom, conjugateBoundsOf(atom.argument, known)).first->second;
    } else {
        // 2 cos(q pi) is an algebraic integer whose conjugates are other cosines.
        base = {std::log10(2.0) + 1e-9, std::log10(2.0) + 1e-9};
    }
    // (u / v)^(1 / k) is (u v^(k - 1))^(1 / k) / v, and also u / (u^(k - 1) v)^(1 / k).
    const double degree = factor.exponent.denominator().toDouble();
    const double times = Math::abs(factor.exponent.numerator()).toDouble();
    ConjugateBounds bounds = base.numerator >= base.denominator ? ConjugateBounds{(base.numerator + (degree - 1) * base.denominator) / degree, base.denominator}
                                                                : ConjugateBounds{base.numerator, ((degree - 1) * base.numerator + base.denominator) / degree};
    bounds.numerator *= times;
    bounds.denominator *= times;
    if (factor.exponent.isNegative()) {
        std::swap(bounds.numerator, bounds.denominator);
    }
    return bounds;
}

// The powers of an atom whose denominators divide one another: those with the same sign and the same root.
struct DenominatorFamily {
    AtomPointer atom;
    bool isInverse;
    Integer root;

    friend bool operator<(const DenominatorFamily& left, const DenominatorFamily& right)
    {
        if (const int order = compareAtoms(*left.atom, *right.atom); order != 0) {
            return order < 0;
        }
        return left.isInverse != right.isInverse ? left.isInverse : left.root < right.root;
    }
};

ConjugateBounds conjugateBoundsOf(const RealForm& form, KnownBounds& known)
{
    // Over a common denominator: the integers of the terms, and the largest denominator of each family.
    Integer commonInteger(1);
    std::map<DenominatorFamily, double> denominatorOfFamily;
    std::vector<ConjugateBounds> terms;
    for (const Term& term : form.terms()) {
        commonInteger = leastCommonMultipleOf(commonInteger, term.coefficient.denominator());
        ConjugateBounds product;
        for (const Factor& factor : term.monomial.factors) {
            const ConjugateBounds bounds = conjugateBoundsOf(factor, known);
            product.numerator += bounds.numerator;
            product.denominator += bounds.denominator;
            double& largest = denominatorOfFamily[{factor.atom, factor.exponent.isNegative(), factor.exponent.denominator()}];
            largest = std::max(largest, bounds.denominator);
        }
        terms.push_back(product);
    }
    double commonDenominator = 0;
    for (const auto& [family, denominator] : denominatorOfFamily) {
        commonDenominator += denominator;
    }
    double largest = 0;
    for (std::size_t index = 0; index < terms.size(); ++index) {
        const Integer numerator = Math::abs((form.terms()[index].coefficient * Rational(commonInteger)).numerator());
        largest = std::max(largest, logarithmAbove(numerator) + terms[index].numerator + commonDenominator - terms[index].denominator);
    }
    return {largest + std::log10(static_cast<double>(terms.size())) + 1e-9, commonDenominator + logarithmAbove(commonInteger)};
}

// The degree of a field that holds a number: the product of the degrees of its distinct roots, and that of the
// cosines of the multiples of pi / level.
struct RootDegrees {
    std::map<AtomPointer, Integer, AtomOrder> degreeOfRoot;
    Integer level{1};

    void collect(const RealForm& form)
    {
        for (const Term& term : form.terms()) {
            for (const Factor& factor : term.monomial.factors) {
                const Atom& atom = *factor.atom;
                if (atom.kind == AtomKind::Function) {
                    // sin(q pi) = cos((1/2 - q) pi), and cos(a / b pi) is made of the roots of unity of order 2 b.
                    const Rational turns = *turnsOfPi(atom.argument);
                    level = leastCommonMultipleOf(level, (atom.function == FunctionKind::Sine ? half() - turns : turns).denominator() * Integer(2));
                    continue;
                }
                const auto [position, inserted] = degreeOfRoot.try_emplace(factor.atom, factor.exponent.denominator());
                if (!inserted) {
                    position->second = leastCommonMultipleOf(position->second, factor.exponent.denominator());
                } else if (atom.kind == AtomKind::Compound) {
                    collect(atom.argument);
                }
            }
        }
    }

    [[nodiscard]] std::optional<double> product() const
    {
        double degree = 1;
        for (const auto& [atom, rootDegree] : degreeOfRoot) {
            degree *= rootDegree.toDouble();
        }
        if (level > 2) {
            if (level > Integer(1'000'000'000)) {
                return std::nullopt;
            }
            degree *= static_cast<double>(eulerTotient(primeFactorization(level.toUint64()))) / 2;
        }
        return degree;
    }
};

// A number of places such that an algebraic number written this way is zero as soon as it is below 10^-places: the
// product of the conjugates of an algebraic integer that is not zero is at least 1.
std::optional<std::int64_t> separationPlacesOf(const RealForm& number)
{
    RootDegrees degrees;
    degrees.collect(number);
    const std::optional<double> degree = degrees.product();
    if (!degree) {
        return std::nullopt;
    }
    KnownBounds known;
    const ConjugateBounds bounds = conjugateBoundsOf(number, known);
    const double places = (*degree - 1) * bounds.numerator + bounds.denominator + 1;
    if (!(places <= static_cast<double>(decisionDigits()))) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(places) + 1;
}

bool isZeroAlgebraicNumber(const RealForm& number)
{
    if (number.isRational() || isCertainlyNotZero(number)) {
        return number.isZero();
    }
    const std::optional<std::int64_t> places = separationPlacesOf(number);
    if (!places) {
        return false;
    }
    constexpr int mostAttempts = 5;
    std::int64_t digits = *places + 16;
    for (int attempt = 0; attempt < mostAttempts; ++attempt) {
        try {
            const Ball ball = evaluate(number, digits);
            if (const std::optional<int> sign = ball.sign()) {
                return *sign == 0;
            }
            const std::int64_t exponent = ball.magnitudeAbove().exponent();
            if (exponent < -*places) {
                return true;
            }
            digits += exponent + *places + 16;
        } catch (const InsufficientPrecision&) {
            digits += digits / 2;
        }
    }
    return false;
}

// ─── Proofs ──────────────────────────────────────────────────────────────────

// A sum of algebraic numbers times distinct products of the other atoms: zero when each of these numbers is.
bool isZeroTermByTerm(const RealForm& form)
{
    std::map<Monomial, RealForm, MonomialOrder> coefficients;
    for (const Term& term : form.terms()) {
        Monomial others;
        std::vector<Factor> algebraic;
        for (const Factor& factor : term.monomial.factors) {
            if (factor.atom->isAlgebraic) {
                algebraic.push_back(factor);
            } else {
                others.factors.push_back(factor);
            }
        }
        RealForm& coefficient = coefficients[std::move(others)];
        coefficient = add(coefficient, termForm(term.coefficient, std::move(algebraic)));
    }
    return std::all_of(coefficients.begin(), coefficients.end(), [](const auto& entry) { return isZeroAlgebraicNumber(entry.second); });
}

// A sum of q ln(x) and of a rational is zero when e to that sum is 1.
bool isZeroAsLogarithm(const RealForm& form)
{
    const Integer largestInteger(1000);
    bool holdsLogarithm = false;
    for (const Term& term : form.terms()) {
        if (Math::abs(term.coefficient.numerator()) > largestInteger || term.coefficient.denominator() > largestInteger) {
            return false;
        }
        if (!term.monomial.isOne()) {
            if (!isMultipleOfLogarithm(term)) {
                return false;
            }
            holdsLogarithm = true;
        }
    }
    return holdsLogarithm && isProvenZero(subtract(exponentialOf(form), oneForm()));
}

// A sum with arctangents and arcsines, already known to be close to zero, is zero when its sine is.
bool isZeroAsAngle(const RealForm& form)
{
    const Integer largestMultiple(64);
    // The scale that makes the coefficients of the inverse functions coprime integers.
    Integer denominator(1);
    Integer divisor;
    std::vector<Rational> coefficients;
    for (const Term& term : form.terms()) {
        const std::vector<Factor>& factors = term.monomial.factors;
        if (factors.size() == 1 && factors.front().exponent == rationalOne() && (isFunction(*factors.front().atom, FunctionKind::Arctangent) || isFunction(*factors.front().atom, FunctionKind::Arcsine))) {
            coefficients.push_back(term.coefficient);
            denominator = leastCommonMultipleOf(denominator, term.coefficient.denominator());
            divisor = greatestCommonDivisorOf(divisor, Math::abs(term.coefficient.numerator()));
        }
    }
    if (coefficients.empty()) {
        return false;
    }
    const Rational scale(denominator, divisor);
    const bool isSmall = std::all_of(coefficients.begin(), coefficients.end(), [&](const Rational& coefficient) { return Math::abs(coefficient * scale) <= Rational(largestMultiple); });
    if (!isSmall || Integer(1'000'000) < denominator || evaluate(form, firstDigits).magnitudeAbove().exponent() > -8) {
        return false;
    }
    return isProvenZero(cosineAndSineOf(scaled(form, scale)).sine);
}

// P + Q r with r a root of a sum C, r^k = C^p: zero when C^p Q^k = (-P)^k and -P / Q is above zero, as r is.
bool isZeroOnceARootIsRemoved(const RealForm& form)
{
    const Integer largestDegree(8);
    std::vector<Factor> roots;
    for (const Term& term : form.terms()) {
        for (const Factor& factor : term.monomial.factors) {
            if (factor.atom->kind == AtomKind::Compound && !factor.exponent.isInteger() && factor.exponent.denominator() <= largestDegree
                && std::none_of(roots.begin(), roots.end(), [&](const Factor& seen) { return compareAtoms(*seen.atom, *factor.atom) == 0; })) {
                roots.push_back(factor);
            }
        }
    }
    for (const Factor& root : roots) {
        RealForm withoutRoot;
        RealForm besideRoot;
        bool isLinear = true;
        for (const Term& term : form.terms()) {
            const std::vector<Factor>& factors = term.monomial.factors;
            const auto position = std::find_if(factors.begin(), factors.end(), [&](const Factor& factor) { return compareAtoms(*factor.atom, *root.atom) == 0; });
            if (position == factors.end()) {
                withoutRoot = add(withoutRoot, RealForm(term));
                continue;
            }
            isLinear = isLinear && position->exponent == root.exponent;
            std::vector<Factor> others(factors.begin(), position);
            others.insert(others.end(), position + 1, factors.end());
            besideRoot = add(besideRoot, termForm(term.coefficient, std::move(others)));
        }
        const Integer degree = root.exponent.denominator();
        const Integer times = root.exponent.numerator();
        const RealForm& sum = root.atom->argument;
        if (!isLinear || termCountOfPower(sum, times) * termCountOfPower(besideRoot, degree) + termCountOfPower(withoutRoot, degree) > mostTermsOfAProof) {
            continue;
        }
        const RealForm difference = subtract(multiply(power(sum, Rational(times)), power(besideRoot, Rational(degree))), power(negated(withoutRoot), Rational(degree)));
        if (isProvenZero(difference) && (!(degree % Integer(2)).isZero() || signOf(withoutRoot, decisionDigits()) == -signOf(besideRoot, decisionDigits()))) {
            return true;
        }
    }
    return false;
}

bool findsProofOfZero(const RealForm& form)
{
    if (isCertainlyNotZero(form)) {
        return false;
    }
    const std::optional<RealForm> cleared = clearedOfDivisions(form);
    if (!cleared) {
        return false;
    }
    if (cleared->isZero()) {
        return true;
    }
    if (const std::optional<RealForm> unified = withAtomsUnified(*cleared)) {
        return isProvenZero(*unified);
    }
    if (const std::optional<RealForm> summed = withProductsOfSinesAsSums(*cleared)) {
        return isProvenZero(*summed);
    }
    const RealForm primitive = factoredSum(*cleared, true).primitive;
    return isZeroTermByTerm(primitive) || isZeroAsLogarithm(primitive) || isZeroAsAngle(primitive) || isZeroOnceARootIsRemoved(primitive);
}

// ─── Hidden rationals ────────────────────────────────────────────────────────

// The rational with few digits that a number known to about 28 digits may be: the continued fraction of the number
// reaches it, and then has a term too large to be there by chance.
std::optional<Rational> suspectedRationalOf(const Ball& ball)
{
    constexpr std::int64_t digitsRead = 28;
    constexpr std::int64_t mostPlaces = 37;
    if (!ball.sign()) {
        return Rational();
    }
    if (settledDigits(ball) < digitsRead - 4) {
        return std::nullopt;
    }
    const Value number = ball.mid().absolute().rounded(Precision::significantDigits(digitsRead));
    const std::int64_t places = digitsRead - 1 - number.leadingDigitExponent();
    if (places < 0 || places > mostPlaces) {
        return std::nullopt;
    }
    // At most 38 digits, which fit in 128 bits.
    const auto wide = [](const Value& integer) {
        const Magnitude& magnitude = integer.magnitude();
        return (static_cast<Uint128>(magnitude.limbAt(2)) * limbBase + magnitude.limbAt(1)) * limbBase + magnitude.limbAt(0);
    };
    Uint128 dividend = wide(shifted(number, places));
    Uint128 divisor = wide(tenToThe(places));

    constexpr Uint128 largestInteger = 1'000'000'000'000;
    constexpr Uint128 surprisingTerm = 10'000'000;
    Uint128 numerator = 1;
    Uint128 denominator = 0;
    Uint128 previousNumerator = 0;
    Uint128 previousDenominator = 1;
    while (divisor != 0) {
        const Uint128 term = dividend / divisor;
        if (denominator != 0 && term >= surprisingTerm) {
            break;
        }
        if (term > largestInteger || numerator > largestInteger || denominator > largestInteger) {
            return std::nullopt;
        }
        previousNumerator = std::exchange(numerator, term * numerator + previousNumerator);
        previousDenominator = std::exchange(denominator, term * denominator + previousDenominator);
        dividend = std::exchange(divisor, dividend % divisor);
    }
    if (numerator > largestInteger || denominator > largestInteger) {
        return std::nullopt;
    }
    const Rational rational(Integer(static_cast<std::uint64_t>(numerator)), Integer(static_cast<std::uint64_t>(denominator)));
    return ball.mid().isNegative() ? -rational : rational;
}

}

bool isProvenZero(const RealForm& form)
{
    if (form.isRational()) {
        return form.isZero();
    }
    thread_local int depth = 0;
    thread_local int proofsLeft = 0;
    if (depth == 0) {
        proofsLeft = mostProofsPerQuestion;
    }
    if (depth == deepestProof || proofsLeft == 0) {
        return false;
    }
    --proofsLeft;
    struct DepthOfThisProof {
        DepthOfThisProof() { ++depth; }
        ~DepthOfThisProof() { --depth; }
    } depthOfThisProof;
    // A form that grows too long, a function outside of its domain or a sign that stays unknown on the way: no proof.
    try {
        return findsProofOfZero(form);
    } catch (const MemoryBudgetExceeded&) {
        throw;
    } catch (const std::logic_error&) {
        return false;
    } catch (const std::runtime_error&) {
        return false;
    }
}

std::optional<Rational> provenRationalOf(const RealForm& form)
{
    if (form.isRational()) {
        return form.rational();
    }
    try {
        const std::optional<Rational> suspect = suspectedRationalOf(evaluate(form, firstDigits));
        if (suspect && isProvenZero(subtract(form, RealForm(*suspect)))) {
            return suspect;
        }
    } catch (const std::runtime_error&) {
        // The number is too large or too close to a division by zero to be read.
    }
    return std::nullopt;
}

}
