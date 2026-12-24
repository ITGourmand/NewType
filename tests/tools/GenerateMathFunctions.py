#!/usr/bin/env python3
"""Writes tests/data/MathFunctions.txt: mpmath references for NewType::Math.

One "FUNCTION argument [argument2] digits result" per line:
  sqrt exp ln log10 log2 sin cos tan atan take one argument, pow two (x y), pi and e none.
`result` is rounded to nearest to `digits` significant digits; the tests accept an error of one unit of the last
digit.

Usage: python3 tests/tools/GenerateMathFunctions.py [seed]
"""
import random
import sys
import mpmath
from mpmath import mp, mpf

SEED = int(sys.argv[1]) if len(sys.argv) > 1 else 20260106
rng = random.Random(SEED)
lines = []


def ref(f, *args, digits):
    mp.dps = digits + 90
    value = f(*[mpf(a) for a in args])
    return mpmath.nstr(value, digits, strip_zeros=False)


def rand_decimal(lo_exp, hi_exp, negative=False, ints=0):
    e = rng.randint(lo_exp, hi_exp)
    mant = "".join(rng.choice("0123456789") for _ in range(rng.randint(1, 25)))
    mant = mant[0].replace("0", "7") + ("." + mant[1:] if len(mant) > 1 else "")
    text = f"{mant}e{e}"
    return ("-" + text) if (negative and rng.random() < 0.5) else text


def emit(name, args, digits, f):
    try:
        expected = ref(f, *args, digits=digits)
    except Exception:
        return
    lines.append(" ".join([name, *args, str(digits), expected]))


DIGITS = [20, 50, 50, 50, 100, 200]

for _ in range(120):
    d = rng.choice(DIGITS)
    emit("sqrt", [rand_decimal(-40, 40)], d, mpmath.sqrt)
    emit("exp", [rand_decimal(-12, 2, True)], d, mpmath.exp)
    emit("ln", [rand_decimal(-60, 60)], d, mpmath.log)
    emit("log10", [rand_decimal(-60, 60)], d, mpmath.log10)
    emit("log2", [rand_decimal(-30, 30)], d, lambda x: mpmath.log(x, 2))
    emit("sin", [rand_decimal(-12, 12, True)], d, mpmath.sin)
    emit("cos", [rand_decimal(-12, 12, True)], d, mpmath.cos)
    emit("tan", [rand_decimal(-3, 3, True)], d, mpmath.tan)
    emit("atan", [rand_decimal(-30, 30, True)], d, mpmath.atan)
    emit("pow", [rand_decimal(-6, 6), rand_decimal(-3, 1, True)], d, lambda x, y: mpmath.power(x, y))

# Special values: close to 1, multiples of pi, large arguments.
special = {
    "ln": ["1.0000001", "0.9999999", "1.000000000000000000001", "0.5", "2", "10", "1e-300", "1e300", "123456789"],
    "exp": ["1", "-1", "0.5", "10", "-10", "100", "-100", "700", "-700", "1e-20", "12345.678"],
    "sin": ["3.14159265358979323846264338327950288", "0.5", "1", "100", "1e20", "6.283185307179586476925286766559"],
    "cos": ["1.57079632679489661923132169163975144", "0.5", "1", "100", "1e20"],
    "tan": ["1.5707963267948966", "0.7853981633974483", "1", "-1", "1e5"],
    "atan": ["1", "-1", "0.5", "1e10", "1e-10", "100", "0.99999"],
    "sqrt": ["2", "3", "10", "0.5", "1e-30", "123456789.987654321", "4", "0.25", "1e100"],
}
funcs = {"ln": mpmath.log, "exp": mpmath.exp, "sin": mpmath.sin, "cos": mpmath.cos,
         "tan": mpmath.tan, "atan": mpmath.atan, "sqrt": mpmath.sqrt}
for name, args in special.items():
    for a in args:
        for d in (30, 60):
            emit(name, [a], d, funcs[name])

for d in (10, 20, 50, 100, 200, 400):
    emit("pi", [], d, lambda: mpmath.pi)
    emit("e", [], d, lambda: mpmath.e)

with open("tests/data/MathFunctions.txt", "w", encoding="utf-8") as f:
    f.write(f"# mpmath {mpmath.__version__} references written by tests/tools/GenerateMathFunctions.py (seed {SEED}).\n")
    f.write("\n".join(lines) + "\n")
print(f"{len(lines)} cases written to tests/data/MathFunctions.txt")
