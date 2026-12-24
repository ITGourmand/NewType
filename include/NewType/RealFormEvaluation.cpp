#include "NewType/BallFunctions.hpp"
#include "NewType/Constants.hpp"
#include "NewType/Errors.hpp"
#include "NewType/MemoryBudget.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/RealForm.hpp"
#include "NewType/RealFormParts.hpp"
#include "NewType/ValueArithmetic.hpp"

#include <algorithm>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <unordered_set>
#include <vector>

namespace NewType::Internal {

namespace {

// The form for a message, whole when it is short.
std::string shortDescriptionOf(const RealForm& form)
{
    constexpr std::size_t longestDescription = 80;
    try {
        return describe(form, longestDescription);
    } catch (const std::length_error&) {
        return "a number with a long exact form";
    }
}

// The digits that a level of the form asks for beyond its own, from the level below, are at most this many.
constexpr std::int64_t digitsLostPerLevel = 16;

Ball valueOf(const RealForm& form, std::int64_t digits);

// The value of a form with its digits counted from the point, unless it has more than `mostBeforeThePoint` before it.
Ball valueToPlaces(const RealForm& form, std::int64_t digits, std::int64_t mostBeforeThePoint);
// An angle needs as many digits of pi as it has before the point, and the exponential of a number with more digits than
// this is out of range.
constexpr std::int64_t mostDigitsOfAnAngle = 10'000'000;
constexpr std::int64_t mostDigitsOfAnExponent = 18;

Ball computeAtom(const Atom& atom, std::int64_t digits)
{
    switch (atom.kind) {
    case AtomKind::Radical:
        return Ball(atom.base.internalValue());
    case AtomKind::Pi:
        return piBall(digits);
    case AtomKind::Euler:
        return eulerBall(digits);
    case AtomKind::Logarithm:
        return naturalLogarithmOf(Ball(atom.base.internalValue()), digits);
    case AtomKind::Compound:
        return valueOf(atom.argument, digits);
    case AtomKind::Function:
        break;
    }
    // The absolute error of the argument becomes the error of these three.
    const bool isAngle = atom.function == FunctionKind::Sine || atom.function == FunctionKind::Cosine;
    const bool isExponent = atom.function == FunctionKind::Exponential;
    const Ball argument = isAngle || isExponent ? valueToPlaces(atom.argument, digits + 2, isAngle ? mostDigitsOfAnAngle : mostDigitsOfAnExponent) : valueOf(atom.argument, digits + 2);
    switch (atom.function) {
    case FunctionKind::Sine:
        return sineAndCosineOf(argument, digits).sine;
    case FunctionKind::Cosine:
        return sineAndCosineOf(argument, digits).cosine;
    case FunctionKind::Arctangent:
        return arctangentOf(argument, digits);
    case FunctionKind::Arcsine: {
        // asin(x) = atan(x / sqrt((1 - x) (1 + x))).
        const std::int64_t working = digits + 4;
        const Ball one(integerValue(1));
        const Ball complement = Ball::multiply(Ball::subtract(one, argument, working), Ball::add(one, argument, working), working);
        return arctangentOf(Ball::divide(argument, Ball::squareRoot(complement, working), working), digits);
    }
    case FunctionKind::Exponential:
        return exponentialOf(argument, digits);
    case FunctionKind::Logarithm:
        return naturalLogarithmOf(argument, digits);
    }
    throw std::logic_error("NewType: unknown function");
}

Ball atomBall(const Atom& atom, std::int64_t digits)
{
    if (atom.kind == AtomKind::Radical || atom.kind == AtomKind::Pi || atom.kind == AtomKind::Euler) {
        return computeAtom(atom, digits);
    }
    {
        const std::lock_guard lock(atom.mutex);
        if (atom.cachedDigits >= digits) {
            return atom.cached.rounded(digits + 2);
        }
    }
    Ball computed = computeAtom(atom, digits);
    const std::lock_guard lock(atom.mutex);
    if (digits > atom.cachedDigits) {
        atom.cached = computed;
        atom.cachedDigits = digits;
    }
    return computed;
}

std::uint64_t exponentAsUint64(const Integer& exponent)
{
    try {
        return exponent.toUint64();
    } catch (const std::out_of_range&) {
        throw std::overflow_error("NewType: exponent out of range");
    }
}

// radicand^(1 / degree), the product of the roots of the same degree.
struct Root {
    std::uint64_t degree;
    Value radicand;
};

// base^(a / b), with 0 < a / b < 1, as the root of base^a, unless this power is too long.
std::optional<Root> asRoot(const Factor& factor)
{
    constexpr std::int64_t longestPower = 1000;
    constexpr std::int64_t largestDegree = 1000;
    const Atom& atom = *factor.atom;
    const Integer numerator = factor.exponent.numerator();
    const Integer degree = factor.exponent.denominator();
    if (atom.kind != AtomKind::Radical || degree > largestDegree) {
        return std::nullopt;
    }
    if (numerator != 1 && numerator * Integer(atom.base.leadingDigitExponent() + 1) > longestPower) {
        return std::nullopt;
    }
    return Root{degree.toUint64(), atom.base.internalValue().raisedTo(numerator.toInt64())};
}

Ball factorBall(const Factor& factor, std::int64_t digits)
{
    const Atom& atom = *factor.atom;
    const Integer numerator = factor.exponent.numerator();
    const Integer degree = factor.exponent.denominator();
    const Ball unit(integerValue(1));
    const Ball base = atomBall(atom, digits + 2);
    const bool inverted = numerator.isNegative();
    Ball result;
    if (constexpr std::int64_t largestDegreeWorthARoot = 8; degree <= largestDegreeWorthARoot) {
        result = Ball::power(rootOf(base, degree.toUint64(), digits + 2), exponentAsUint64(Math::abs(numerator)), digits + 2);
    } else {
        const Ball scaledLogarithm = Ball::multiply(naturalLogarithmOf(base, digits + 4), quotientBall(Math::abs(numerator).internalValue(), degree.internalValue(), digits + 4), digits + 4);
        result = exponentialOf(scaledLogarithm, digits + 2);
    }
    return inverted ? Ball::divide(unit, result, digits + 2) : result;
}

Ball coefficientBall(const Rational& coefficient, std::int64_t digits)
{
    return coefficient.isInteger() ? Ball(coefficient.numerator().internalValue()) : quotientBall(coefficient.numerator().internalValue(), coefficient.denominator().internalValue(), digits);
}

Ball valueToPlaces(const RealForm& form, std::int64_t digits, std::int64_t mostBeforeThePoint)
{
    const Ball value = valueOf(form, digits);
    const std::int64_t digitsBeforeThePoint = value.magnitudeAbove().exponent();
    return value.isExact() || digitsBeforeThePoint <= 0 || digitsBeforeThePoint > mostBeforeThePoint ? value : valueOf(form, digits + digitsBeforeThePoint);
}

// A term whose powers go out of range one by one, like e^(-3 10^40) exp(10^40 pi), as the exponential of one sum.
Ball termThroughItsLogarithm(const Term& term, std::int64_t digits)
{
    RealForm logarithm;
    Ball product = coefficientBall(term.coefficient, digits);
    for (const Factor& factor : term.monomial.factors) {
        const Atom& atom = *factor.atom;
        if (atom.kind == AtomKind::Euler) {
            logarithm = add(logarithm, RealForm(factor.exponent));
        } else if (isFunction(atom, FunctionKind::Exponential)) {
            logarithm = add(logarithm, scaled(atom.argument, factor.exponent));
        } else {
            product = Ball::multiply(product, factorBall(factor, digits), digits);
        }
    }
    return Ball::multiply(product, exponentialOf(valueToPlaces(logarithm, digits + 2, mostDigitsOfAnExponent), digits), digits);
}

Ball termBall(const Term& term, std::int64_t digits)
{
    try {
        Ball product = coefficientBall(term.coefficient, digits);
        // The square roots of the primes of a number are read together: sqrt(2) sqrt(3) sqrt(5) as sqrt(30).
        std::vector<Root> roots;
        for (const Factor& factor : term.monomial.factors) {
            std::optional<Root> root = asRoot(factor);
            if (!root) {
                product = Ball::multiply(product, factorBall(factor, digits), digits);
                continue;
            }
            const auto sameDegree = std::find_if(roots.begin(), roots.end(), [&](const Root& other) { return other.degree == root->degree; });
            if (sameDegree != roots.end()) {
                sameDegree->radicand = sameDegree->radicand * root->radicand;
            } else {
                roots.push_back(std::move(*root));
            }
        }
        for (const Root& root : roots) {
            product = Ball::multiply(product, rootOf(Ball(root.radicand), root.degree, digits), digits);
        }
        return product;
    } catch (const std::overflow_error&) {
        if (term.monomial.factors.size() < 2) {
            throw;
        }
    } catch (const std::out_of_range&) {
        if (term.monomial.factors.size() < 2) {
            throw;
        }
    }
    return termThroughItsLogarithm(term, digits);
}

// |term| is between 10^lowest and 10^(highest + 1).
struct TermSize {
    std::int64_t lowest;
    std::int64_t highest;
};

// Nothing when a few digits do not tell.
std::optional<TermSize> sizeOf(const Term& term)
{
    constexpr std::int64_t digitsRead = 12;
    try {
        const Ball ball = termBall(term, digitsRead);
        if (settledDigits(ball) >= 1) {
            return TermSize{ball.mid().leadingDigitExponent() - 1, ball.magnitudeAbove().exponent()};
        }
    } catch (const InsufficientPrecision&) {
    }
    return std::nullopt;
}

// The sum of the terms to `digits` digits of the largest one. The terms far below it need fewer digits of their own,
// like pi in 10^1000000 + pi.
Ball valueOf(const RealForm& form, std::int64_t digits)
{
    const std::int64_t working = digits + 4;
    constexpr std::int64_t fewestDigitsWorthSparing = 500;
    if (form.terms().size() == 1 || working < fewestDigitsWorthSparing) {
        Ball sum;
        for (const Term& term : form.terms()) {
            sum = Ball::add(sum, termBall(term, working), working);
        }
        return sum;
    }
    std::vector<std::optional<TermSize>> sizes;
    std::optional<std::int64_t> largest;
    for (const Term& term : form.terms()) {
        sizes.push_back(sizeOf(term));
        if (sizes.back()) {
            largest = std::max(largest.value_or(sizes.back()->lowest), sizes.back()->lowest);
        }
    }
    Ball sum;
    std::size_t index = 0;
    for (const Term& term : form.terms()) {
        constexpr std::int64_t fewestDigits = 10;
        const std::optional<TermSize>& size = sizes[index++];
        const std::int64_t spared = size ? std::max<std::int64_t>(*largest - size->highest, 0) : 0;
        sum = Ball::add(sum, termBall(term, std::max(working - spared, fewestDigits)), working);
    }
    return sum;
}

// More digits for a deep form, those that a form a few levels deeper would ask for. A number built by a loop, level
// after level, finds then the digits of the levels below ready instead of computing them again at each step.
std::int64_t withDigitsInAdvance(const RealForm& form, std::int64_t digits)
{
    constexpr std::size_t leastDepth = 8;
    constexpr std::int64_t leastDigits = 64;
    std::size_t depth = 0;
    for (const Term& term : form.terms()) {
        for (const Factor& factor : term.monomial.factors) {
            depth = std::max(depth, factor.atom->depth);
        }
    }
    if (depth < leastDepth) {
        return digits;
    }
    std::size_t reached = leastDepth;
    while (reached < depth) {
        reached += reached / 4;
    }
    return std::max(digits, leastDigits) + digitsLostPerLevel * static_cast<std::int64_t>(reached - depth);
}

}

Ball evaluate(const RealForm& form, std::int64_t digits) { return valueOf(form, withDigitsInAdvance(form, digits)); }

// The digits that a sum may lose without being zero, beyond the ones allowed for a decision.
struct DigitsLost {
    // Those that its largest term has before the point, as in 10^40^4 e - 97 * 1234..., which may be any number.
    std::int64_t beforeThePoint = 0;
    // Those of its constants, as in exp(10^-5000) - 1, which is about 10^-5000, or in sin(10^-5000) - 10^-5000, about
    // 10^-15000, and of its smallest terms, as in sqrt(1 + exp(-10000)) - 1.
    std::int64_t toItsParts = 0;
};

// The digits between the point and the first digit of the terms that the form holds, at any depth: 4343 for
// sqrt(1 + exp(-10000)).
std::int64_t farthestFirstDigitIn(const RealForm& form, std::unordered_set<const Atom*>& visited)
{
    std::int64_t farthest = 0;
    for (const Term& term : form.terms()) {
        if (const std::optional<TermSize> size = sizeOf(term)) {
            farthest = std::max({farthest, size->highest, -size->lowest});
        }
        for (const Factor& factor : term.monomial.factors) {
            if (visited.insert(factor.atom.get()).second) {
                farthest = std::max(farthest, farthestFirstDigitIn(factor.atom->argument, visited));
            }
        }
    }
    return farthest;
}

DigitsLost digitsThatTermsMayLose(const RealForm& form)
{
    constexpr std::int64_t digitsRead = 30;
    DigitsLost lost;
    for (const Term& term : form.terms()) {
        try {
            lost.beforeThePoint = std::max(lost.beforeThePoint, termBall(term, digitsRead).magnitudeAbove().exponent());
        } catch (const InsufficientPrecision&) {
        }
    }
    // Reading as many digits as a term beyond these is far from the point would take minutes.
    constexpr std::int64_t farthestWorthReading = 25'000;
    std::unordered_set<const Atom*> visited;
    const std::int64_t farthest = farthestFirstDigitIn(form, visited);
    lost.toItsParts = 4 * std::max(constantDigitsOf(form), farthest <= farthestWorthReading ? farthest : 0);
    return lost;
}

int signOf(const RealForm& form, std::int64_t decisionDigits)
{
    if (form.isZero()) {
        return 0;
    }
    if (form.isRational()) {
        return form.rational().signum();
    }
    if (const int told = signToldByAtoms(form); told != 0) {
        return told;
    }
    // Reads digitsBefore digits, then `first` more, twice as many each time, up to `last`.
    const auto signWithin = [&](std::int64_t digitsBefore, std::int64_t first, std::int64_t last) -> std::optional<int> {
        for (std::int64_t digits = std::min(first, last);; digits = std::min(std::max(2 * digits, digitsBefore / 8), last)) {
            requireMemoryForDigits(digitsBefore + digits);
            try {
                if (const std::optional<int> sign = evaluate(form, digitsBefore + digits).sign()) {
                    return sign;
                }
            } catch (const InsufficientPrecision&) {
            }
            if (digits >= last) {
                return std::nullopt;
            }
        }
    };
    constexpr std::int64_t firstDigits = 30;
    if (const std::optional<int> sign = signWithin(0, firstDigits, firstDigits)) {
        return *sign;
    }
    if (isProvenZero(form)) {
        return 0;
    }
    if (const std::optional<int> sign = signWithin(0, 2 * firstDigits, decisionDigits)) {
        return *sign;
    }
    const DigitsLost lost = digitsThatTermsMayLose(form);
    const std::int64_t last = decisionDigits + lost.toItsParts;
    if (const std::optional<int> sign = signWithin(lost.beforeThePoint, lost.beforeThePoint > decisionDigits ? firstDigits : decisionDigits, last)) {
        return *sign;
    }
    throw Undecidable("NewType: " + std::to_string(lost.beforeThePoint + last) + " digits do not tell whether " + shortDescriptionOf(form) + " is zero");
}

Value roundedValue(const RealForm& form, const Precision& precision, std::int64_t decisionDigits)
{
    if (form.isRational()) {
        const Rational value = form.rational();
        return Value::divide(value.numerator().internalValue(), value.denominator().internalValue(), precision);
    }
    // The exact difference often tells at once: 1 + exp(-10^9) less 1 is exp(-10^9).
    const auto sideOf = [&](const Value& decimal) -> std::optional<int> {
        const RealForm difference = subtract(form, RealForm(Rational(Decimal::fromInternalValue(decimal))));
        constexpr std::int64_t digitsRead = 30;
        try {
            if (const std::optional<int> sign = evaluate(difference, digitsRead).sign()) {
                return sign;
            }
        } catch (const InsufficientPrecision&) {
        }
        return isProvenZero(difference) ? std::optional<int>(0) : std::nullopt;
    };
    const auto evaluateForm = [&](std::int64_t digits) { return evaluate(form, digits); };
    try {
        return roundedOnce(evaluateForm, precision, decisionDigits, sideOf);
    } catch (const Undecidable&) {
        const DigitsLost lost = digitsThatTermsMayLose(form);
        return roundedOnce(evaluateForm, precision, decisionDigits + lost.toItsParts, sideOf, lost.beforeThePoint);
    }
}

}
