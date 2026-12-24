#!/usr/bin/env python3
"""Writes tests/data/RealExpressions.txt: random expressions of the calculator language whose value is an exact real
number, with their value to 60 decimal places computed by mpmath with 160 digits.

One "value<TAB>expression" per line. The expressions mix fractions, decimals, pi, e, roots, powers, exponentials,
logarithms, the trigonometric and hyperbolic functions and their inverses, and patterns that simplify exactly
(sin(pi/6), sqrt(8), exp(ln(3)), ln(e^5)).

Usage: python3 tests/tools/GenerateRealExpressions.py [seed]   (default 20261214)
"""
import random
import sys
from decimal import Decimal, getcontext
from fractions import Fraction
import mpmath
from mpmath import mp, mpf

SEED = int(sys.argv[1]) if len(sys.argv) > 1 else 20261214
COUNT = 2500
rng = random.Random(SEED)
mp.dps = 160
getcontext().prec = 200
SMALLEST = mpf("1e-4")
LARGEST = mpf("1e9")


class Unsuitable(Exception):
    pass


def usable(value):
    if not mpmath.isfinite(value) or abs(value) > LARGEST:
        raise Unsuitable
    return value


def away_from_zero(value):
    if abs(value) < SMALLEST:
        raise Unsuitable
    return value


def fraction_leaf():
    numerator = rng.randint(1, 30)
    denominator = rng.randint(1, 30)
    return f"{numerator}/{denominator}", mpf(numerator) / denominator


def leaf():
    kind = rng.random()
    if kind < 0.30:
        value = rng.randint(1, 20)
        return str(value), mpf(value)
    if kind < 0.50:
        text, value = fraction_leaf()
        return f"({text})", value
    if kind < 0.65:
        whole = rng.randint(0, 9)
        places = "".join(rng.choice("0123456789") for _ in range(rng.randint(1, 4)))
        text = f"{whole}.{places}"
        return text, mpf(text)
    if kind < 0.80:
        return "pi", mp.pi
    if kind < 0.90:
        return "e", mp.e
    return exact_pattern()


def exact_pattern():
    twelfth = rng.randint(-24, 24)
    tenth = rng.randint(-20, 20)
    base = rng.choice([2, 3, 5, 6, 7, 10, 12])
    small = rng.randint(2, 9)
    patterns = [
        (f"sin({twelfth}pi/12)", lambda: mpmath.sin(twelfth * mp.pi / 12)),
        (f"cos({twelfth}pi/12)", lambda: mpmath.cos(twelfth * mp.pi / 12)),
        (f"sin({tenth}pi/10)", lambda: mpmath.sin(tenth * mp.pi / 10)),
        (f"cos({tenth}pi/10)", lambda: mpmath.cos(tenth * mp.pi / 10)),
        (f"sqrt({base * small * small})", lambda: mpmath.sqrt(base * small * small)),
        (f"cbrt({base * small ** 3})", lambda: mpmath.cbrt(base * small ** 3)),
        (f"exp(ln({base}))", lambda: mpf(base)),
        (f"ln(e^{small})", lambda: mpf(small)),
        (f"exp({small} ln({base}) / 2)", lambda: mpmath.sqrt(mpf(base) ** small)),
        (f"log({base ** small}, {base})", lambda: mpf(small)),
        (f"{base}^(1/{small})", lambda: mpmath.root(base, small)),
        (f"atan(1) / pi", lambda: mpf(1) / 4),
        (f"asin(1/2) + acos(1/2)", lambda: mp.pi / 2),
        (f"sqrt({base}) sqrt({base * small})", lambda: base * mpmath.sqrt(small)),
        (f"1/(sqrt({base}) + {small})", lambda: 1 / (mpmath.sqrt(base) + small)),
        (f"ln({base * small}) - ln({small})", lambda: mpmath.log(base)),
        (f"e^({small}/2) / sqrt(e)", lambda: mpmath.exp(mpf(small - 1) / 2)),
        (f"sinh({small}/7) + cosh({small}/7)", lambda: mpmath.exp(mpf(small) / 7)),
        (f"tan({twelfth}pi/12)" if twelfth % 12 != 6 else "tan(pi/12)", lambda: mpmath.tan((twelfth if twelfth % 12 != 6 else 1) * mp.pi / 12)),
    ]
    text, value = rng.choice(patterns)
    return f"({text})", value()


def unary(depth):
    text, value = expression(depth - 1)
    kind = rng.choice(["sqrt", "cbrt", "exp", "ln", "sin", "cos", "tan", "atan", "asin", "acos", "sinh", "cosh", "tanh", "abs", "square",
                       "cube", "inverse", "negate", "root", "power", "log2", "log10"])
    if kind == "sqrt":
        return f"sqrt(abs({text}) + 1/3)", mpmath.sqrt(abs(value) + mpf(1) / 3)
    if kind == "cbrt":
        return f"cbrt(abs({text}) + 2)", mpmath.cbrt(abs(value) + 2)
    if kind == "exp":
        if abs(value) > 18:
            raise Unsuitable
        return f"exp({text})", mpmath.exp(value)
    if kind == "ln":
        return f"ln(abs({text}) + 1/7)", mpmath.log(abs(value) + mpf(1) / 7)
    if kind == "log2":
        return f"log2(abs({text}) + 3/5)", mpmath.log(abs(value) + mpf(3) / 5, 2)
    if kind == "log10":
        return f"log10(abs({text}) + 3/5)", mpmath.log10(abs(value) + mpf(3) / 5)
    if kind == "sin":
        return f"sin({text})", mpmath.sin(value)
    if kind == "cos":
        return f"cos({text})", mpmath.cos(value)
    if kind == "tan":
        away_from_zero(mpmath.cos(value))
        return f"tan({text})", mpmath.tan(value)
    if kind == "atan":
        return f"atan({text})", mpmath.atan(value)
    if kind in ("asin", "acos"):
        argument = value / (abs(value) + 1)
        function = mpmath.asin if kind == "asin" else mpmath.acos
        return f"{kind}(({text}) / (abs({text}) + 1))", function(argument)
    if kind in ("sinh", "cosh"):
        if abs(value) > 18:
            raise Unsuitable
        return f"{kind}({text})", (mpmath.sinh if kind == "sinh" else mpmath.cosh)(value)
    if kind == "tanh":
        if abs(value) > 18:
            raise Unsuitable
        return f"tanh({text})", mpmath.tanh(value)
    if kind == "abs":
        return f"abs({text})", abs(value)
    if kind == "square":
        return f"({text})^2", value * value
    if kind == "cube":
        return f"({text})^3", value ** 3
    if kind == "inverse":
        return f"1/({text})", 1 / away_from_zero(value)
    if kind == "negate":
        return f"-({text})", -value
    if kind == "root":
        degree = rng.randint(2, 7)
        return f"root(abs({text}) + 1, {degree})", mpmath.root(abs(value) + 1, degree)
    numerator = rng.randint(-5, 5)
    denominator = rng.randint(2, 5)
    base = abs(value) + mpf(1) / 2
    return f"(abs({text}) + 1/2)^({numerator}/{denominator})", base ** (mpf(numerator) / denominator)


def binary(depth):
    left_text, left = expression(depth - 1)
    right_text, right = expression(depth - 1)
    operator = rng.choice("++--**//")
    if operator == "+":
        return f"{left_text} + {right_text}", left + right
    if operator == "-":
        return f"{left_text} - ({right_text})", left - right
    if operator == "*":
        return f"({left_text}) * ({right_text})", left * right
    return f"({left_text}) / ({right_text})", left / away_from_zero(right)


def expression(depth):
    if depth == 0 or rng.random() < 0.15:
        text, value = leaf()
    elif rng.random() < 0.5:
        text, value = unary(depth)
    else:
        text, value = binary(depth)
    return text, usable(value)


def places(value):
    rounded = Decimal(mpmath.nstr(value, 150, strip_zeros=False)).quantize(Decimal(1).scaleb(-60))
    return format(rounded, "f")


lines = []
seen = set()
while len(lines) < COUNT:
    try:
        text, value = expression(rng.randint(1, 4))
    except (Unsuitable, ZeroDivisionError, ValueError):
        continue
    if text in seen or len(text) > 400:
        continue
    seen.add(text)
    lines.append(f"{places(value)}\t{text}")

with open("tests/data/RealExpressions.txt", "w", encoding="utf-8") as output:
    output.write(f"# Generated by tests/tools/GenerateRealExpressions.py, seed {SEED}: value to 60 places <TAB> expression.\n")
    output.write("\n".join(lines) + "\n")
print(f"{len(lines)} expressions")
