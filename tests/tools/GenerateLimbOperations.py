"""Writes tests/data/LimbOperations.txt: products, squares, divisions and gcds of large integers, computed by Python.

One case per line, fields separated by spaces:
    MUL a b product
    SQR a square
    DIV a b quotient remainder
    GCD a b gcd

The operands stress the kernels in base 10^18: sizes around the thresholds of the algorithms and around multiples
of 18 digits, runs of nines, powers of ten, mostly zero limbs, limbs close to half the base.

Usage: python3 tests/tools/GenerateLimbOperations.py [seed]   (default 20261211)
"""

import math
import random
import sys

sys.set_int_max_str_digits(0)

SEED = int(sys.argv[1]) if len(sys.argv) > 1 else 20261211
generator = random.Random(SEED)
LIMB = 10**18


def random_integer(digits: int) -> int:
    if digits <= 0:
        return 0
    return generator.randrange(10 ** (digits - 1), 10**digits)


def patterned_integer(digits: int) -> int:
    pattern = generator.randrange(9)
    if pattern == 0:
        return 10**digits - 1
    if pattern == 1:
        return 10 ** (digits - 1)
    if pattern == 2:
        return 10 ** (digits - 1) + generator.randrange(1, 10)
    if pattern == 3:
        limbs = (digits + 17) // 18
        value = 0
        for _ in range(limbs):
            value = value * LIMB + (generator.randrange(LIMB) if generator.randrange(4) == 0 else 0)
        return value % 10**digits or 1
    if pattern == 4:
        limbs = (digits + 17) // 18
        value = 0
        for _ in range(limbs):
            value = value * LIMB + LIMB // 2 + generator.randrange(-1, 2)
        return value % 10**digits or 1
    if pattern == 5:
        return int("9" * (digits // 2) + "0" * (digits - digits // 2)) if digits > 1 else 9
    if pattern == 6:
        return (10**digits - 1) // 9 * generator.randrange(1, 10)
    return random_integer(digits)


def operand(digits: int) -> int:
    return patterned_integer(digits) if generator.randrange(3) == 0 else random_integer(digits)


def sizes_near(limbs: int) -> list[int]:
    return [limbs * 18 + delta for delta in (-19, -18, -17, -1, 0, 1, 17, 18, 19) if limbs * 18 + delta > 0]


lines: list[str] = []

small_sizes = list(range(1, 60)) + [72, 90, 108, 126, 144, 180, 200, 250, 300, 360, 400]
threshold_sizes = sizes_near(24) + sizes_near(32) + sizes_near(64) + sizes_near(120) + sizes_near(128)
medium_sizes = [1000, 1500, 2000, 2160, 2500, 3000]
large_sizes = [8000, 10800, 15000]

for digits in small_sizes + threshold_sizes:
    for _ in range(2):
        a, b = operand(digits), operand(generator.randrange(1, digits + 1))
        lines.append(f"MUL {a} {b} {a * b}")
for digits in medium_sizes:
    for _ in range(3):
        a, b = operand(digits), operand(generator.randrange(digits // 3, digits + 1))
        lines.append(f"MUL {a} {b} {a * b}")
for digits in large_sizes:
    a, b = operand(digits), operand(digits - generator.randrange(0, 40))
    lines.append(f"MUL {a} {b} {a * b}")
    a = operand(digits)
    lines.append(f"MUL {a} {a} {a * a}")

for digits in small_sizes[::2] + threshold_sizes[::3] + medium_sizes:
    a = operand(digits)
    lines.append(f"SQR {a} {a * a}")

for divisor_digits in list(range(1, 40)) + [54, 72, 100, 200, 400, 432, 1000, 2000]:
    for quotient_digits in (1, 18, 19, 36, 100, divisor_digits, 2 * divisor_digits + 5):
        b = operand(divisor_digits)
        a = b * operand(quotient_digits) + generator.randrange(b)
        if generator.randrange(5) == 0:
            a = b * operand(quotient_digits) + b - 1
        q, r = divmod(a, b)
        lines.append(f"DIV {a} {b} {q} {r}")
for _ in range(10):
    b = random_integer(18 * generator.randrange(2, 40))
    a = random_integer(len(str(b)) + generator.randrange(1, 200))
    q, r = divmod(a, b)
    lines.append(f"DIV {a} {b} {q} {r}")

for digits in list(range(1, 60, 3)) + [100, 200, 400, 1000, 2000]:
    for _ in range(3):
        common = operand(generator.randrange(1, max(2, digits // 2)))
        a = common * operand(digits)
        b = common * operand(generator.randrange(1, digits + 1))
        lines.append(f"GCD {a} {b} {math.gcd(a, b)}")
for first, second in ((0, 5), (5, 0), (1, 10**40), (10**50, 10**30), (2**200, 3**120), (10**36 - 1, 10**18 - 1)):
    lines.append(f"GCD {first} {second} {math.gcd(first, second)}")
fibonacci = [1, 1]
while len(str(fibonacci[-1])) < 300:
    fibonacci.append(fibonacci[-1] + fibonacci[-2])
lines.append(f"GCD {fibonacci[-1]} {fibonacci[-2]} 1")

with open("tests/data/LimbOperations.txt", "w") as output:
    output.write(f"# References written by tests/tools/GenerateLimbOperations.py (seed {SEED}).\n")
    output.write("\n".join(lines))
    output.write("\n")
print(f"{len(lines)} cases written to tests/data/LimbOperations.txt (seed {SEED})")
