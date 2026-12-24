#!/usr/bin/env python3
"""Writes tests/data/RationalOperations.txt: exact references for Rational.

The oracle is independent of the C++ code:
  - arithmetic: fractions.Fraction;
  - decimal expansions: long division with cycle detection on the remainders, on purpose another algorithm than the
    multiplicative order of 10;
  - periods of large denominators: the order of 10 computed in Python.

Fields separated by spaces, "-" for an empty text:
    ADD a b result   SUB   MUL   DIV   REM          (a, b, result: "n/d" or "n")
    CMP a b -1|0|1
    FINITE f 0|1                                    (finite decimal expansion?)
    FIXED f places result                           (truncated toward zero, exact places)
    FLOAT f digits result                           (quotient truncated to N significant digits)
    PATTERN f negative(0|1) integer prefix block    (the expansion: prefix and repeating block)
    NOTATION f notation                             ("0.1(6)")
    PARSE text f                                    (reading "0.(3)", "1.5/3", "12"...)
    PERIOD f length                                 (period only, large denominators)

Usage: python3 tests/tools/GenerateRationalOperations.py [seed]
"""
import random
import sys
from decimal import Context, Decimal, ROUND_DOWN
from fractions import Fraction

SEED = int(sys.argv[1]) if len(sys.argv) > 1 else 20260108
rng = random.Random(SEED)
lines = []


def emit(*fields):
    lines.append(" ".join(str(x) for x in fields))


def text(f):
    return str(f)  # "n/d" or "n", the sign on the numerator


def truncated(f):
    return int(f)  # toward zero


def expansion(f):
    """(negative, integer, prefix, block) by long division with cycle detection."""
    negative = f < 0
    n, d = abs(f.numerator), f.denominator
    integer, remainder = divmod(n, d)
    digits, seen = [], {}
    while remainder != 0 and remainder not in seen:
        seen[remainder] = len(digits)
        remainder *= 10
        digits.append(str(remainder // d))
        remainder %= d
    if remainder == 0:
        return negative, str(integer), "".join(digits), ""
    start = seen[remainder]
    return negative, str(integer), "".join(digits[:start]), "".join(digits[start:])


def notation(f):
    negative, integer, prefix, period = expansion(f)
    sign = "-" if negative else ""
    if period:
        return f"{sign}{integer}.{prefix}({period})"
    return f"{sign}{integer}" + (f".{prefix}" if prefix else "")


def fixed(f, places):
    scaled = abs(f.numerator) * 10 ** places // f.denominator
    digits = str(scaled).rjust(places + 1, "0")
    body = digits if places == 0 else digits[:-places] + "." + digits[-places:]
    return ("-" if f < 0 and scaled != 0 else "") + body


def float_truncated(f, digits):
    ctx = Context(prec=digits, rounding=ROUND_DOWN, Emax=10 ** 12, Emin=-10 ** 12)
    value = ctx.divide(Decimal(f.numerator), Decimal(f.denominator))
    if value == 0:
        return "0"
    return format(value.normalize(Context(prec=10 ** 6)), "f")


# Multiplicative order of 10, for PERIOD

def factor(n):
    result, d = {}, 2
    while d * d <= n:
        while n % d == 0:
            result[d] = result.get(d, 0) + 1
            n //= d
        d += 1 if d == 2 else 2
    if n > 1:
        result[n] = result.get(n, 0) + 1
    return result


def order_of_ten(m):
    phi = 1
    for p, e in factor(m).items():
        phi *= p ** (e - 1) * (p - 1)
    order = phi
    for q in factor(phi):
        while order % q == 0 and pow(10, order // q, m) == 1:
            order //= q
    return order


def is_finite(f):
    d = f.denominator
    while d % 2 == 0:
        d //= 2
    while d % 5 == 0:
        d //= 5
    return d == 1


def period_of(f):
    d = f.denominator
    while d % 2 == 0:
        d //= 2
    while d % 5 == 0:
        d //= 5
    return 0 if d == 1 else order_of_ten(d)


# Operands

SMALL_DENOMINATORS = [1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 12, 13, 14, 15, 16, 17, 21, 22, 25, 27, 30, 33, 35, 36, 49, 60, 63, 77, 81, 90, 99, 101, 111, 120, 125, 143, 180, 360, 999, 1001]


def random_fraction(max_digits=25, small=False):
    if small or rng.random() < 0.35:
        denominator = rng.choice(SMALL_DENOMINATORS) * rng.choice([1, 1, 1, 2, 3, 7, 10, 25])
        numerator = rng.randint(0, 10 ** rng.randint(1, max(2, max_digits // 2)))
    else:
        numerator = rng.randint(0, 10 ** rng.randint(1, max_digits))
        denominator = rng.randint(1, 10 ** rng.randint(1, max_digits))
    if rng.random() < 0.4:
        numerator = -numerator
    return Fraction(numerator, denominator)


def bounded_period_fraction():
    """A fraction whose period stays below about 2000 digits, so that the block can be written."""
    m = rng.choice([x for x in range(3, 2500) if x % 2 and x % 5])
    two, five = rng.randint(0, 6), rng.randint(0, 4)
    denominator = m * 2 ** two * 5 ** five
    numerator = rng.randint(1, denominator * rng.choice([1, 1, 5, 50]))
    if rng.random() < 0.4:
        numerator = -numerator
    return Fraction(numerator, denominator)


# Cases

for _ in range(1500):
    a = random_fraction(rng.choice([6, 12, 25, 40]))
    b = random_fraction(rng.choice([6, 12, 25, 40]), small=rng.random() < 0.4)
    emit("ADD", text(a), text(b), text(a + b))
    emit("SUB", text(a), text(b), text(a - b))
    emit("MUL", text(a), text(b), text(a * b))
    emit("CMP", text(a), text(b), (a > b) - (a < b))
    if b != 0:
        emit("DIV", text(a), text(b), text(a / b))
        quotient = truncated(a / b)
        emit("REM", text(a), text(b), text(a - b * quotient))

for _ in range(600):
    f = random_fraction(rng.choice([6, 15, 30]))
    places = rng.choice([0, 1, 2, 5, 9, 10, 18, 30, 60, 200])
    emit("FIXED", text(f), places, fixed(f, places))
    digits = rng.choice([1, 5, 9, 18, 50, 120])
    emit("FLOAT", text(f), digits, float_truncated(f, digits))
    emit("FINITE", text(f), int(is_finite(f)))

for _ in range(1200):
    f = bounded_period_fraction() if rng.random() < 0.85 else random_fraction(8, small=True)
    negative, integer, prefix, period = expansion(f)
    emit("PATTERN", text(f), int(negative), integer, prefix or "-", period or "-")
    emit("NOTATION", text(f), notation(f))
    # The notation must read back as the same fraction.
    emit("PARSE", notation(f), text(f))

# Decimals and fractions written in various forms
for raw in ["12", "-7", "1.25", "-0.5", "1e-3", "2.5e2", "3/4", "-3/4", "1.5/3", "6/3", "0.(3)", "-0.(3)", "0.1(6)", "1.2(34)", "12.(9)",
            "0.(9)", "0.(142857)", "0.0(3)", ".(1)", "3.(0)", "-12.5(45)", "1/3", "22/7", "100/8"]:
    value = None
    if "(" in raw:
        sign = -1 if raw.startswith("-") else 1
        body = raw.lstrip("+-")
        integer, rest = body.split(".")
        prefix, period = rest.rstrip(")").split("(")
        integer = integer or "0"
        base = Fraction(int(integer + prefix), 10 ** len(prefix)) if prefix else Fraction(int(integer))
        tail = Fraction(int(period), (10 ** len(period) - 1) * 10 ** len(prefix))
        value = sign * (base + tail)
    elif "/" in raw:
        num, den = raw.split("/")
        value = Fraction(num) / Fraction(den)
    else:
        value = Fraction(Decimal(raw))
    emit("PARSE", raw, text(value))

# Periods of large denominators, too long to write out: length only
primes = [1000000007, 998244353, 999999937, 9999999967, 1000003, 999983, 7919, 104729, 15485863, 2038074743, 4294967291]
for m in primes:
    emit("PERIOD", f"1/{m}", order_of_ten(m))
for _ in range(150):
    m = rng.randint(3, 10 ** rng.randint(4, 10))
    f = Fraction(rng.randint(1, m), m)
    emit("PERIOD", text(f), period_of(f))
for p, q in [(1000003, 999983), (15485863, 104729), (2038074743, 7919), (999999937, 1000003)]:
    emit("PERIOD", f"1/{p * q}", order_of_ten(p * q))

with open("tests/data/RationalOperations.txt", "w", encoding="utf-8") as out:
    out.write(f"# Rational references written by tests/tools/GenerateRationalOperations.py (seed {SEED}).\n")
    out.write("\n".join(lines) + "\n")
print(f"{len(lines)} cases written to tests/data/RationalOperations.txt")
