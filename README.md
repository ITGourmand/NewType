# NewType

Exact numbers of any size in C++26: integers, decimals and fractions that are never rounded, irrational numbers kept under their exact form (`2*sqrt(2)`, `pi/6`), and numbers with too many digits to store (`10^10^30 - 1`). A C++ library, a calculator program, a Python module and a WebAssembly module.

**[Try it in the browser](https://itgourmand.github.io/NewType/)**

```console
$ NewType "1/7 + 1/14"
0.21428571428571428571428571428571428571428571428571...
= 0.2(142857) = 3/14
$ NewType "sqrt(8) + 1"
3.82842712474619009760337744841939615713934375075389...
= 1 + 2*sqrt(2)
$ NewType "sin(pi/6) == 1/2"
true
$ NewType "10^10^30 - 1"
[first and last digits; :stream on or --stream writes every digit]
9999999999999999999999999...9999999999999999999999999 (1000000000000000000000000000000 digits)
= 10^1000000000000000000000000000000 - 1
```

```cpp
#include "NewType/NewType.hpp"   // the numbers
#include "NewType/NewMath.hpp"   // Math::power, Math::sqrt, Math::cos...
using namespace NewType;

for (Integer i = 0; i < Integer("10^19"); ++i) { ... }   // a counter that never overflows
0.1_decimal + 0.2_decimal == 0.3_decimal;                // true
1_rational / 3 * 3 == 1;                                 // true
Math::sqrt(2) * Math::sqrt(2) == 2;                      // true
Math::power(2, 200);                                     // 1606938044258990275541962092341162602522202993782792835301376
```

## Build and test

```sh
nix develop                # or: direnv allow
make                       # everything this machine can build: linux or macos, windows, python, web
make test                  # builds, then runs every test suite
make test FILTER=rational  # the C++ tests whose name holds "rational"
make test ONLY=python      # one part; also linux, windows, macos, web
make test DEBUG=1 ONLY=linux   # with AddressSanitizer and UndefinedBehaviorSanitizer
make benchmark             # the programs of tests/bench
```

The programs are written to `.build/Native/<os>/bin/`, the Python package to `.build/Python/<os>/bin/newtype/`, the WebAssembly module to `.build/Web/<os>/bin/newtype.mjs`. The project follows [ITGourmand/.Template](https://github.com/ITGourmand/.Template), whose README describes the options of the Makefile, the dependencies, the CI and the releases.

To use the library in another project: add `include/` to the include path, compile `include/NewType/*.cpp` or link `libNewType.a`, and include `NewType/NewType.hpp`, with `NewType/NewMath.hpp` for the functions. Nothing else is needed. On Linux and Windows, `include/JEMALLOC/linux/` and `include/MIMALLOC/windows/`, as built by [ITGourmand/.deps](https://github.com/ITGourmand/.deps), are used when they are there.

## The types

| Type | What it is |
|---|---|
| `Integer` | an integer; divisions truncate toward zero |
| `Decimal` | a finite decimal; `+ - *` are exact, `/` keeps 50 digits or as many as asked |
| `Fractional` | the digits below the point only: `0.7 + 0.6` is `0.3` |
| `Rational` | an exact fraction, with its repeating decimals: `1/7` is `0.(142857)` |
| `Real` | an exact real number: roots, `pi`, `e`, logarithms, values of functions, and what arithmetic makes of them |
| `Giant` | a sum of fractions times powers of ten, with exponents of any size: `10^10^30 / 7 - 1` |
| `Number` | any of the three above, whichever holds the value; the type of the calculator, of Python and of JavaScript |

Every type has `+ - * / %` where they make sense, `++`, comparisons, `<<`, `>>`, `std::format`, `std::hash` (equal numbers of different types have equal hashes) and `std::numeric_limits`. The literals `_integer`, `_decimal`, `_rational` and `_number` are exact whatever their length, and are read once: they cost nothing in a loop. A short text read again and again, as in the loop above, is recognized in about 12 ns.

The types mix with each other and with the numbers of the language: `a += 2`, `third + 0.5`, `price * quantity`. A number turns by itself into every type that holds it exactly, an `Integer` into a `Decimal`, a `Decimal` into a `Rational`; the other conversions are written out, as in `Integer(2.5)`, which is 2. A `double` counts for the decimal that it prints: 0.1 is 0.1. One operand of the library is enough, but it takes one: C++ computes `0.1 + 0.2` and `1 / 3` by itself, where `0.1_decimal + 0.2` and `1_rational / 3` are exact.

```cpp
Integer a("123456789012345678901234567890");
a = a * a + 1;                                   // any size
Integer(7) / 2;                                  // 3
Math::power(a, 1'000);                           // 58,184 digits, all of them exact

Decimal total;
for (int i = 0; i < 10'000'000; ++i) total += 0.1_decimal;   // exactly 1000000

Rational third("0.(3)");                         // 1/3
third + 0.5;                                     // 5/6
Rational(1, 7).toRepeatingNotation();            // "0.(142857)"

Real golden = (1 + Math::sqrt(5)) / 2;
golden * golden == golden + 1;                   // true, by proof
golden.toString(Precision::significantDigits(30));   // 1.61803398874989484820458683437
Math::sin(Math::pi() / 6);                       // 1/2
Math::ln(Math::exp(3));                          // 3

Number giant("10^10^30 - 1");
giant % 97;                                      // 34
giant.preview(5);                                // "99999...99999 (1000000000000000000000000000000 digits)"

std::format("{:>12.3f}", Decimal("-3.14159"));   // "      -3.142"
for (const Decimal& x : range(Decimal(0), Decimal(1), Decimal("0.1"))) { ... }   // 0, 0.1, ..., 0.9
```

### Functions

They have their own header, `NewType/NewMath.hpp`, and one name, `Math::`: `power sqrt cbrt root exp ln log log2 log10 sin cos tan asin acos atan sinh cosh tanh abs floor ceil trunc round gcd lcm divide`, with the constants `pi e ln2 ln10`. They take every type of number:

| `x` | `Math::sqrt(x)` |
|---|---|
| `int`, `Integer`, `Rational`, `Real` | an exact `Real`: `2*sqrt(2)` for 8 |
| `Number`, `Giant` | an exact `Number` |
| `double`, `Decimal` | the nearest `Decimal` of 50 significant digits |
| any of them | with `Math::sqrt(x, 100)`, the nearest `Decimal` of 100 significant digits |

A power has the type of its base when the exponent is an integer:

```cpp
Math::power(2, 200);                       // every digit, as an Integer
Math::power(Rational(2, 3), -2);           // 9/4
Math::power(Decimal("1.05"), 30);          // its 61 digits
Math::power(Decimal("1.05"), 30, 10);      // 4.321942375
Math::power(2, Rational(1, 2));            // the Real sqrt(2)
Math::pi();                                // the Real pi, exact; Math::pi(100) is a Decimal of 100 digits
```

The negative power of an `Integer` is not an integer: `Math::power(2, -1)` throws `std::domain_error`, `Math::power(Rational(2), -1)` is 1/2.

`abs`, `floor`, `ceil`, `trunc` and `round` keep the type of the number, so that `Math::round(price * 100) / 100` has its cents. `Integer(x)` cuts any number to an integer.

### Rounding

Nothing is rounded unless asked, and then once, from the exact value. A `Precision` is a number of significant digits or of places after the point, with one of seven modes; the default is the nearest, ties to even.

```cpp
Decimal("2.675").rounded(Precision::decimalPlaces(2));                             // 2.68
Math::divide(2, 3, 5);                                                             // 0.66667
Math::exp(1, 40);                                                                  // e to 40 digits
Math::sin(Decimal("1e-5000"), Precision::significantDigits(20, RoundingMode::Floor));   // 9.9999999999999999999e-5001
```

The functions are correctly rounded for every argument and every mode.

### Digits on demand

```cpp
const std::unique_ptr<TextStream> digits = Math::pi().openDigitStream();
readTextStreamPrefix(*digits, 1000);   // "3.14159...", then the next 1000 characters at each call, without end
```

Streams exist for `Real`, `Giant` and `Number`. `NewType --stream "10^10^30 / 7"` writes digits until it is stopped, in constant memory.

### Memory

Numbers of up to 72 digits live in the object, without allocation. Longer ones share their limbs: a copy costs nothing, `big + 1` only stores what changes, and `big += 1` writes in the limbs of `big` when no other number uses them. A run of equal limbs takes one entry and a repeating block is kept once, so that `10^(10^9) - 1`, or 1/7 to 100 million digits, takes 208 bytes. Sums, multiples, quotients by numbers below 2^64 and products by 99...9 keep this form: with ten million billion digits, `n = 10^(10^16) - 1`, each of `n * 3`, `n / 7`, `n % 97` and `n * n` takes about a microsecond.

The digits of all the numbers are counted against a budget, half of the memory of the machine, or of the container that the program runs in, unless `setMemoryBudget` says otherwise. A computation that would go beyond throws `MemoryBudgetExceeded`; its operands keep their values. Each thread keeps the blocks that it has just freed, about two megabytes at most, for its next numbers; they go back when the budget runs short and when the thread ends.

### Errors

An operation that throws leaves its operands as they were, and a `readNextCharacters` that throws has read nothing.

| Exception | When |
|---|---|
| `DivisionByZero`, a `std::domain_error` | a zero divisor or denominator, zero to a negative power |
| `std::domain_error` | a function outside its domain: `sqrt(-1)`, `ln(0)`, an `Integer` to a negative power; a `double` that is infinite or not a number |
| `std::invalid_argument` | a text that is no number; for the language, `Expressions::ExpressionError` with the position of the error |
| `std::overflow_error`, `std::out_of_range` | an exponent beyond the largest, a value that does not fit in an integer of the language |
| `std::length_error` | more digits than can be written out or stored |
| `MemoryBudgetExceeded`, a `std::length_error` | more digits than the memory budget |
| `Undecidable` | two real numbers that nothing tells apart |
| `Interrupted` | a computation stopped by the interruption check |

### Threads and interruptions

Any number can be read by several threads at once, and copies are independent. Products, divisions, gcds and functions of long numbers use every core through a shared pool; `NEWTYPE_NO_THREADS` removes it.

A long computation can be stopped: `setInterruptionCheck` takes a function that the computations call now and then, and that stops them by throwing. The operands keep their values. Ctrl-C works this way in the calculator, which gives its prompt back, and in Python, which raises `KeyboardInterrupt`.

## Exact real numbers

A `Real` keeps the expression it stands for in a normal form, where most identities show at once: `sqrt(8) - 2 sqrt(2)` is 0, `exp(ln(3))` is 3, `log10(1000 pi)` is `3 + ln(pi)/ln(10)`, `1 / (1 + sqrt(2))` is `sqrt(2) - 1`. Its digits are computed when they are asked for, by enclosures that never lie: each result is the exact value rounded once. `<<` writes 50 of them, or every digit of an integer. `tanh(4000)` is 0.999..., never 1, and `1 - tanh(4000)` is 8.814...e-3475.

Two different numbers are told apart by their digits. When the first digits agree, an exact computation looks for a proof that the numbers are equal. It finds one for algebraic numbers (`sqrt(3 + 2 sqrt(2)) == 1 + sqrt(2)`, `cbrt(2 + sqrt(5)) + cbrt(2 - sqrt(5)) == 1`), for the identities of trigonometry, logarithms and exponentials (`4 atan(1/5) - atan(1/239) == pi/4`), and for most of their combinations. Without a proof, numbers that agree to `Real::decisionDigits()` digits, 3,000 at the start, throw `Undecidable`: the library never guesses. No program can decide every such equality.

An exact form nests at most 250 functions. A loop such as `x = sin(x) + 1` stops there with `std::length_error`: round `x` with `toDecimal` to go on.

## The calculator

```
NewType [-d N] [-s] [-f] [-a] [-n N] [-m SIZE] [statements]
  -d, --digits N          digits shown of the numbers that do not end (default 50)
  -s, --scientific        scientific notation
  -f, --float             truncated decimal mode (Decimal) instead of exact mode
  -a, --stream            every digit of the numbers that do not end or are too long to store
  -n, --max-characters N  cut each result after N characters
  -m, --memory SIZE       memory budget: 512M, 2G, unlimited
```

Without a statement it reads one line at a time.

| | |
|---|---|
| Numbers | `12` `3.5` `1e-3` `0.1(6)` = 0.1666...; `1 000` is an error, not a product |
| Operators | `+ - * / % ^` (also `**`), `< <= > >= == !=`, `and or not`; `2pi`, `3(4 + 5)` multiply |
| Constants | `pi e tau true false`, `ans` for the last result |
| Functions | `sqrt cbrt root(x, n) pow exp ln log(x[, base]) log10 log2 sin cos tan asin acos atan sinh cosh tanh abs sign floor ceil trunc round(x[, places]) min max if(condition, then, else)` |
| Names | `x = 1/3`, `f(x, y) = x^2 + y`, `fact(n) = if(n <= 1, 1, n * fact(n - 1))`, up to 10,000 calls deep; `;` separates statements |
| Commands | `:digits N` `:sci` `:std` `:stream on\|off` `:limit N` `:memory [SIZE]` `:vars` `:clear` `:help` `:quit` |

`-2^2` is -4 and `2^3^2` is 512. The digits shown are cut, never rounded, when `...` follows them. In C++, `Calculator` does the same, `Number("sqrt(8) / 2")` evaluates an expression, and `Expressions::evaluate` works with any number type through a traits class.

## Python

```sh
pip install newtype
```

There are wheels for Linux, macOS, Windows, and for Pyodide, Python in the browser.

```python
from fractions import Fraction
import newtype
from newtype import Number, Rounding, number_range, sqrt

Number("1/3") * 3 == 1                    # True; int, float, Fraction and Decimal mix with Number
sqrt(8)                                   # Number('2*sqrt(2)')
Number("10**10**30") % 97                 # Number('35')
f"{newtype.pi:.30f}"                      # '3.141592653589793238462643383280'
round(Number("2.5")), int(Number("7/2"))  # 2, 3
Number("2/3").to_string(places=4, rounding=Rounding.FLOOR)       # '0.6666'
"".join(newtype.pi.digits().read(1000))   # digits on demand
for x in number_range(0, 1, Fraction(1, 3)): ...

calculator = newtype.Calculator(digits=20)
calculator["x"] = Fraction(1, 7)
calculator.evaluate("x + 1/14")           # the text of the program
calculator.compute("x + 1/14")            # Number('3/14')
```

A `Number` hashes, compares and rounds like the numbers of Python; `//` and `%` round toward minus infinity as they do for `int`, and a `float` counts for its exact binary value. Errors: `ExpressionError` (a `ValueError`), `ZeroDivisionError`, `ArithmeticError`, `OverflowError`, `MemoryError` for the budget, `newtype.Undecidable`. The other threads run during long computations, and may share a `Calculator`.

## JavaScript

```sh
npm install @itgourmand/newtype
```

```js
import createModule from '@itgourmand/newtype';    // or './newtype.mjs', the file itself

const newtype = await createModule();
const third = new newtype.Number('1/3');           // a string, a number, a BigInt or another Number
third.multiply(3).equals(1);                       // true
newtype.sqrt(8).text();                            // '2*sqrt(2)'
newtype.power(2, 200).text();                      // '1606938044258990275541962092341162602522202993782792835301376'
newtype.pi().text({ digits: 30 });                 // '3.14159265358979323846264338328'
new newtype.Number('2^100').toBigInt();            // 1267650600228229401496703205376n

const calculator = new newtype.Calculator();
calculator.digits = 20;
calculator.evaluate('1/7 + 1/14');                 // the text of the program
calculator.delete();                               // objects of a module are freed by hand
```

Errors throw `SyntaxError` for the syntax and `RangeError` for the rest. A string is read exactly; a JavaScript number counts for the decimal it prints.

The demo page, `export/WEB/index.html`, is built beside the module: `python3 -m http.server -d .build/Web/linux/bin` shows it. The workflow `pages.yml` publishes it at each push once GitHub Pages is on (Settings > Pages > Source: GitHub Actions). Each release also has it as a single file, which opens from a disk.

## Layout

```
src/main.cpp                 the program: reads the command line and drives a Calculator
include/NewType/             the library (.hpp and .cpp); NewType.hpp includes everything public but NewMath.hpp
  DecimalNumber, Rational, Real, Giant, Number      the numbers
  NewMath                                           the functions
  Rounding, Range, Literals, Format, Hash, Limits, Hexadecimal   what is done with the numbers
  Calculator, Expression, DecimalExpression, NumberExpression   the language
  TextStream, DecimalExpansion, MemoryBudget, Interruption, Errors
  and, in NewType::Internal:
  RealForm, RealFormFunctions, RealFormEvaluation, RealFormProof, RealFormText, RealAtoms   the exact forms
  Ball, BallFunctions, FixedPoint, FixedPointFunctions, BinarySplitting, LogarithmByMeans, Constants   enclosures and
                               functions with any number of digits
  Value, ExactFraction, Magnitude, MagnitudeStorage, SharedLimbs, Codec, Preview   digits, stored and written
  LimbArithmetic, Multiplication, NumberTheoreticTransform (and TransformVectorLoops, its loops on registers),
  Division, ColumnDivision, NewtonMethod, GreatestCommonDivisor, IntegerRoots, IntegerFactorization,
  ModularArithmetic, NumberTheory, ThreadPool, Allocator   kernels on limbs of 18 digits
export/PYTHON/               Bindings.cpp (nanobind), newtype/ (the package), tests/
export/WEB/                  Bindings.cpp (embind), package.json, index.html (the demo page), tests/
tests/                       C++ tests, data/ (reference results), tools/ (test runner, generators), bench/
.build/{Native,Python,Web}/{linux,windows,macos}/{bin,obj}
```

## Tests

- `tests/*.cpp`: 368 C++ tests. The kernels are checked against Python's integers and against each other with any thresholds, on one thread and on several, with and without vector instructions. The numbers are checked against exact fractions, the functions against mpmath to 50,000 places, `pi`, `e`, `sqrt(2)`, the golden ratio and the logarithms of 2 and 10 against the digits that [numberworld.org](https://numberworld.org/digits/) publishes, the equalities on pairs that are equal, almost equal, and different.
- `RobustnessTests.cpp` handles the library badly on purpose: texts that are no numbers, operands that are also results, numbers moved away, memory that runs out in the middle of an operation, random lines of the language, functions nested without end, loops of a hundred million steps, threads that share the same numbers.
- `HostileUseTests.cpp` goes on with what no program does on purpose: every allocation of an operation fails in turn, every count is at the end of its type, streams refuse the text or throw, processes fork while threads compute, the program ends while they do, static objects compute after `main`.
- `tests/data/*.txt`: about 56,000 reference results computed by independent Python oracles (`int`, `decimal`, `fractions`, `mpmath`), written by `tests/tools/Generate*.py`. Run a generator from the project root to write its file again.
- `export/PYTHON/tests` (unittest, 60 tests) and `export/WEB/tests` (node:test, 27 tests) test the modules, with the objects, the signals, the processes and the values that they do not expect too.

## Performance

Measured with the programs of `tests/bench` on a virtual machine with two cores of a Xeon at 2.1 GHz.

| Loop | One iteration |
|---|---|
| `a += 2`, `a` being an `Integer` | 0.9 ns |
| `for (Integer i = 0; i < n; ++i) sum += i` | 4 ns |
| `if (i % 7 == 0) ++count` | 7 ns |
| `x += 0.1_decimal` | 10 ns |
| `for (Number i = 0; i < n; ++i) sum += i` | 15 ns |
| `r += 1/3`, `r` being a `Rational` | 27 ns |
| `total += price * quantity` on `Decimal` | 28 ns |
| `x = x * 1.0001` rounded to 12 places | 76 ns |

| Product of two numbers of | 1,000 digits | 10,000 | 100,000 | 1,000,000 |
|---|---|---|---|---|
| `Integer` | 2.3 µs | 45 µs | 0.31 ms | 3.3 ms |
| Python 3.13, `int` | 8.1 µs | 360 µs | 12 ms | 510 ms |
| Python 3.13, `decimal` (C) | 18 µs | 1.2 ms | 11 ms | 133 ms |

A quotient of 600,000 digits by 300,000 takes 3.3 ms (165 ms with `decimal`), the gcd of two numbers of 90,000 digits 19 ms (84 ms with `math.gcd`). Ten million digits are read in 4 ms and written in 6 ms. On one core, GMP 6.3 multiplies numbers of 1,000 digits twice as fast, and numbers of 100,000 digits 1.7 times slower; both divide in about the same time; a text of 100,000 digits is read 40 times faster here and written 57 times faster.

| Digits of | 16 | 50 | 1,000 | 10,000 | 100,000 | 1,000,000 |
|---|---|---|---|---|---|---|
| `sqrt(x)` | 0.11 µs | 0.27 µs | 2.2 µs | 58 µs | 1.3 ms | 12 ms |
| `exp(x)` | 0.7 µs | 1.1 µs | 60 µs | 3.3 ms | 53 ms | 0.65 s |
| `ln(x)` | 1.0 µs | 1.7 µs | 90 µs | 2.7 ms | 53 ms | 0.73 s |
| `sin(x)` | 0.9 µs | 1.4 µs | 56 µs | 6.8 ms | 0.11 s | 1.6 s |
| `atan(x)` | 1.2 µs | 1.9 µs | 94 µs | 6.5 ms | 0.11 s | 1.7 s |
| `pi` | | | 0.16 ms | 1.2 ms | 13 ms | 0.22 s |

How: limbs of 18 digits in 64 bits, read and written eight digits at a time; products by columns, by Karatsuba, then by a number-theoretic transform on three primes, on the registers of the processor (AVX2, SSE4.1 or NEON, chosen when the program runs); divisions and square roots by columns, then by Newton's method; Lehmer and Möller's half-gcd; for the other functions, series in fixed point, which allocate nothing, up to 4,200 digits, then binary splitting, and the arithmetic-geometric mean for the logarithms from 1,300 digits. The thresholds come from `KernelBenchmarks thresholds`; the transforms, the halves of the recursions and the series run on every core.

## Limits

- An `Integer` or a `Decimal` has digits between the weights 10^(-2^56) and 10^(2^56); beyond, `Giant` takes over in a `Number`.
- A `Giant` combines with fractions and with other giants. It can be compared with an irrational number, but `10^10^30 + pi` throws `std::invalid_argument`. A quotient of giants that is not a sum of a few powers of ten throws too, while remainders always work.
- Only powers of ten may have an exponent that is itself huge: `3^(10^20)` throws `std::length_error`. In a `Number`, the other powers have up to 500 million digits: `9^9^9`, which has 369,693,100, takes 3 seconds.
- What repeats nothing is written out limb by limb, up to 2.4 billion digits.
- A number of digits that cannot fit in the memory budget, such as `floor(exp(10^12))`, is refused at once with `MemoryBudgetExceeded`; a number that fits is computed however long it takes.
- The library needs 128-bit integers of the compiler: GCC, Clang, MinGW and Emscripten have them, MSVC does not.
