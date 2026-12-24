#!/usr/bin/env python3
"""Writes tests/data/DecimalExpressions.txt and tests/data/ExactExpressions.txt: random expressions and their value.

The oracle is Python's parser (the ast module), whose precedence, associativity, unary minus and ** match NewType
(-2**2 = -4, 2**3**2 = 512). DecimalExpressions.txt uses the decimal module: + - * % ** exact, division truncated
toward zero to 50 significant digits like Decimal. ExactExpressions.txt uses fractions.Fraction, like Number.

One "result<TAB>expression" per line.
Usage: python3 tests/tools/GenerateExpressions.py [seed]
"""
import ast
import random
import sys
from decimal import Context, Decimal, Inexact, ROUND_DOWN
from fractions import Fraction

SEED = int(sys.argv[1]) if len(sys.argv) > 1 else 20260107
rng = random.Random(SEED)

EXACT = Context(prec=500_000, Emax=10**12, Emin=-10**12, traps=[Inexact])
DIV50 = Context(prec=50, rounding=ROUND_DOWN, Emax=10**12, Emin=-10**12)


def fmt(d):
    if d == 0:
        return "0"
    return format(d.normalize(EXACT), "f")


def evaluate(node):
    if isinstance(node, ast.Expression):
        return evaluate(node.body)
    if isinstance(node, ast.Constant):
        return Decimal(str(node.value)) if not isinstance(node.value, str) else Decimal(node.value)
    if isinstance(node, ast.UnaryOp):
        v = evaluate(node.operand)
        return EXACT.minus(v) if isinstance(node.op, ast.USub) else v
    if isinstance(node, ast.BinOp):
        a, b = evaluate(node.left), evaluate(node.right)
        op = node.op
        if isinstance(op, ast.Add): return finite(EXACT.add(a, b))
        if isinstance(op, ast.Sub): return finite(EXACT.subtract(a, b))
        if isinstance(op, ast.Mult): return finite(EXACT.multiply(a, b))
        if isinstance(op, ast.Div): return finite(DIV50.divide(a, b))      # division by zero: case skipped
        if isinstance(op, ast.Mod): return finite(EXACT.remainder(a, b))   # sign of the dividend
        if isinstance(op, ast.Pow): return finite(EXACT.power(a, b))
    raise ValueError("unsupported node")


def finite(value):
    if value.is_nan() or value.is_infinite():
        raise ArithmeticError("result not finite (division by zero, 0**0...)")
    return value


def evaluate_exact(node):
    """The same tree in exact rational arithmetic, like Number."""
    if isinstance(node, ast.Expression):
        return evaluate_exact(node.body)
    if isinstance(node, ast.Constant):
        return Fraction(str(node.value))
    if isinstance(node, ast.UnaryOp):
        v = evaluate_exact(node.operand)
        return -v if isinstance(node.op, ast.USub) else v
    if isinstance(node, ast.BinOp):
        a, b = evaluate_exact(node.left), evaluate_exact(node.right)
        op = node.op
        if isinstance(op, ast.Add): return a + b
        if isinstance(op, ast.Sub): return a - b
        if isinstance(op, ast.Mult): return a * b
        if isinstance(op, ast.Div): return a / b                     # ZeroDivisionError: case skipped
        if isinstance(op, ast.Mod): return a - b * int(a / b)        # remainder with the sign of the dividend
        if isinstance(op, ast.Pow): return a ** int(b)
    raise ValueError("unsupported node")


def number():
    kind = rng.random()
    if kind < 0.45:
        return str(rng.randint(0, 99))
    if kind < 0.8:
        return f"{rng.randint(0, 999)}.{rng.randint(0, 9999):04d}".rstrip("0").rstrip(".") or "0"
    if kind < 0.9:
        return f"{rng.randint(1, 9)}e{rng.randint(-8, 12)}"
    return str(rng.randint(10**8, 10**20))


PREC = {"+": 1, "-": 1, "*": 2, "/": 2, "%": 2}


def gen(depth):
    """(text, precedence), with parentheses only where needed, or sometimes on a whim."""
    if depth == 0 or rng.random() < 0.15:
        return number(), 9
    r = rng.random()
    if r < 0.1:
        t, p = gen(depth - 1)
        return "-" + (f"({t})" if p < 9 else t), 3
    if r < 0.17:
        t, p = gen(depth - 1)
        base = f"({t})" if p < 9 else t
        return f"{base}**{rng.randint(0, 4)}", 4
    op = rng.choice(["+", "-", "*", "/", "%", "+", "-", "*"])
    lt, lp = gen(depth - 1)
    rt, rp = gen(depth - 1)
    if lp < PREC[op] or (lp == 3 and op in "%/*"):
        lt = f"({lt})"
    if rp <= PREC[op] or rng.random() < 0.1:
        rt = f"({rt})"
    sep = rng.choice(["", " ", " "])
    return f"{lt}{sep}{op}{sep}{rt}", PREC[op]


lines = []
exact_lines = []
attempts = 0
while len(lines) < 3500 and attempts < 20000:
    attempts += 1
    text, _ = gen(rng.randint(1, 5))
    try:
        value = evaluate(ast.parse(text, mode="eval"))
    except Exception:
        continue
    result = fmt(value)
    if len(result) > 4000:
        continue
    lines.append(f"{result}\t{text}")
    try:
        exact_value = evaluate_exact(ast.parse(text, mode="eval"))
        if len(str(exact_value)) <= 6000:
            exact_lines.append(f"{exact_value}\t{text}")
    except ZeroDivisionError:
        pass

with open("tests/data/DecimalExpressions.txt", "w", encoding="utf-8") as f:
    f.write(f"# Expressions written by tests/tools/GenerateExpressions.py (seed {SEED}); oracle: ast and decimal.\n")
    f.write("\n".join(lines) + "\n")
with open("tests/data/ExactExpressions.txt", "w", encoding="utf-8") as f:
    f.write(f"# Expressions in exact rational arithmetic written by tests/tools/GenerateExpressions.py (seed {SEED}).\n")
    f.write("\n".join(exact_lines) + "\n")
print(f"{len(lines)} expressions written, {len(exact_lines)} in exact arithmetic")
