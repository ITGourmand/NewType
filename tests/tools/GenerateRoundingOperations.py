#!/usr/bin/env python3
"""Writes tests/data/RoundingOperations.txt: correctly rounded references for every rounding mode.

The oracle is independent of the C++ code: Python's fractions, with the rounding rule written out on the exact
remainder.

One case per line, fields separated by spaces:
    ROUND value mode kind count result
    DIV dividend divisor mode kind count result
kind is S (count significant digits) or P (count digits after the point, negative counts round to tens, hundreds...).

Usage: python3 tests/tools/GenerateRoundingOperations.py [seed]   (default 20261212)
"""
import random
import sys
from fractions import Fraction

SEED = int(sys.argv[1]) if len(sys.argv) > 1 else 20261212
rng = random.Random(SEED)

MODES = ["HalfEven", "HalfAwayFromZero", "HalfTowardZero", "TowardZero", "AwayFromZero", "Floor", "Ceiling"]


def rounded_integer(scaled, mode):
    """The integer that `mode` picks for the exact fraction `scaled`."""
    floor = scaled.numerator // scaled.denominator
    remainder = scaled - floor
    if remainder == 0:
        return floor
    negative = scaled < 0
    if mode == "Floor":
        return floor
    if mode == "Ceiling":
        return floor + 1
    if mode == "TowardZero":
        return floor + 1 if negative else floor
    if mode == "AwayFromZero":
        return floor if negative else floor + 1
    half = Fraction(1, 2)
    if remainder > half:
        return floor + 1
    if remainder < half:
        return floor
    if mode == "HalfEven":
        return floor if floor % 2 == 0 else floor + 1
    if mode == "HalfAwayFromZero":
        return floor if negative else floor + 1
    return floor + 1 if negative else floor


def leading_exponent(value):
    """e with 10^e <= |value| < 10^(e+1)."""
    value = abs(value)
    exponent = len(str(value.numerator)) - len(str(value.denominator))
    while Fraction(10) ** exponent > value:
        exponent -= 1
    while Fraction(10) ** (exponent + 1) <= value:
        exponent += 1
    return exponent


def plain_text(integer, places):
    """integer / 10^places without useless zeros, never "-0"."""
    if integer == 0:
        return "0"
    sign = "-" if integer < 0 else ""
    digits = str(abs(integer))
    if places <= 0:
        return sign + digits + "0" * (-places)
    digits = digits.rjust(places + 1, "0")
    whole, fraction = digits[:-places], digits[-places:].rstrip("0")
    return sign + whole + ("." + fraction if fraction else "")


def rounded_text(value, mode, kind, count):
    if value == 0:
        return "0"
    places = count if kind == "P" else count - 1 - leading_exponent(value)
    return plain_text(rounded_integer(value * Fraction(10) ** places, mode), places)


def random_digits(length):
    style = rng.choice(["uniform", "nines", "zeros", "fives", "uniform"])
    if style == "nines":
        return "".join(rng.choice("99999998") for _ in range(length))
    if style == "zeros":
        return rng.choice("123456789") + "".join(rng.choice("00000001") for _ in range(length - 1))
    if style == "fives":
        return rng.choice("123456789") + "".join(rng.choice("0055555") for _ in range(length - 1))
    return rng.choice("123456789") + "".join(rng.choice("0123456789") for _ in range(length - 1))


def random_decimal_text(max_digits=40, max_exponent=25):
    digits = random_digits(rng.randint(1, max_digits))
    exponent = rng.randint(-max_exponent, max_exponent)
    sign = "-" if rng.random() < 0.4 else ""
    form = rng.random()
    if form < 0.5 and -len(digits) < exponent < 0:
        return sign + digits[:exponent] + "." + digits[exponent:]
    return f"{sign}{digits}e{exponent}"


def random_precision(value=None):
    if rng.random() < 0.5:
        return "S", rng.choice([1, 1, 2, 3, 5, 9, 17, 18, 19, 36, 37, 50]) if rng.random() < 0.5 else rng.randint(1, 45)
    places = rng.randint(-6, 45)
    if value is not None and value != 0 and rng.random() < 0.5:
        # Around the digits of the value, where the rounding has something to do.
        places = -leading_exponent(value) + rng.randint(-3, 30)
    return "P", places


lines = []


def emit_round(text):
    value = Fraction(text)
    kind, count = random_precision(value)
    for mode in MODES:
        lines.append(f"ROUND {text} {mode} {kind} {count} {rounded_text(value, mode, kind, count)}")


def emit_div(dividend, divisor):
    value = Fraction(dividend) / Fraction(divisor)
    kind, count = random_precision(value)
    for mode in MODES:
        lines.append(f"DIV {dividend} {divisor} {mode} {kind} {count} {rounded_text(value, mode, kind, count)}")


# Values written by hand: ties, carries through nines, values below the last place.
for text in ["0.5", "1.5", "2.5", "-0.5", "-1.5", "-2.5", "0.125", "0.135", "9.995", "99.5", "0.0005", "-0.0005", "999999.5",
             "1e-30", "-1e-30", "5e-1", "4.9999999999999999999999999999", "5.0000000000000000000000000001", "1e30",
             "123456789012345678.5", "999999999999999999.5", "999999999999999999999999999999999999.5", "0.049", "0.05", "0.051"]:
    for kind, count in [("P", 0), ("P", 1), ("P", 2), ("P", 3), ("P", -1), ("S", 1), ("S", 2), ("S", 3), ("S", 18), ("S", 19)]:
        value = Fraction(text)
        for mode in MODES:
            lines.append(f"ROUND {text} {mode} {kind} {count} {rounded_text(value, mode, kind, count)}")

for _ in range(450):
    emit_round(random_decimal_text())

for dividend, divisor in [("1", "3"), ("2", "3"), ("-1", "3"), ("1", "8"), ("5", "2"), ("1", "2"), ("-1", "2"), ("3", "2"), ("1", "7"),
                          ("10", "4"), ("1", "400"), ("1", "1e20"), ("-1", "1e20"), ("1e20", "3"), ("999999999999999999", "2"),
                          ("1", "999999999999999999"), ("1000000000000000000", "3"), ("7", "-11"), ("1", "6"), ("22", "7")]:
    for kind, count in [("P", 0), ("P", 1), ("P", 5), ("P", 18), ("P", 40), ("P", -1), ("S", 1), ("S", 2), ("S", 17), ("S", 18), ("S", 19), ("S", 40)]:
        value = Fraction(dividend) / Fraction(divisor)
        for mode in MODES:
            lines.append(f"DIV {dividend} {divisor} {mode} {kind} {count} {rounded_text(value, mode, kind, count)}")

for _ in range(350):
    emit_div(random_decimal_text(), random_decimal_text())

# Exact ties and their neighbours: dividend = divisor * (digits ending with 5).
for _ in range(150):
    divisor_text = random_decimal_text(20, 10)
    quotient_digits = random_digits(rng.randint(1, 20)) + "5"
    quotient = Fraction(int(quotient_digits)) / Fraction(10) ** rng.randint(0, 25)
    dividend = quotient * Fraction(divisor_text)
    shift = len(str(dividend.denominator)) + 5
    for nudge in (0, 1, -1):
        scaled = dividend * Fraction(10) ** shift + nudge
        if scaled.denominator != 1 or scaled == 0:
            continue
        dividend_text = f"{scaled.numerator}e{-shift}"
        value = Fraction(dividend_text) / Fraction(divisor_text)
        exponent = leading_exponent(value)
        kind = rng.choice(["S", "P"])
        count = len(quotient_digits) - 1 if kind == "S" else len(quotient_digits) - 2 - leading_exponent(quotient)
        if kind == "S" and count < 1:
            kind, count = "P", -exponent
        for mode in MODES:
            lines.append(f"DIV {dividend_text} {divisor_text} {mode} {kind} {count} {rounded_text(value, mode, kind, count)}")

print(f"# Correctly rounded references written by tests/tools/GenerateRoundingOperations.py (seed {SEED}).")
print("\n".join(lines))
