#include "NewType/NewMath.hpp"
#include "NewType/RealForm.hpp"
#include "NewType/RealFormParts.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace NewType::Internal {

namespace {

std::string integerPowerText(const std::string& base, const Rational& exponent)
{
    if (exponent == rationalOne()) {
        return base;
    }
    if (exponent.isInteger()) {
        return base + "^" + exponent.toString();
    }
    return base + "^(" + exponent.toString() + ")";
}

// The roots p^(a / b) of a same degree b under one root, "root(12, 5)", or as powers of the same exponent when their
// radicand would be long: "6^(881373587/1000000000)".
void appendRadicalTexts(const std::vector<Factor>& radicals, std::vector<std::string>& texts)
{
    const Integer mostDigitsOfARadicand(40);
    const Integer degree = radicals.front().exponent.denominator();
    Integer digits;
    for (const Factor& radical : radicals) {
        digits += Integer(radical.atom->base.leadingDigitExponent() + 1) * radical.exponent.numerator();
    }
    if (digits > mostDigitsOfARadicand) {
        std::map<Integer, Integer> basesByNumerator;
        for (const Factor& radical : radicals) {
            Integer& base = basesByNumerator.try_emplace(radical.exponent.numerator(), Integer(1)).first->second;
            base *= radical.atom->base;
        }
        for (const auto& [numerator, base] : basesByNumerator) {
            texts.push_back(numerator == 1 ? "root(" + base.toString() + ", " + degree.toString() + ")" : base.toString() + "^(" + numerator.toString() + "/" + degree.toString() + ")");
        }
        return;
    }
    Integer radicand(1);
    for (const Factor& radical : radicals) {
        radicand *= Math::power(radical.atom->base, radical.exponent.numerator());
    }
    if (degree == 2) {
        texts.push_back("sqrt(" + radicand.toString() + ")");
    } else if (degree == 3) {
        texts.push_back("cbrt(" + radicand.toString() + ")");
    } else {
        texts.push_back("root(" + radicand.toString() + ", " + degree.toString() + ")");
    }
}

std::string joined(const std::vector<std::string>& texts)
{
    std::string text;
    for (const std::string& part : texts) {
        text += text.empty() ? part : "*" + part;
    }
    return text;
}

// A term, and the logarithm of a rational that multiplies it when several terms are written as one.
struct WrittenTerm {
    Term term;
    std::string logarithm;
};

// The only logarithm of an integer among the factors of the term, when it has the exponent 1.
std::optional<std::size_t> positionOfLogarithm(const Term& term)
{
    std::optional<std::size_t> position;
    for (std::size_t index = 0; index < term.monomial.factors.size(); ++index) {
        const Factor& factor = term.monomial.factors[index];
        if (factor.atom->kind == AtomKind::Logarithm) {
            if (position || !(factor.exponent == rationalOne())) {
                return std::nullopt;
            }
            position = index;
        }
    }
    return position;
}

// q ln(2) x + r ln(5) x as one term: x times a rational times the logarithm of a rational above 1. Nothing when that
// one would have more than 64 bits: its factors might not be found again.
std::optional<WrittenTerm> oneTermOf(const std::vector<const Term*>& terms, const Monomial& shared)
{
    Integer numeratorDivisor;
    Integer denominatorMultiple(1);
    for (const Term* term : terms) {
        numeratorDivisor = greatestCommonDivisorOf(numeratorDivisor, Math::abs(term->coefficient.numerator()));
        denominatorMultiple = leastCommonMultipleOf(denominatorMultiple, term->coefficient.denominator());
    }
    const Rational content(numeratorDivisor, denominatorMultiple);
    const Integer largest(std::numeric_limits<std::uint64_t>::max());
    constexpr int largestPower = 64;
    Rational argument(1);
    for (const Term* term : terms) {
        const Integer power = (term->coefficient / content).numerator();
        if (Math::abs(power) > largestPower) {
            return std::nullopt;
        }
        argument *= Math::power(Rational(term->monomial.factors[*positionOfLogarithm(*term)].atom->base), power);
        if (argument.numerator() > largest || argument.denominator() > largest) {
            return std::nullopt;
        }
    }
    const bool isNegative = argument < rationalOne();
    return WrittenTerm{Term{isNegative ? -content : content, shared}, "ln(" + (isNegative ? argument.reciprocal() : argument).toString() + ")"};
}

// The terms to write: the logarithms of integers that multiply the same thing are one, ln(2) + ln(5) being ln(10).
std::vector<WrittenTerm> writtenTermsOf(const RealForm& form)
{
    struct Group {
        std::vector<const Term*> terms;
        std::optional<WrittenTerm> written;
        bool isWritten = false;
    };
    std::map<Monomial, Group, MonomialOrder> groups;
    const auto monomialBeside = [](const Term& term, std::size_t position) {
        Monomial others = term.monomial;
        others.factors.erase(others.factors.begin() + static_cast<std::ptrdiff_t>(position));
        return others;
    };
    for (const Term& term : form.terms()) {
        if (const std::optional<std::size_t> position = positionOfLogarithm(term)) {
            groups[monomialBeside(term, *position)].terms.push_back(&term);
        }
    }
    for (auto& [shared, group] : groups) {
        if (group.terms.size() > 1) {
            group.written = oneTermOf(group.terms, shared);
        }
    }
    std::vector<WrittenTerm> written;
    for (const Term& term : form.terms()) {
        if (const std::optional<std::size_t> position = positionOfLogarithm(term)) {
            Group& group = groups[monomialBeside(term, *position)];
            if (group.written) {
                if (!std::exchange(group.isWritten, true)) {
                    written.push_back(std::move(*group.written));
                }
                continue;
            }
        }
        written.push_back({term, {}});
    }
    return written;
}

class FormWriter {
public:
    explicit FormWriter(std::size_t maximumLength) noexcept
        : maximumLength_(maximumLength)
    {
    }

    [[nodiscard]] std::string textOf(const RealForm& form) const
    {
        if (form.isZero()) {
            return "0";
        }
        // A positive term leads when there is one: "sqrt(2) - 1" rather than "-1 + sqrt(2)".
        std::vector<WrittenTerm> terms = writtenTermsOf(form);
        const auto positive = std::find_if(terms.begin(), terms.end(), [](const WrittenTerm& written) { return !written.term.coefficient.isNegative(); });
        if (positive != terms.end()) {
            std::rotate(terms.begin(), positive, positive + 1);
        }
        std::string text;
        for (const WrittenTerm& written : terms) {
            const bool isNegative = written.term.coefficient.isNegative();
            text += (text.empty() ? (isNegative ? "-" : "") : (isNegative ? " - " : " + ")) + textOf(written);
            if (text.size() > maximumLength_) {
                throw std::length_error("NewType: the exact form of this number has more than " + std::to_string(maximumLength_) + " characters");
            }
        }
        return text;
    }

private:
    std::size_t maximumLength_;

    [[nodiscard]] std::string textOf(const Atom& atom) const
    {
        switch (atom.kind) {
        case AtomKind::Radical:
            return atom.base.toString();
        case AtomKind::Pi:
            return "pi";
        case AtomKind::Euler:
            return "e";
        case AtomKind::Logarithm:
            return "ln(" + atom.base.toString() + ")";
        case AtomKind::Compound: {
            const std::string sum = textOf(atom.argument);
            const bool isOneLogarithm = sum.starts_with("ln(") && sum.find(')') == sum.size() - 1;
            return isOneLogarithm ? sum : "(" + sum + ")";
        }
        case AtomKind::Function:
            break;
        }
        static constexpr std::array<const char*, 6> names{"sin", "cos", "atan", "asin", "exp", "ln"};
        return std::string(names[static_cast<std::size_t>(atom.function)]) + "(" + textOf(atom.argument) + ")";
    }

    // The factors of a monomial with exponents of one sign, as texts to be multiplied, those that are powers of sums
    // apart.
    struct FactorTexts {
        std::vector<std::string> atoms;
        std::vector<std::string> sums;
    };

    [[nodiscard]] FactorTexts factorTextsOf(const Monomial& monomial, bool negativeExponents) const
    {
        FactorTexts texts;
        std::map<Integer, std::vector<Factor>> radicalsByDegree;
        for (const Factor& factor : monomial.factors) {
            if (factor.exponent.isNegative() != negativeExponents) {
                continue;
            }
            const Rational exponent = negativeExponents ? -factor.exponent : factor.exponent;
            const Atom& atom = *factor.atom;
            if (atom.kind == AtomKind::Radical) {
                radicalsByDegree[exponent.denominator()].push_back(Factor{factor.atom, exponent});
            } else if (atom.kind == AtomKind::Compound) {
                texts.sums.push_back(exponent == half() ? "sqrt(" + textOf(atom.argument) + ")" : integerPowerText(textOf(atom), exponent));
            } else {
                texts.atoms.push_back(integerPowerText(textOf(atom), exponent));
            }
        }
        for (const auto& [degree, radicals] : radicalsByDegree) {
            appendRadicalTexts(radicals, texts.atoms);
        }
        return texts;
    }

    // The term without its sign.
    [[nodiscard]] std::string textOf(const WrittenTerm& written) const
    {
        const Integer numerator = Math::abs(written.term.coefficient.numerator());
        const Integer denominator = written.term.coefficient.denominator();
        FactorTexts aboveTexts = factorTextsOf(written.term.monomial, false);
        FactorTexts belowTexts = factorTextsOf(written.term.monomial, true);
        std::vector<std::string> above = std::move(aboveTexts.atoms);
        above.insert(above.end(), aboveTexts.sums.begin(), aboveTexts.sums.end());
        if (!written.logarithm.empty()) {
            above.push_back(written.logarithm);
        }
        if (!(numerator == 1) || above.empty()) {
            above.insert(above.begin(), numerator.toString());
        }
        std::vector<std::string> below = std::move(belowTexts.atoms);
        if (!(denominator == 1)) {
            below.insert(below.begin(), denominator.toString());
        }
        // One sum at most in a product of divisors, which would be written out when it is read back: the others
        // divide one after the other, as in x/(2*(1 + pi))/(1 - e).
        auto sum = belowTexts.sums.begin();
        if (sum != belowTexts.sums.end()) {
            below.push_back(*sum);
            ++sum;
        }
        std::string text = joined(above);
        if (below.size() == 1) {
            text += "/" + below.front();
        } else if (below.size() > 1) {
            text += "/(" + joined(below) + ")";
        }
        for (; sum != belowTexts.sums.end(); ++sum) {
            text += "/" + *sum;
        }
        return text;
    }
};

}

std::string describe(const RealForm& form, std::size_t maximumLength) { return FormWriter(maximumLength).textOf(form); }

}
