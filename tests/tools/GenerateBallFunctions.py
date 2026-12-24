#!/usr/bin/env python3
"""Writes tests/data/BallFunctions.txt: mpmath references with 130 significant digits for the functions on balls.

One "FUNCTION argument reference" per line; pi takes "-" as its argument, root3 and root7 are the cube and the
seventh roots.

Usage: python3 tests/tools/GenerateBallFunctions.py [seed]   (default 20261213)
"""
import random
import sys
import mpmath
from mpmath import mp, mpf

SEED = int(sys.argv[1]) if len(sys.argv) > 1 else 20261213
rng = random.Random(SEED)
mp.dps = 190
DIGITS = 130
lines = []


def emit(name, argument, value):
    lines.append(f"{name} {argument} {mpmath.nstr(value, DIGITS, strip_zeros=False, min_fixed=0, max_fixed=0)}")


def random_argument(low_exponent, high_exponent, signed=False):
    digits = rng.choice("123456789") + "".join(rng.choice("0123456789") for _ in range(rng.randint(0, 24)))
    text = f"{digits[0]}{'.' + digits[1:] if len(digits) > 1 else ''}e{rng.randint(low_exponent, high_exponent)}"
    return "-" + text if signed and rng.random() < 0.5 else text


FUNCTIONS = {
    "exp": mpmath.exp,
    "ln": mpmath.log,
    "sin": mpmath.sin,
    "cos": mpmath.cos,
    "atan": mpmath.atan,
    "sqrt": mpmath.sqrt,
    "root3": lambda x: mpmath.root(x, 3),
    "root7": lambda x: mpmath.root(x, 7),
}

SPECIAL = {
    "exp": ["1", "-1", "0.5", "1e-40", "-1e-40", "100", "-100", "12345.678", "-98765.4321", "1e10", "-1e10", "3e15", "-3e15", "0.693147180559945309417232121458",
            "2.302585092994045684017991454684", "1e-5", "36.7", "709.78", "1e17", "-1e17"],
    "ln": ["2", "10", "0.5", "1.0000001", "0.9999999", "1.000000000000000000000000000001", "0.999999999999999999999999999999", "1e-300", "1e300",
           "123456789", "2.718281828459045235360287471352662497757", "1e1000000", "1e-1000000", "3", "7e100000000000", "99999999999999999999",
           "1.5", "1e1", "9.999999999999", "1.000000000000001e5"],
    "sin": ["1", "-1", "0.5", "1e-30", "3.14159265358979323846264338327950288419716939937510582097494", "100", "1e20", "-1e20", "0.7", "0.8", "1.5707963267948966",
            "6.283185307179586476925286766559", "1e-5", "22", "355", "1e100", "2", "3", "4", "5", "6", "-0.75"],
    "cos": ["1", "-1", "0.5", "1e-30", "1.57079632679489661923132169163975144209858469968755291048747", "100", "1e20", "0.7", "0.8", "3.141592653589793",
            "1e-5", "11", "1e100", "2", "3", "4", "5", "6", "4.71238898038468985769396507491925432629575409906265873146", "-0.75"],
    "atan": ["1", "-1", "0.5", "1e-30", "1e30", "-1e30", "0.99999", "1.00001", "100", "0.01", "2", "0.41421356237309504880168872420969807856967", "1e-5", "57.29"],
    "sqrt": ["2", "3", "4", "0.25", "10", "1e-30", "1e31", "123456789.987654321", "0.000001", "99999999999999999999999999999999999999.99", "1e1000000001", "2e-999999999"],
    "root3": ["2", "8", "27", "0.001", "10", "1e300", "1e-300", "123456789"],
    "root7": ["2", "128", "0.5", "1e70", "1e-70", "98765.4321"],
}

for name, arguments in SPECIAL.items():
    for argument in arguments:
        emit(name, argument, FUNCTIONS[name](mpf(argument)))

for _ in range(40):
    emit("exp", a := random_argument(-20, 4, True), mpmath.exp(mpf(a)))
    emit("ln", a := random_argument(-80, 80), mpmath.log(mpf(a)))
    emit("sin", a := random_argument(-15, 15, True), mpmath.sin(mpf(a)))
    emit("cos", a := random_argument(-15, 15, True), mpmath.cos(mpf(a)))
    emit("atan", a := random_argument(-25, 25, True), mpmath.atan(mpf(a)))
    emit("sqrt", a := random_argument(-60, 60), mpmath.sqrt(mpf(a)))
    emit("root3", a := random_argument(-60, 60), mpmath.root(mpf(a), 3))
    emit("root7", a := random_argument(-60, 60), mpmath.root(mpf(a), 7))

emit("pi", "-", mpmath.pi)

print(f"# mpmath {mpmath.__version__} references with {DIGITS} digits written by tests/tools/GenerateBallFunctions.py (seed {SEED}).")
print("\n".join(lines))
