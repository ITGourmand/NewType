// The loops of the transforms on registers. NumberTheoreticTransform.cpp includes this file once for each set of
// instructions, inside a namespace that defines NEWTYPE_VECTOR, which compiles a function for this set whatever the
// target of the build, NEWTYPE_LANES, the residues of a Register, and the operations of registers: load, store,
// broadcast, add, subtract, minimum, multiplyLow; `operand` prepares a register for several products, `multiply` gives
// the 64-bit products of the lanes, which `add` adds up, `highHalves` their high 32 bits, and montgomeryDifference those
// of sum - (sum * inverse mod 2^32) * prime; where a register holds several residues, transposeFours transposes the 4 x 4
// residues of four registers, in each half of them for eight lanes.
//
// Between two passes the residues modulo p are any numbers below 8p, which 32 bits hold, for the inverse ones below 4p
// (Harvey, "Faster arithmetic for number-theoretic transforms").

constexpr std::size_t lanes = NEWTYPE_LANES;
// The rings of this size are multiplied at once, inside the registers.
constexpr std::size_t smallestRing = lanes == 8 ? 32 : 16;

struct Constants {
    Register prime;
    Register twicePrime;
    Register fourTimesPrime;
    Operand primeOperand;
    Operand inverseModuloWord;
};

NEWTYPE_VECTOR inline Constants constantsOf(const PrimeConstants& field) noexcept
{
    const Register prime = broadcast(field.prime);
    return {prime, broadcast(2 * field.prime), broadcast(4 * field.prime), operand(prime), operand(broadcast(field.inverseModuloWord))};
}

struct Multiplier {
    Register constant;
    Operand shoupFactor;
};

NEWTYPE_VECTOR inline Multiplier inEveryLane(ConstantFactor factor) noexcept { return {broadcast(factor.constant), operand(broadcast(factor.shoupFactor))}; }

// value - bound where value >= bound.
NEWTYPE_VECTOR inline Register subtractIfAtLeast(Register value, Register bound) noexcept { return minimum(value, subtract(value, bound)); }

// value * constant mod p, below 2p, for any value of 32 bits.
NEWTYPE_VECTOR inline Register multiplyBy(const Multiplier& multiplier, Register value, const Constants& constants) noexcept
{
    const Register estimate = highHalves(multiply(operand(value), multiplier.shoupFactor));
    return subtract(multiplyLow(value, multiplier.constant), multiplyLow(estimate, constants.prime));
}

// The ring x^(2h) = r^2 splits into the rings x^h = r and x^h = -r. The low half below 4p, the high one any; both
// results below 2p more than the low half.
NEWTYPE_VECTOR inline void split(Register& low, Register& high, const Multiplier& root, const Constants& constants) noexcept
{
    const Register product = multiplyBy(root, high, constants);
    high = subtract(add(low, constants.twicePrime), product);
    low = add(low, product);
}

// Twice the element of x^(2h) = r^2 that gives low and high in the two rings. The sum below 8p, the high half below 2p.
NEWTYPE_VECTOR inline void join(Register& low, Register& high, const Multiplier& inverseRoot, const Constants& constants) noexcept
{
    const Register difference = subtract(add(low, constants.fourTimesPrime), high);
    low = add(low, high);
    high = multiplyBy(inverseRoot, difference, constants);
}

struct RootsOfFourRings {
    Multiplier first;
    Multiplier second;
    Multiplier third;
};

NEWTYPE_VECTOR inline RootsOfFourRings rootsOfFourRings(const RootList& roots, std::size_t block) noexcept { return {inEveryLane(roots.at(block)), inEveryLane(roots.at(2 * block)), inEveryLane(roots.at(2 * block + 1))}; }

// Two splits at once, the ring into four.
NEWTYPE_VECTOR inline void splitInFour(Register (&quarters)[4], const RootsOfFourRings& roots, const Constants& constants) noexcept
{
    quarters[0] = subtractIfAtLeast(quarters[0], constants.fourTimesPrime);
    quarters[1] = subtractIfAtLeast(quarters[1], constants.fourTimesPrime);
    split(quarters[0], quarters[2], roots.first, constants);
    split(quarters[1], quarters[3], roots.first, constants);
    split(quarters[0], quarters[1], roots.second, constants);
    split(quarters[2], quarters[3], roots.third, constants);
}

NEWTYPE_VECTOR inline void joinPairsOfRings(Register (&quarters)[4], const RootsOfFourRings& inverseRoots, const Constants& constants) noexcept
{
    join(quarters[0], quarters[1], inverseRoots.second, constants);
    join(quarters[2], quarters[3], inverseRoots.third, constants);
    quarters[0] = subtractIfAtLeast(quarters[0], constants.fourTimesPrime);
    quarters[2] = subtractIfAtLeast(quarters[2], constants.fourTimesPrime);
}

NEWTYPE_VECTOR inline void joinFour(Register (&quarters)[4], const RootsOfFourRings& inverseRoots, const Constants& constants) noexcept
{
    joinPairsOfRings(quarters, inverseRoots, constants);
    join(quarters[0], quarters[2], inverseRoots.first, constants);
    join(quarters[1], quarters[3], inverseRoots.first, constants);
    quarters[0] = subtractIfAtLeast(quarters[0], constants.fourTimesPrime);
}

NEWTYPE_VECTOR inline void loadFour(Register (&quarters)[4], const Residue* values, std::size_t quarter) noexcept
{
    for (std::size_t index = 0; index < 4; ++index) {
        quarters[index] = load(values + index * quarter);
    }
}

NEWTYPE_VECTOR inline void storeFour(Residue* values, std::size_t quarter, const Register (&quarters)[4]) noexcept
{
    for (std::size_t index = 0; index < 4; ++index) {
        store(values + index * quarter, quarters[index]);
    }
}

// The passes work on the columns [begin, end) of a block, multiples of `lanes`.
NEWTYPE_VECTOR void splitColumnsInFour(Residue* values, std::size_t quarter, std::size_t begin, std::size_t end, const RootList& roots, std::size_t block, const PrimeConstants& field) noexcept
{
    const Constants constants = constantsOf(field);
    const RootsOfFourRings multipliers = rootsOfFourRings(roots, block);
    for (std::size_t column = begin; column < end; column += lanes) {
        Register quarters[4];
        loadFour(quarters, values + column, quarter);
        splitInFour(quarters, multipliers, constants);
        storeFour(values + column, quarter, quarters);
    }
}

NEWTYPE_VECTOR void joinColumnsOfFour(Residue* values, std::size_t quarter, std::size_t begin, std::size_t end, const RootList& inverseRoots, std::size_t block, const PrimeConstants& field) noexcept
{
    const Constants constants = constantsOf(field);
    const RootsOfFourRings multipliers = rootsOfFourRings(inverseRoots, block);
    for (std::size_t column = begin; column < end; column += lanes) {
        Register quarters[4];
        loadFour(quarters, values + column, quarter);
        joinFour(quarters, multipliers, constants);
        storeFour(values + column, quarter, quarters);
    }
}

NEWTYPE_VECTOR void splitColumnsInTwo(Residue* values, std::size_t half, std::size_t begin, std::size_t end, const RootList& roots, std::size_t block, const PrimeConstants& field) noexcept
{
    const Constants constants = constantsOf(field);
    const Multiplier root = inEveryLane(roots.at(block));
    for (std::size_t column = begin; column < end; column += lanes) {
        Register low = subtractIfAtLeast(load(values + column), constants.fourTimesPrime);
        Register high = load(values + half + column);
        split(low, high, root, constants);
        store(values + column, low);
        store(values + half + column, high);
    }
}

NEWTYPE_VECTOR void joinColumnsOfTwo(Residue* values, std::size_t half, std::size_t begin, std::size_t end, const RootList& inverseRoots, std::size_t block, const PrimeConstants& field) noexcept
{
    const Constants constants = constantsOf(field);
    const Multiplier inverseRoot = inEveryLane(inverseRoots.at(block));
    for (std::size_t column = begin; column < end; column += lanes) {
        Register low = load(values + column);
        Register high = load(values + half + column);
        join(low, high, inverseRoot, constants);
        store(values + column, subtractIfAtLeast(low, constants.fourTimesPrime));
        store(values + half + column, high);
    }
}

// The last joins, which also multiply by the scale: results below 2p.
NEWTYPE_VECTOR void joinColumnsOfFourScaled(Residue* values, std::size_t quarter, std::size_t begin, std::size_t end, const RootList& inverseRoots, std::size_t block, ConstantFactor scale, ConstantFactor scaledInverseRoot, const PrimeConstants& field) noexcept
{
    const Constants constants = constantsOf(field);
    const RootsOfFourRings multipliers = rootsOfFourRings(inverseRoots, block);
    const Multiplier sumMultiplier = inEveryLane(scale);
    const Multiplier differenceMultiplier = inEveryLane(scaledInverseRoot);
    for (std::size_t column = begin; column < end; column += lanes) {
        Register quarters[4];
        loadFour(quarters, values + column, quarter);
        joinPairsOfRings(quarters, multipliers, constants);
        join(quarters[0], quarters[2], differenceMultiplier, constants);
        join(quarters[1], quarters[3], differenceMultiplier, constants);
        quarters[0] = multiplyBy(sumMultiplier, quarters[0], constants);
        quarters[1] = multiplyBy(sumMultiplier, quarters[1], constants);
        storeFour(values + column, quarter, quarters);
    }
}

NEWTYPE_VECTOR void joinColumnsOfTwoScaled(Residue* values, std::size_t half, std::size_t begin, std::size_t end, ConstantFactor scale, ConstantFactor scaledInverseRoot, const PrimeConstants& field) noexcept
{
    const Constants constants = constantsOf(field);
    const Multiplier sumMultiplier = inEveryLane(scale);
    const Multiplier differenceMultiplier = inEveryLane(scaledInverseRoot);
    for (std::size_t column = begin; column < end; column += lanes) {
        Register low = load(values + column);
        Register high = load(values + half + column);
        join(low, high, differenceMultiplier, constants);
        store(values + column, multiplyBy(sumMultiplier, low, constants));
        store(values + half + column, high);
    }
}

// sum / 2^32 mod p, below 8p, for a sum below 64 p^2, itself below 2^64 (Montgomery).
NEWTYPE_VECTOR inline Register montgomeryReduced(const Products& sum, const Constants& constants) noexcept { return add(montgomeryDifference(sum, constants.primeOperand, constants.inverseModuloWord), constants.prime); }

// left * right / 2^32 in the ring x^4 = c of each lane, from residues below 4p to residues below 8p.
NEWTYPE_VECTOR inline void multiplyQuartics(Register (&product)[4], const Register (&left)[4], const Register (&right)[4], const Multiplier& ring, const Constants& constants) noexcept
{
    const Operand left0 = operand(left[0]), left1 = operand(left[1]), left2 = operand(left[2]), left3 = operand(left[3]);
    const Operand right0 = operand(right[0]), right1 = operand(right[1]), right2 = operand(right[2]), right3 = operand(right[3]);
    const Operand wrapped1 = operand(multiplyBy(ring, right[1], constants));
    const Operand wrapped2 = operand(multiplyBy(ring, right[2], constants));
    const Operand wrapped3 = operand(multiplyBy(ring, right[3], constants));
    product[0] = montgomeryReduced(add(add(multiply(left0, right0), multiply(left1, wrapped3)), add(multiply(left2, wrapped2), multiply(left3, wrapped1))), constants);
    product[1] = montgomeryReduced(add(add(multiply(left0, right1), multiply(left1, right0)), add(multiply(left2, wrapped3), multiply(left3, wrapped2))), constants);
    product[2] = montgomeryReduced(add(add(multiply(left0, right2), multiply(left1, right1)), add(multiply(left2, right0), multiply(left3, wrapped3))), constants);
    product[3] = montgomeryReduced(add(add(multiply(left0, right3), multiply(left1, right2)), add(multiply(left2, right1), multiply(left3, right0))), constants);
}

// left^2 / 2^32 in the same way.
NEWTYPE_VECTOR inline void squareQuartics(Register (&square)[4], const Register (&value)[4], const Multiplier& ring, const Constants& constants) noexcept
{
    const Operand value0 = operand(value[0]), value1 = operand(value[1]), value2 = operand(value[2]);
    const Operand twice0 = operand(add(value[0], value[0])), twice1 = operand(add(value[1], value[1])), twice2 = operand(add(value[2], value[2]));
    const Operand value3 = operand(value[3]);
    const Operand wrapped2 = operand(multiplyBy(ring, value[2], constants));
    const Operand wrapped3 = operand(multiplyBy(ring, value[3], constants));
    square[0] = montgomeryReduced(add(add(multiply(value0, value0), multiply(twice1, wrapped3)), multiply(value2, wrapped2)), constants);
    square[1] = montgomeryReduced(add(multiply(twice0, value1), multiply(twice2, wrapped3)), constants);
    square[2] = montgomeryReduced(add(add(multiply(twice0, value2), multiply(value1, value1)), multiply(value3, wrapped3)), constants);
    square[3] = montgomeryReduced(add(multiply(twice0, value3), multiply(twice1, value2)), constants);
}

template <bool isSquare>
NEWTYPE_VECTOR inline void multiplyQuarticsOf(Register (&product)[4], const Register (&left)[4], const Register (&right)[4], const Multiplier& ring, const Constants& constants) noexcept
{
    if constexpr (isSquare) {
        squareQuartics(product, left, ring, constants);
    } else {
        multiplyQuartics(product, left, right, ring, constants);
    }
}

NEWTYPE_VECTOR inline void reduceBelowFourTimesPrime(Register (&values)[4], const Constants& constants) noexcept
{
    for (Register& value : values) {
        value = subtractIfAtLeast(value, constants.fourTimesPrime);
    }
}

#if NEWTYPE_LANES == 1

template <bool isSquare>
void multiplyInSmallestRing(Residue* left, Residue* right, std::size_t block, const RootTable& table, const PrimeConstants& field) noexcept
{
    constexpr std::size_t quarter = smallestRing / 4;
    splitColumnsInFour(left, quarter, 0, quarter, table.roots, block, field);
    if constexpr (!isSquare) {
        splitColumnsInFour(right, quarter, 0, quarter, table.roots, block, field);
    }
    const Constants constants = constantsOf(field);
    for (std::size_t ring = 0; ring < 4; ++ring) {
        const ConstantFactor root = table.roots.at(2 * block + ring / 2);
        const Multiplier ringMultiplier = inEveryLane(ring % 2 == 0 ? root : ConstantFactor{field.prime - root.constant, ~root.shoupFactor});
        Register leftQuartic[4];
        Register rightQuartic[4]{};
        loadFour(leftQuartic, left + ring * quarter, 1);
        reduceBelowFourTimesPrime(leftQuartic, constants);
        if constexpr (!isSquare) {
            loadFour(rightQuartic, right + ring * quarter, 1);
            reduceBelowFourTimesPrime(rightQuartic, constants);
        }
        Register product[4];
        multiplyQuarticsOf<isSquare>(product, leftQuartic, rightQuartic, ringMultiplier, constants);
        reduceBelowFourTimesPrime(product, constants);
        storeFour(left + ring * quarter, 1, product);
    }
    joinColumnsOfFour(left, quarter, 0, quarter, table.inverseRoots, block, field);
}

#else

#if NEWTYPE_LANES == 4

// The roots of the block and those of its two halves, which are the constants of the rings of four residues, up to
// their sign.
struct SmallestRingRoots {
    NEWTYPE_VECTOR SmallestRingRoots(const RootTable& table, std::size_t block, const Constants& constants) noexcept
        : roots(rootsOfFourRings(table.roots, block))
        , inverseRoots(rootsOfFourRings(table.inverseRoots, block))
        , quarticRings(oppositeInOddLanes(roots.second, roots.third, constants))
    {
    }

    NEWTYPE_VECTOR static Multiplier oppositeInOddLanes(const Multiplier& first, const Multiplier& second, const Constants& constants) noexcept
    {
        const Register constant = joinHalves(first.constant, second.constant);
        const Register factor = joinHalves(registerOf(first.shoupFactor), registerOf(second.shoupFactor));
        return {takeOddLanes(constant, subtract(constants.prime, constant)), operand(takeOddLanes(factor, subtract(broadcast(~Residue{0}), factor)))};
    }

    RootsOfFourRings roots;
    RootsOfFourRings inverseRoots;
    Multiplier quarticRings;
};

NEWTYPE_VECTOR inline void loadQuartics(Register (&quartics)[4], const Residue* values, const SmallestRingRoots& roots, const Constants& constants) noexcept
{
    loadFour(quartics, values, lanes);
    splitInFour(quartics, roots.roots, constants);
    transposeFours(quartics);
    reduceBelowFourTimesPrime(quartics, constants);
}

NEWTYPE_VECTOR inline void storeQuartics(Residue* values, Register (&quartics)[4], const SmallestRingRoots& roots, const Constants& constants) noexcept
{
    reduceBelowFourTimesPrime(quartics, constants);
    transposeFours(quartics);
    joinFour(quartics, roots.inverseRoots, constants);
    storeFour(values, lanes, quartics);
}

#else

// The roots of the block, of its two halves and of its four quarters, which are the constants of the rings of four
// residues, up to their sign.
struct SmallestRingRoots {
    NEWTYPE_VECTOR SmallestRingRoots(const RootTable& table, std::size_t block, const Constants& constants) noexcept
        : roots(rootsOfFourRings(table.roots, block))
        , inverseRoots(rootsOfFourRings(table.inverseRoots, block))
        , rootsOfLastSplits{twoRings(table.roots, 4 * block), twoRings(table.roots, 4 * block + 2)}
        , inverseRootsOfLastSplits{twoRings(table.inverseRoots, 4 * block), twoRings(table.inverseRoots, 4 * block + 2)}
        , quarticRings(oppositeInOddLanes(rootsOfLastSplits[0], rootsOfLastSplits[1], constants))
    {
    }

    NEWTYPE_VECTOR static Multiplier twoRings(const RootList& roots, std::size_t block) noexcept
    {
        const ConstantFactor first = roots.at(block);
        const ConstantFactor second = roots.at(block + 1);
        return {joinHalves(broadcast(first.constant), broadcast(second.constant)), operand(joinHalves(broadcast(first.shoupFactor), broadcast(second.shoupFactor)))};
    }

    NEWTYPE_VECTOR static Multiplier oppositeInOddLanes(const Multiplier& first, const Multiplier& second, const Constants& constants) noexcept
    {
        const Register constant = takeHighPairs(first.constant, second.constant);
        const Register factor = takeHighPairs(registerOf(first.shoupFactor), registerOf(second.shoupFactor));
        return {takeOddLanes(constant, subtract(constants.prime, constant)), operand(takeOddLanes(factor, subtract(broadcast(~Residue{0}), factor)))};
    }

    RootsOfFourRings roots;
    RootsOfFourRings inverseRoots;
    Multiplier rootsOfLastSplits[2];
    Multiplier inverseRootsOfLastSplits[2];
    Multiplier quarticRings;
};

NEWTYPE_VECTOR inline void loadQuartics(Register (&quartics)[4], const Residue* values, const SmallestRingRoots& roots, const Constants& constants) noexcept
{
    loadFour(quartics, values, lanes);
    splitInFour(quartics, roots.roots, constants);
    for (std::size_t pair = 0; pair < 2; ++pair) {
        Register& low = quartics[2 * pair];
        Register& high = quartics[2 * pair + 1];
        exchangeHalves(low, high);
        low = subtractIfAtLeast(low, constants.fourTimesPrime);
        split(low, high, roots.rootsOfLastSplits[pair], constants);
    }
    transposeFours(quartics);
    reduceBelowFourTimesPrime(quartics, constants);
}

NEWTYPE_VECTOR inline void storeQuartics(Residue* values, Register (&quartics)[4], const SmallestRingRoots& roots, const Constants& constants) noexcept
{
    reduceBelowFourTimesPrime(quartics, constants);
    transposeFours(quartics);
    for (std::size_t pair = 0; pair < 2; ++pair) {
        Register& low = quartics[2 * pair];
        Register& high = quartics[2 * pair + 1];
        join(low, high, roots.inverseRootsOfLastSplits[pair], constants);
        low = subtractIfAtLeast(low, constants.fourTimesPrime);
        exchangeHalves(low, high);
    }
    joinFour(quartics, roots.inverseRoots, constants);
    storeFour(values, lanes, quartics);
}

#endif

template <bool isSquare>
NEWTYPE_VECTOR inline void multiplyInSmallestRing(Residue* left, Residue* right, std::size_t block, const RootTable& table, const PrimeConstants& field) noexcept
{
    const Constants constants = constantsOf(field);
    const SmallestRingRoots roots(table, block, constants);
    Register leftQuartics[4];
    Register rightQuartics[4];
    loadQuartics(leftQuartics, left, roots, constants);
    if constexpr (!isSquare) {
        loadQuartics(rightQuartics, right, roots, constants);
    }
    Register product[4];
    multiplyQuarticsOf<isSquare>(product, leftQuartics, rightQuartics, roots.quarticRings, constants);
    storeQuartics(left, product, roots, constants);
}

#endif

// left <- left * right * size / 2^34 in the ring of a block; right is overwritten.
template <bool isSquare>
NEWTYPE_VECTOR void multiplyInRing(Residue* left, Residue* right, std::size_t size, std::size_t block, const RootTable& table, const PrimeConstants& field) noexcept
{
    if (size == smallestRing) {
        multiplyInSmallestRing<isSquare>(left, right, block, table, field);
        return;
    }
    if (std::countr_zero(size / smallestRing) % 2 != 0) {
        const std::size_t half = size / 2;
        splitColumnsInTwo(left, half, 0, half, table.roots, block, field);
        if constexpr (!isSquare) {
            splitColumnsInTwo(right, half, 0, half, table.roots, block, field);
        }
        for (std::size_t ring = 0; ring < 2; ++ring) {
            multiplyInRing<isSquare>(left + ring * half, isSquare ? nullptr : right + ring * half, half, 2 * block + ring, table, field);
        }
        joinColumnsOfTwo(left, half, 0, half, table.inverseRoots, block, field);
        return;
    }
    const std::size_t quarter = size / 4;
    splitColumnsInFour(left, quarter, 0, quarter, table.roots, block, field);
    if constexpr (!isSquare) {
        splitColumnsInFour(right, quarter, 0, quarter, table.roots, block, field);
    }
    for (std::size_t ring = 0; ring < 4; ++ring) {
        multiplyInRing<isSquare>(left + ring * quarter, isSquare ? nullptr : right + ring * quarter, quarter, 4 * block + ring, table, field);
    }
    joinColumnsOfFour(left, quarter, 0, quarter, table.inverseRoots, block, field);
}

// products[k] = roots[k] * factor mod p, with its Shoup factor, for the factor given as factor * 2^32 mod p: with
// w = products[k], w * 2^32 = q p + r gives the Shoup factor q = -r / p mod 2^32, then w = (q p + r) / 2^32.
NEWTYPE_VECTOR void multiplyRoots(Residue* products, Residue* shoupFactors, const Residue* roots, std::size_t count, ConstantFactor factor, const PrimeConstants& field) noexcept
{
    const Constants constants = constantsOf(field);
    const Multiplier multiplier = inEveryLane(factor);
    const Register minusInverse = broadcast(0 - field.inverseModuloWord);
    const Register one = broadcast(1);
    for (std::size_t index = 0; index < count; index += lanes) {
        const Register remainder = subtractIfAtLeast(multiplyBy(multiplier, load(roots + index), constants), constants.prime);
        const Register quotient = multiplyLow(remainder, minusInverse);
        store(shoupFactors + index, quotient);
        store(products + index, add(highHalves(multiply(operand(quotient), constants.primeOperand)), one));
    }
}

// residues += coefficients and residues -= coefficients, for coefficients below 8p.
NEWTYPE_VECTOR void addCoefficients(Residue* residues, const Residue* coefficients, std::size_t count, const PrimeConstants& field) noexcept
{
    const Register fourTimesPrime = broadcast(4 * field.prime);
    for (std::size_t index = 0; index < count; index += lanes) {
        store(residues + index, add(subtractIfAtLeast(load(residues + index), fourTimesPrime), subtractIfAtLeast(load(coefficients + index), fourTimesPrime)));
    }
}

NEWTYPE_VECTOR void subtractCoefficients(Residue* residues, const Residue* coefficients, std::size_t count, const PrimeConstants& field) noexcept
{
    const Register fourTimesPrime = broadcast(4 * field.prime);
    for (std::size_t index = 0; index < count; index += lanes) {
        store(residues + index, add(subtractIfAtLeast(load(residues + index), fourTimesPrime), subtract(fourTimesPrime, subtractIfAtLeast(load(coefficients + index), fourTimesPrime))));
    }
}

NEWTYPE_VECTOR inline Register reduceFromEightToTwoPrimes(Register value, const Constants& constants) noexcept { return subtractIfAtLeast(subtractIfAtLeast(value, constants.fourTimesPrime), constants.twicePrime); }

// The polynomial C modulo the product of x^size + 1 and of a divisor Q of x^size - 1, from B = C mod x^size + 1 and
// R = C mod Q: with H = (R - (B mod Q)) / 2, C = B + H + x^size H. The rings hold B / 2 and R / 2, one after the other,
// below 2p; C replaces them, below 2p. Here with y = x^part, B modulo y^2 + 1 and Q = y + 1.
NEWTYPE_VECTOR void joinTwoPartsAndOne(Residue* values, std::size_t part, std::size_t begin, std::size_t end, const PrimeConstants& field) noexcept
{
    const Constants constants = constantsOf(field);
    for (std::size_t column = begin; column < end; column += lanes) {
        const Register first = load(values + column);
        const Register second = load(values + part + column);
        const Register high = reduceFromEightToTwoPrimes(add(subtract(load(values + 2 * part + column), first), add(second, constants.twicePrime)), constants);
        store(values + column, reduceFromEightToTwoPrimes(add(add(first, first), high), constants));
        store(values + part + column, subtractIfAtLeast(add(second, second), constants.twicePrime));
        store(values + 2 * part + column, high);
    }
}

// B modulo y^4 + 1 and Q = y + 1.
NEWTYPE_VECTOR void joinFourPartsAndOne(Residue* values, std::size_t part, std::size_t begin, std::size_t end, const PrimeConstants& field) noexcept
{
    const Constants constants = constantsOf(field);
    for (std::size_t column = begin; column < end; column += lanes) {
        Register parts[4];
        loadFour(parts, values + column, part);
        const Register evenParts = subtractIfAtLeast(add(parts[0], parts[2]), constants.twicePrime);
        const Register oddParts = add(parts[1], parts[3]);
        const Register high = reduceFromEightToTwoPrimes(add(subtract(add(load(values + 4 * part + column), constants.twicePrime), evenParts), oddParts), constants);
        parts[0] = reduceFromEightToTwoPrimes(add(add(parts[0], parts[0]), high), constants);
        for (std::size_t index = 1; index < 4; ++index) {
            parts[index] = subtractIfAtLeast(add(parts[index], parts[index]), constants.twicePrime);
        }
        storeFour(values + column, part, parts);
        store(values + 4 * part + column, high);
    }
}

// B modulo y^4 + 1 and Q = y^3 + y^2 + y + 1 = (y^2 + 1)(y + 1).
NEWTYPE_VECTOR void joinFourPartsAndThree(Residue* values, std::size_t part, std::size_t begin, std::size_t end, const PrimeConstants& field) noexcept
{
    const Constants constants = constantsOf(field);
    for (std::size_t column = begin; column < end; column += lanes) {
        Register parts[4];
        loadFour(parts, values + column, part);
        const Register raised = add(parts[3], constants.twicePrime);
        for (std::size_t index = 0; index < 3; ++index) {
            const Register high = reduceFromEightToTwoPrimes(add(subtract(raised, parts[index]), load(values + (4 + index) * part + column)), constants);
            parts[index] = reduceFromEightToTwoPrimes(add(add(parts[index], parts[index]), high), constants);
            store(values + (4 + index) * part + column, high);
        }
        parts[3] = subtractIfAtLeast(add(parts[3], parts[3]), constants.twicePrime);
        storeFour(values + column, part, parts);
    }
}

// (minuend - subtrahend) mod p for both below p.
NEWTYPE_VECTOR inline Register subtractModulo(Register minuend, Register subtrahend, Register prime) noexcept
{
    const Register difference = subtract(minuend, subtrahend);
    return minimum(difference, add(difference, prime));
}

NEWTYPE_VECTOR void computeGarnerDigits(Residue* first, Residue* second, Residue* third, std::size_t count) noexcept
{
    const Constants firstField = constantsOf(primeConstants<FirstPrime>);
    const Constants secondField = constantsOf(primeConstants<SecondPrime>);
    const Constants thirdField = constantsOf(primeConstants<ThirdPrime>);
    const Multiplier inverseOfFirst = inEveryLane(inverseOfFirstModuloSecond);
    const Multiplier firstInThird = inEveryLane(firstModuloThird);
    const Multiplier inverseOfFirstTwo = inEveryLane(inverseOfFirstTwoModuloThird);
    for (std::size_t index = 0; index < count; index += lanes) {
        const Register firstResidue = subtractIfAtLeast(load(first + index), firstField.prime);
        const Register secondResidue = subtractIfAtLeast(load(second + index), secondField.prime);
        const Register thirdResidue = subtractIfAtLeast(load(third + index), thirdField.prime);
        const Register firstInSecond = subtractIfAtLeast(subtractIfAtLeast(firstResidue, secondField.twicePrime), secondField.prime);
        const Register secondDigit = subtractIfAtLeast(multiplyBy(inverseOfFirst, subtractModulo(secondResidue, firstInSecond, secondField.prime), secondField), secondField.prime);
        const Register firstTwo = add(firstResidue, multiplyBy(firstInThird, secondDigit, thirdField));
        const Register firstTwoInThird = subtractIfAtLeast(subtractIfAtLeast(firstTwo, thirdField.twicePrime), thirdField.prime);
        const Register thirdDigit = subtractIfAtLeast(multiplyBy(inverseOfFirstTwo, subtractModulo(thirdResidue, firstTwoInThird, thirdField.prime), thirdField), thirdField.prime);
        store(first + index, firstResidue);
        store(second + index, secondDigit);
        store(third + index, thirdDigit);
    }
}

constexpr VectorLoops loops{
    lanes,
    smallestRing,
    multiplyInRing<false>,
    multiplyInRing<true>,
    splitColumnsInFour,
    splitColumnsInTwo,
    joinColumnsOfFour,
    joinColumnsOfTwo,
    joinColumnsOfFourScaled,
    joinColumnsOfTwoScaled,
    multiplyRoots,
    addCoefficients,
    subtractCoefficients,
    joinTwoPartsAndOne,
    joinFourPartsAndOne,
    joinFourPartsAndThree,
    computeGarnerDigits,
};
