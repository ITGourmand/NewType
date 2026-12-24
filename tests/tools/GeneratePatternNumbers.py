#!/usr/bin/env python3
"""Generates tests/data/PatternNumbers.txt: exact references for PatternNumber.

A pattern number is written as a "spec":   [+|-] INTEGER_RUNS | FRACTION_RUNS
where each side is a comma-separated list of runs "cycle*repetitions" in reading order,
for example   -9*5,12*3|45*2   is  -99999121212.4545.

The oracle expands the runs into ordinary integers and uses fractions.Fraction, so it knows
nothing about the run-based algorithms of the C++ code.

Line formats (fields separated by spaces):
    ADD specA specB expected          SUB specA specB expected          CMP specA specB -1|0|1
    SHIFT spec exponent expected      (multiplication by 10^exponent)
    MUL spec multiplier expected      DIV spec divisor expectedTextPrefix
    INTPART spec expected             LOWDIGITS spec digitCount expected
DIV compares the first 160 characters of the text, because the quotient may have an infinite tail.

Usage: python3 tests/tools/GeneratePatternNumbers.py [seed]
"""
import random
import sys
from fractions import Fraction

SEED = int(sys.argv[1]) if len(sys.argv) > 1 else 20260110
rng = random.Random(SEED)
TEXT_PREFIX_LENGTH = 160


def expand(runs):
    return "".join(cycle * repetitions for cycle, repetitions in runs)


def value_of(spec_parts):
    negative, integer_runs, fraction_runs = spec_parts
    integer_digits = expand(integer_runs) or "0"
    fraction_digits = expand(fraction_runs)
    value = Fraction(int(integer_digits))
    if fraction_digits:
        value += Fraction(int(fraction_digits), 10 ** len(fraction_digits))
    return -value if negative else value


def spec_text(spec_parts):
    negative, integer_runs, fraction_runs = spec_parts
    runs_text = lambda runs: ",".join(f"{cycle}*{repetitions}" for cycle, repetitions in runs)
    return ("-" if negative else "+") + runs_text(integer_runs) + "|" + runs_text(fraction_runs)


def random_runs(max_runs):
    runs = []
    for _ in range(rng.randint(0, max_runs)):
        cycle = "".join(rng.choice("0123456789999") for _ in range(rng.randint(1, 6)))
        runs.append((cycle, rng.randint(1, 30)))
    return runs


def random_spec():
    return rng.random() < 0.4, random_runs(4), random_runs(2) if rng.random() < 0.5 else []


def finite_text(value):
    """Canonical finite decimal text, like PatternNumber::toString."""
    if value == 0:
        return "0"
    negative = value < 0
    value = abs(value)
    scale = 1
    while (value * scale).denominator != 1:
        scale *= 10
    digits = str(int(value * scale))
    if scale == 1:
        body = digits
    else:
        places = len(str(scale)) - 1
        digits = digits.rjust(places + 1, "0")
        body = digits[:-places] + "." + digits[-places:]
    return ("-" if negative else "") + body


def expansion_text_prefix(value, limit):
    negative = value < 0
    numerator, denominator = abs(value.numerator), value.denominator
    integer, remainder = divmod(numerator, denominator)
    text = ("-" if negative and value != 0 else "") + str(integer)
    if remainder == 0:
        return text[:limit]
    text += "."
    while remainder != 0 and len(text) < limit:
        remainder *= 10
        text += str(remainder // denominator)
        remainder %= denominator
    return text[:limit]


lines = []
for _ in range(900):
    a, b = random_spec(), random_spec()
    va, vb = value_of(a), value_of(b)
    lines.append(f"ADD {spec_text(a)} {spec_text(b)} {finite_text(va + vb)}")
    lines.append(f"SUB {spec_text(a)} {spec_text(b)} {finite_text(va - vb)}")
    lines.append(f"CMP {spec_text(a)} {spec_text(b)} {(va > vb) - (va < vb)}")

for _ in range(350):
    spec = random_spec()
    value = value_of(spec)
    exponent = rng.randint(-40, 40)
    lines.append(f"SHIFT {spec_text(spec)} {exponent} {finite_text(value * Fraction(10) ** exponent)}")
    multiplier = rng.choice([0, 1, 2, 3, 7, 9, 11, 99, 101, 999, 4096, 65537, 1000000])
    lines.append(f"MUL {spec_text(spec)} {multiplier} {finite_text(value * multiplier)}")
    divisor = rng.choice([1, 2, 3, 4, 6, 7, 9, 11, 12, 13, 17, 37, 81, 97, 101, 128, 999, 1001, 7919])
    lines.append(f"DIV {spec_text(spec)} {divisor} {expansion_text_prefix(value / divisor, TEXT_PREFIX_LENGTH)}")
    lines.append(f"INTPART {spec_text(spec)} {finite_text(Fraction(int(value)))}")
    digit_count = rng.randint(0, 40)
    lines.append(f"LOWDIGITS {spec_text(spec)} {digit_count} {finite_text(Fraction(abs(int(value)) % 10 ** digit_count))}")

# Classic recipes: all nines, repunits, powers of ten and their neighbours
for exponent in (1, 2, 5, 9, 10, 18, 19, 27, 40, 100):
    nines = Fraction(10 ** exponent - 1)
    spec_nines = f"+9*{exponent}|"
    lines.append(f"DIV {spec_nines} 9 {expansion_text_prefix(nines / 9, TEXT_PREFIX_LENGTH)}")
    lines.append(f"DIV {spec_nines} 7 {expansion_text_prefix(nines / 7, TEXT_PREFIX_LENGTH)}")
    lines.append(f"MUL {spec_nines} 7 {finite_text(nines * 7)}")
    lines.append(f"ADD {spec_nines} +1*1| {finite_text(nines + 1)}")

with open("tests/data/PatternNumbers.txt", "w", encoding="utf-8") as output:
    output.write(f"# PatternNumber references generated by tests/tools/GeneratePatternNumbers.py (seed {SEED}).\n")
    output.write("\n".join(lines) + "\n")
print(f"{len(lines)} cases written to tests/data/PatternNumbers.txt")
