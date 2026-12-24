#!/usr/bin/env python3
"""Writes tests/data/DecimalOperations.txt: exact references for Decimal and Integer.

The oracle is independent of the C++ code: Python's decimal module (a huge precision with the Inexact trap, so that
every result is exact) and Python's integers.

One case per line, fields separated by spaces:
    ADD a b result            SUB a b result           MUL a b result
    DIV a b precision result  (quotient truncated toward zero to `precision` significant digits)
    IDIV a b result           (integers only, quotient truncated toward zero)
    MOD a b result            (remainder with the sign of a, decimal operands allowed)
    CMP a b -1|0|1
    ROUND a p result          TRUNK a p result         TRUNKABOVE a p result
    SCI a result              (scientific notation)
    TERM a 0|1                (reciprocalHasFiniteExpansion)

Usage: python3 tests/tools/GenerateDecimalOperations.py [seed]   (default 20260105)
"""
import random
import sys
from decimal import (Context, Decimal, Inexact, ROUND_DOWN, ROUND_HALF_UP)

SEED = int(sys.argv[1]) if len(sys.argv) > 1 else 20260105
rng = random.Random(SEED)

EXACT = Context(prec=2_000_000, Emax=10**15, Emin=-10**15, traps=[Inexact])
# The context of the roundings, where inexact results are intended.
LOSSY = Context(prec=2_000_000, Emax=10**15, Emin=-10**15, traps=[])


def dec(text):
    return Decimal(text)


def fmt(d):
    """Canonical standard text: no useless zeros, never "-0", never an exponent."""
    if d == 0:
        return "0"
    d = d.normalize(EXACT)
    s = format(d, "f")
    return s


def sci(d):
    if d == 0:
        return "0e0"
    d = d.normalize(EXACT)
    sign, digits, exp = d.as_tuple()
    ds = "".join(map(str, digits))
    mant = ds[0] + ("." + ds[1:] if len(ds) > 1 else "")
    return ("-" if sign else "") + mant + "e" + str(exp + len(ds) - 1)


def terminating(d):
    if d == 0:
        return True
    _, digits, _ = d.normalize(EXACT).as_tuple()
    m = int("".join(map(str, digits)))
    for p in (2, 5):
        while m % p == 0:
            m //= p
    return m == 1


# ---------------------------------------------------------------------------
# Numbers, as text of various forms
# ---------------------------------------------------------------------------

def rand_digits(n, style):
    if style == "uniform":
        return "".join(rng.choice("0123456789") for _ in range(n))
    if style == "nines":
        return "".join(rng.choice("9999999990") for _ in range(n))
    if style == "binary":
        return "".join(rng.choice("01") for _ in range(n))
    if style == "sparse":
        return "".join(rng.choice("0000000001") for _ in range(n))
    return "".join(rng.choice("0123456789") for _ in range(n))


def gen_number(max_len=40, allow_exp=True, integer_only=False):
    kind = rng.random()
    if kind < 0.07:  # puissances de dix ± 1
        k = rng.randint(0, 60)
        base = 10 ** k
        v = base + rng.choice([-1, 0, 1])
        text = str(v)
        if not integer_only and rng.random() < 0.5:
            text = text + "e" + str(-rng.randint(0, 80))
        if rng.random() < 0.5 and v != 0:
            text = "-" + text
        return text
    style = rng.choice(["uniform", "nines", "binary", "sparse", "uniform"])
    n = rng.randint(1, max_len)
    ds = rand_digits(n, style)
    if integer_only:
        text = ds
    else:
        dot = rng.randint(0, n)
        text = ds[:dot] + ("." + ds[dot:] if rng.random() < 0.85 else "")
        if text.startswith("."):
            text = "0" + text if rng.random() < 0.5 else text
        if text in ("", "."):
            text = "0"
        if allow_exp and rng.random() < 0.15:
            text += rng.choice("eE") + str(rng.randint(-45, 45))
    if rng.random() < 0.4:
        text = "-" + text
    return text


def big_number(n):
    return gen_number(max_len=n, allow_exp=False)


# ---------------------------------------------------------------------------
# Cases
# ---------------------------------------------------------------------------

lines = []


def emit(*fields):
    lines.append(" ".join(str(f) for f in fields))


def add_arith(count, max_len):
    for _ in range(count):
        a, b = gen_number(max_len), gen_number(max_len)
        da, db = dec(a), dec(b)
        emit("ADD", a, b, fmt(EXACT.add(da, db)))
        emit("SUB", a, b, fmt(EXACT.subtract(da, db)))
        emit("MUL", a, b, fmt(EXACT.multiply(da, db)))
        emit("CMP", a, b, (da > db) - (da < db))


def add_division(count, max_len):
    for _ in range(count):
        a, b = gen_number(max_len), gen_number(max_len)
        if dec(b) == 0:
            continue
        p = rng.choice([1, 2, 5, 9, 10, 18, 19, 27, 50, 50, 50, 100, 250])
        ctx = Context(prec=p, rounding=ROUND_DOWN, Emax=10**15, Emin=-10**15)
        emit("DIV", a, b, p, fmt(ctx.divide(dec(a), dec(b))))


def add_integer_division(count, max_len):
    for _ in range(count):
        a, b = gen_number(max_len, integer_only=True), gen_number(rng.randint(1, max_len), integer_only=True)
        if int(b) == 0:
            continue
        ia, ib = int(a), int(b)
        qq = abs(ia) // abs(ib)
        if (ia < 0) != (ib < 0):
            qq = -qq
        emit("IDIV", a, b, qq)
        rr = ia - qq * ib
        emit("MOD", a, b, rr)


def add_decimal_mod(count, max_len):
    for _ in range(count):
        a, b = gen_number(max_len, allow_exp=False), gen_number(max_len, allow_exp=False)
        da, db = dec(a), dec(b)
        if db == 0:
            continue
        q = EXACT.divide_int(da, db)       # integer division truncated toward zero
        r = EXACT.subtract(da, EXACT.multiply(q, db))
        emit("MOD", a, b, fmt(r))


def add_rounding(count, max_len):
    for _ in range(count):
        a = gen_number(max_len, allow_exp=False)
        d = dec(a)
        p = rng.randint(-25, 25)
        quantum = Decimal(1).scaleb(p)
        emit("ROUND", a, p, fmt(d.quantize(quantum, rounding=ROUND_HALF_UP, context=LOSSY)))
        t = d.quantize(quantum, rounding=ROUND_DOWN, context=LOSSY)
        emit("TRUNK", a, p, fmt(t))
        emit("TRUNKABOVE", a, p, fmt(EXACT.subtract(d, t)))


def add_format_and_terminating(count, max_len):
    for _ in range(count):
        a = gen_number(max_len)
        d = dec(a)
        emit("SCI", a, sci(d))
        emit("TERM", a, int(terminating(d)))
    # mantissas 2^i 5^j (finite reciprocals) and their neighbours
    for _ in range(count // 4):
        i, j = rng.randint(0, 120), rng.randint(0, 80)
        m = 2 ** i * 5 ** j
        e = -rng.randint(0, 100)
        for v in (m, m * 3, m + 1):
            a = f"{v}e{e}"
            emit("TERM", a, int(terminating(dec(a))))


add_arith(1500, 30)
add_arith(500, 120)
add_arith(25, 1000)
add_division(900, 30)
add_division(200, 150)
add_division(30, 800)
add_integer_division(500, 60)
add_integer_division(80, 600)
add_decimal_mod(300, 30)
add_rounding(500, 40)
add_format_and_terminating(500, 60)

# Fixed adversarial cases: carries, chunk boundaries, large powers
for k in (1, 8, 9, 10, 17, 18, 19, 27, 100, 511 * 9, 512 * 9, 513 * 9):
    n9 = "9" * k
    one = "1"
    emit("ADD", n9, one, fmt(EXACT.add(dec(n9), dec(one))))
    emit("SUB", "1" + "0" * k, one, fmt(EXACT.subtract(dec("1" + "0" * k), dec(one))))
    emit("MUL", n9, n9, fmt(EXACT.multiply(dec(n9), dec(n9))))
    z = "0." + "0" * (k - 1) + "1"
    emit("ADD", "1", z, fmt(EXACT.add(dec("1"), dec(z))))
    emit("SUB", "1", z, fmt(EXACT.subtract(dec("1"), dec(z))))

with open("tests/data/DecimalOperations.txt", "w", encoding="utf-8") as f:
    f.write(f"# References written by tests/tools/GenerateDecimalOperations.py (seed {SEED}).\n")
    f.write("\n".join(lines) + "\n")
print(f"{len(lines)} cases written to tests/data/DecimalOperations.txt (seed {SEED})")
