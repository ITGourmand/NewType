#include "NewType/RealFormParts.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace NewType::Internal {

namespace {

std::size_t mixed(std::size_t seed, std::size_t value) noexcept
{
    std::uint64_t word = seed ^ (value + 0x9E3779B97F4A7C15u + (static_cast<std::uint64_t>(seed) << 6));
    word = (word ^ (word >> 32)) * 0xD6E8FEB86659FD93u;
    return static_cast<std::size_t>(word ^ (word >> 32));
}

// Equal values have equal hashes; a long value is known by its ends.
std::size_t hashOf(std::size_t seed, const Value& value) noexcept
{
    if (value.isZero()) {
        return mixed(seed, 0);
    }
    constexpr std::int64_t limbsReadAtEachEnd = 4;
    const Magnitude& magnitude = value.magnitude();
    const std::int64_t lowest = magnitude.lowestPosition();
    const std::int64_t highest = magnitude.highestPosition();
    seed = mixed(mixed(seed, value.isNegative() ? 2 : 1), static_cast<std::size_t>(highest));
    for (std::int64_t position = highest; position >= std::max(lowest, highest - limbsReadAtEachEnd + 1); --position) {
        seed = mixed(seed, static_cast<std::size_t>(magnitude.limbAt(position)));
    }
    for (std::int64_t position = lowest; position < std::min(highest, lowest + limbsReadAtEachEnd); ++position) {
        seed = mixed(seed, static_cast<std::size_t>(magnitude.limbAt(position)));
    }
    return seed;
}

std::size_t hashOf(std::size_t seed, const Rational& value)
{
    return hashOf(hashOf(seed, value.numerator().internalValue()), value.denominator().internalValue());
}

std::size_t hashOf(std::size_t seed, const RealForm& form)
{
    for (const Term& term : form.terms()) {
        seed = hashOf(mixed(seed, term.monomial.factors.size()), term.coefficient);
        for (const Factor& factor : term.monomial.factors) {
            seed = hashOf(mixed(seed, factor.atom->hash), factor.exponent);
        }
    }
    return seed;
}

std::size_t depthOf(const RealForm& form) noexcept
{
    std::size_t depth = 0;
    for (const Term& term : form.terms()) {
        for (const Factor& factor : term.monomial.factors) {
            depth = std::max(depth, factor.atom->depth);
        }
    }
    return depth;
}

bool isAlgebraicAtom(AtomKind kind, FunctionKind function, const RealForm& argument)
{
    switch (kind) {
    case AtomKind::Radical:
        return true;
    case AtomKind::Compound:
        return isAlgebraic(argument);
    case AtomKind::Function:
        return (function == FunctionKind::Sine || function == FunctionKind::Cosine) && turnsOfPi(argument).has_value();
    case AtomKind::Pi:
    case AtomKind::Euler:
    case AtomKind::Logarithm:
        break;
    }
    return false;
}

int toldSignOfAtom(AtomKind kind, FunctionKind function, const RealForm& argument)
{
    if (kind != AtomKind::Function) {
        return 1;
    }
    switch (function) {
    case FunctionKind::Exponential:
        return 1;
    case FunctionKind::Sine:
    case FunctionKind::Cosine:
        // Kept for the angles strictly between 0 and pi / 4 among the multiples of pi.
        return turnsOfPi(argument) ? 1 : 0;
    case FunctionKind::Arctangent:
    case FunctionKind::Arcsine:
        return signToldByAtoms(argument);
    case FunctionKind::Logarithm:
        break;
    }
    return 0;
}

// The atoms alive, found by their hash. An atom leaves the table when its last owner lets it go.
class AtomTable {
public:
    AtomPointer shared(std::unique_ptr<const Atom> candidate)
    {
        Shard& shard = shardOf(*candidate);
        {
            const std::lock_guard lock(shard.mutex);
            if (AtomPointer existing = atomEqualTo(*candidate, shard)) {
                return existing;
            }
        }
        // Made without the lock, which the last owner of an atom takes: it is free when the memory runs out here.
        AtomPointer created(candidate.release(), [this](const Atom* gone) { forget(gone); });
        const std::lock_guard lock(shard.mutex);
        if (AtomPointer existing = atomEqualTo(*created, shard)) {
            return existing;
        }
        shard.atoms.emplace(created->hash, Entry(created, created.get()));
        return created;
    }

private:
    struct Entry : std::weak_ptr<const Atom> {
        Entry(const AtomPointer& pointer, const Atom* atom)
            : std::weak_ptr<const Atom>(pointer)
            , atom(atom)
        {
        }
        const Atom* atom;
    };
    struct Shard {
        std::mutex mutex;
        std::unordered_multimap<std::size_t, Entry> atoms;
    };
    std::array<Shard, 64> shards_;

    Shard& shardOf(const Atom& atom) noexcept { return shards_[(atom.hash >> 7) % shards_.size()]; }

    // With the lock: an atom of the table lives until the lock lets forget() take it out.
    static AtomPointer atomEqualTo(const Atom& atom, const Shard& shard)
    {
        const auto [first, last] = shard.atoms.equal_range(atom.hash);
        for (auto entry = first; entry != last; ++entry) {
            if (compareAtoms(*entry->second.atom, atom) == 0) {
                if (AtomPointer existing = entry->second.lock()) {
                    return existing;
                }
            }
        }
        return nullptr;
    }

    void forget(const Atom* atom)
    {
        {
            Shard& shard = shardOf(*atom);
            const std::lock_guard lock(shard.mutex);
            const auto [first, last] = shard.atoms.equal_range(atom->hash);
            const auto entry = std::find_if(first, last, [&](const auto& candidate) { return candidate.second.atom == atom; });
            if (entry != last) {
                shard.atoms.erase(entry);
            }
        }
        delete atom;
    }
};

// Never destroyed: atoms kept in static objects let go of it at the very end of the program.
AtomTable& atomTable()
{
    static AtomTable& table = *new AtomTable;
    return table;
}

}

Atom::Atom(AtomKind kind, FunctionKind function, Integer base, RealForm argument)
    : kind(kind)
    , function(function)
    , base(std::move(base))
    , argument(std::move(argument))
    , hash(hashOf(hashOf(static_cast<std::size_t>(kind) * 16 + static_cast<std::size_t>(function), this->base.internalValue()), this->argument))
    , depth(this->argument.isZero() ? 0 : depthOf(this->argument) + 1)
    , isAlgebraic(isAlgebraicAtom(kind, function, this->argument))
    , toldSign(toldSignOfAtom(kind, function, this->argument))
    , constantDigits(std::max(constantDigitsOf(this->argument), this->base.isZero() ? 0 : this->base.leadingDigitExponent() + 1))
{
}

std::int64_t constantDigitsOf(const RealForm& form) noexcept
{
    const auto digitsOf = [](const Rational& value) { return std::max(value.numerator().leadingDigitExponent(), value.denominator().leadingDigitExponent()) + 1; };
    std::int64_t digits = 0;
    for (const Term& term : form.terms()) {
        digits = std::max(digits, digitsOf(term.coefficient));
        for (const Factor& factor : term.monomial.factors) {
            digits = std::max({digits, digitsOf(factor.exponent), factor.atom->constantDigits});
        }
    }
    return digits;
}

bool isAlgebraic(const RealForm& form)
{
    return std::all_of(form.terms().begin(), form.terms().end(), [](const Term& term) {
        return std::all_of(term.monomial.factors.begin(), term.monomial.factors.end(), [](const Factor& factor) { return factor.atom->isAlgebraic; });
    });
}

int signToldByAtoms(const RealForm& form)
{
    const auto signOfTerm = [](const Term& term) {
        int sign = term.coefficient.signum();
        for (const Factor& factor : term.monomial.factors) {
            // An odd power keeps the sign of an atom, and only the atoms above zero have other powers than integers.
            const bool isEven = (factor.exponent.numerator() % Integer(2)).isZero();
            sign *= factor.atom->toldSign < 0 && isEven ? 1 : factor.atom->toldSign;
        }
        return sign;
    };
    if (form.isZero()) {
        return 0;
    }
    const int first = signOfTerm(form.terms().front());
    return std::all_of(form.terms().begin(), form.terms().end(), [&](const Term& term) { return signOfTerm(term) == first; }) ? first : 0;
}

AtomPointer sharedAtom(AtomKind kind, FunctionKind function, Integer base, RealForm argument)
{
    auto atom = std::make_unique<const Atom>(kind, function, std::move(base), std::move(argument));
    if (atom->depth > deepestNesting) {
        throw std::length_error("NewType: the exact form of this number would nest more than " + std::to_string(deepestNesting) + " functions; round the number to go on from it");
    }
    return atomTable().shared(std::move(atom));
}

}
