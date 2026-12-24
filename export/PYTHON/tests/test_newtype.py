import _thread
import copy
import gc
import math
import multiprocessing
import pickle
import random
import signal
import sys
import threading
import time
import unittest
import warnings
from collections.abc import Callable
from decimal import MAX_EMAX, Decimal
from fractions import Fraction
from itertools import islice, product

import newtype
from newtype import Calculator, Number, Rounding, number_range

IS_IN_THE_BROWSER = sys.platform == "emscripten"
needs_threads = unittest.skipIf(IS_IN_THE_BROWSER, "Pyodide has no threads")
needs_every_format = unittest.skipIf(IS_IN_THE_BROWSER, "Pyodide leaves out what decimal needs for its rarer formats")


class NumberConversionTests(unittest.TestCase):
    def test_every_number_of_python_is_accepted(self) -> None:
        self.assertEqual(Number(), 0)
        self.assertEqual(Number(7), 7)
        self.assertEqual(Number(True), 1)
        self.assertEqual(Number(Fraction(-3, 14)), Fraction(-3, 14))
        self.assertEqual(Number(Decimal("-12.50")), Number("-25/2"))
        self.assertEqual(Number(Decimal("1E+3")), 1000)
        self.assertEqual(Number(Number("1/3")), Number("1/3"))
        self.assertTrue(Number(Decimal(f"1E+{MAX_EMAX}")).is_giant)

    def test_a_float_gives_its_exact_value(self) -> None:
        self.assertEqual(Number(0.5), Number("1/2"))
        self.assertEqual(Number(0.1), Fraction(0.1))
        self.assertNotEqual(Number(0.1), Number("0.1"))
        for value in (5e-324, 1.7976931348623157e308, -2.2250738585072014e-308, 3.0, 0.0, -0.0, 1e22, 123456.789):
            self.assertEqual(Number(value), Fraction(value))
            self.assertEqual(float(Number(value)), value)
        with self.assertRaises(ValueError):
            Number(math.nan)
        with self.assertRaises(OverflowError):
            Number(math.inf)
        with self.assertRaises(ValueError):
            Number(Decimal("NaN"))

    def test_a_text_is_an_expression(self) -> None:
        self.assertEqual(Number("1/3 + 1/6"), Fraction(1, 2))
        self.assertEqual(Number("sqrt(2)^2"), 2)
        self.assertEqual(Number("10^19"), 10**19)
        with self.assertRaises(newtype.ExpressionError):
            Number("1 +")
        with self.assertRaises(newtype.ExpressionError):
            Number("1 < 2")
        with self.assertRaises(ValueError):
            Number("")

    def test_other_objects_are_refused(self) -> None:
        for value in (None, [], 1j, b"1", object(), Number):
            with self.assertRaises(TypeError):
                Number(value)

    def test_long_integers_go_both_ways(self) -> None:
        # Longer than the limit of digits of int(str) and str(int).
        for value in (2**63 - 1, 2**63, -(2**63), 2**64, 10**18, 10**18 - 1, -(10**17), 3**20000, -(7**30000) + 1, 1 << 200_000):
            self.assertEqual(int(Number(value)), value)
            self.assertEqual(Number(value), value)
        generator = random.Random(1)
        for _ in range(200):
            value = generator.getrandbits(generator.randrange(1, 2000)) - generator.getrandbits(500)
            self.assertEqual(int(Number(value)), value)

    def test_numbers_convert_to_python(self) -> None:
        self.assertEqual(float(Number("1/3")), 1 / 3)
        self.assertEqual(float(newtype.pi), math.pi)
        self.assertEqual(float(newtype.e), math.e)
        self.assertEqual(int(Number("-7/2")), -3)
        self.assertEqual((math.floor(Number("-7/2")), math.ceil(Number("-7/2")), math.trunc(Number("-7/2"))), (-4, -3, -3))
        self.assertEqual((round(Number("5/2")), round(Number("7/2")), round(Number("-5/2"))), (2, 4, -2))
        self.assertEqual(round(Number("2/3"), 2), Number("0.67"))
        self.assertEqual(round(Number(1250), -2), 1200)
        self.assertEqual(Number("-3/14").as_integer_ratio(), (-3, 14))
        self.assertEqual((Number("6/4").numerator, Number("6/4").denominator), (3, 2))
        with self.assertRaises(ValueError):
            _ = newtype.pi.numerator
        with self.assertRaises(OverflowError):
            float(Number("10^400"))
        with self.assertRaises(OverflowError):
            int(Number("10**40**40"))
        self.assertEqual(float(Number("10**-40**40")), 0.0)

    def test_numbers_can_be_copied_and_pickled(self) -> None:
        for text in ("1/3", "-12.5", "2*sqrt(2) + pi", "10**40**40 - 1/7", "sin(1)^2 / 3"):
            number = Number(text)
            self.assertEqual(pickle.loads(pickle.dumps(number)), number)
            self.assertIs(copy.copy(number), number)
            self.assertIs(copy.deepcopy(number), number)


class NumberArithmeticTests(unittest.TestCase):
    def test_operators_match_fractions(self) -> None:
        generator = random.Random(20261222)
        for _ in range(3000):
            left = Fraction(generator.randrange(-(10**6), 10**6), generator.randrange(1, 1000))
            right = Fraction(generator.randrange(-(10**4), 10**4), generator.randrange(1, 100))
            a, b = Number(left), Number(right)
            self.assertEqual(a + b, left + right)
            self.assertEqual(a - b, left - right)
            self.assertEqual(a * b, left * right)
            self.assertEqual((a < b, a <= b, a == b, a != b, a > b, a >= b), (left < right, left <= right, left == right, left != right, left > right, left >= right))
            self.assertEqual((-a, +a, abs(a), bool(a)), (-left, left, abs(left), bool(left)))
            self.assertEqual(hash(a), hash(left))
            self.assertEqual((math.floor(a), math.ceil(a), round(a), int(a)), (math.floor(left), math.ceil(left), round(left), int(left)))
            if right:
                self.assertEqual(a / b, left / right)
                self.assertEqual(a // b, left // right)
                self.assertEqual(a % b, left % right)
                self.assertEqual(divmod(a, b), divmod(left, right))

    def test_numbers_mix_with_those_of_python(self) -> None:
        third = Number("1/3")
        self.assertEqual(third + 1, Fraction(4, 3))
        self.assertEqual(1 + third, Fraction(4, 3))
        self.assertEqual(1 - third, Fraction(2, 3))
        self.assertEqual(2 * third * 3, 2)
        self.assertEqual(1 / third, 3)
        self.assertEqual(Fraction(1, 6) + third, Fraction(1, 2))
        self.assertEqual(third - Fraction(1, 3), 0)
        self.assertEqual(Decimal("0.5") + third, Fraction(5, 6))
        self.assertEqual(third * 0.75, 0.25)
        self.assertEqual(7 // Number(2), 3)
        self.assertEqual(-7 % Number(3), 2)
        self.assertEqual(divmod(-7, Number(2)), (-4, 1))
        self.assertEqual(2 ** Number(10), 1024)
        self.assertEqual(Number(2) ** -2, 0.25)
        self.assertEqual(sum([third, third, third]), 1)
        self.assertEqual(max(third, 0.25, Fraction(3, 10)), third)
        self.assertEqual(sorted([Number(3), 1, Fraction(5, 2)]), [1, Fraction(5, 2), 3])
        with self.assertRaises(TypeError):
            _ = third + "1"
        with self.assertRaises(TypeError):
            _ = third < "1"
        self.assertFalse(third == "1/3")
        self.assertFalse(third == None)  # noqa: E711
        self.assertTrue(third != "1/3")

    def test_comparisons_with_floats_that_are_not_finite(self) -> None:
        for number in (Number(0), Number("10**40**40"), newtype.pi):
            self.assertTrue(-math.inf < number < math.inf)
            self.assertFalse(number == math.inf or number == math.nan or number < math.nan or number > math.nan)
            self.assertTrue(number != math.nan)

    def test_equal_numbers_have_equal_hashes(self) -> None:
        for value in (0, 1, -1, 2**61 - 1, 2**61, -(2**61 - 1), 10**30, Fraction(1, 2**61 - 1), Fraction(-7, 3), Fraction(5, 2 * (2**61 - 1)), 0.1, 1e300, -2, Fraction(-2, 1)):
            self.assertEqual(hash(Number(value)), hash(value), value)
        self.assertEqual(hash(Number("sqrt(8)")), hash(Number("2 sqrt(2)")))
        self.assertEqual(hash(Number("sqrt(3 + 2 sqrt(2))")), hash(Number("1 + sqrt(2)")))
        self.assertEqual(len({Number("1/2"), 0.5, Fraction(1, 2), Decimal("0.5"), Number("sqrt(1/4)")}), 1)
        self.assertEqual(hash(Number("10**40**40 + 1 - 1")), hash(Number("10**40**40")))
        # The same value stored digit by digit by Python and as a power of ten here.
        self.assertEqual(Number("1e1000001"), 10**1000001)
        self.assertEqual(hash(Number("1e1000001")), hash(10**1000001))
        self.assertEqual(hash(Number("-1e-1000001")), hash(Fraction(-1, 10**1000001)))

    def test_loops_count_as_they_should(self) -> None:
        total = Number(0)
        for _ in range(10_000):
            total += 2
        self.assertEqual(total, 20_000)
        counter = Number("10^19") - 3
        steps = 0
        while counter < Number("10^19"):
            counter += 1
            steps += 1
        self.assertEqual(steps, 3)

    def test_long_divisions_match_those_of_python(self) -> None:
        generator = random.Random(7)
        for _ in range(100):
            left = generator.getrandbits(generator.randrange(1, 6000)) * generator.choice((-1, 1))
            right = (generator.getrandbits(generator.randrange(1, 4000)) + 1) * generator.choice((-1, 1))
            self.assertEqual((int(Number(left) // right), int(Number(left) % right)), divmod(left, right))
            left_fraction, right_fraction = Fraction(left, 3**50), Fraction(right, 7**40)
            self.assertEqual(divmod(Number(left_fraction), right_fraction), divmod(left_fraction, right_fraction))
        self.assertEqual((newtype.pi // 1, -newtype.pi // 1, newtype.pi // -2), (3, -4, -2))
        self.assertEqual(-newtype.pi % 1, 4 - newtype.pi)
        giant = Number("10**10**20")
        self.assertEqual(((giant + 1) // giant, (giant - 1) // giant, -giant // (giant + 1), divmod(-giant, 7)[1]), (1, 0, -1, -giant % 7))

    def test_division_by_zero(self) -> None:
        for operation in (lambda: Number(1) / 0, lambda: Number(1) // 0, lambda: 1 % Number(0), lambda: divmod(Number(1), 0), lambda: Number(0) ** -1, lambda: Number("1/0")):
            with self.assertRaises(ArithmeticError):
                operation()
        with self.assertRaises(ZeroDivisionError):
            _ = Number(1) / 0
        with self.assertRaises(ZeroDivisionError):
            _ = 1 / (Number("sin(2)") - 2 * newtype.sin(1) * newtype.cos(1))


class ExactNumberTests(unittest.TestCase):
    def test_irrational_numbers_stay_exact(self) -> None:
        root = newtype.sqrt(2)
        self.assertTrue(root.is_irrational and not root.is_fraction and not root.is_integer)
        self.assertEqual(root * root, 2)
        self.assertEqual(newtype.sin(newtype.pi / 6), Fraction(1, 2))
        self.assertEqual(newtype.exp(newtype.ln(3)), 3)
        self.assertEqual(newtype.sqrt(3 + 2 * root), 1 + root)
        self.assertEqual(newtype.cbrt(2 + newtype.sqrt(5)) + newtype.cbrt(2 - newtype.sqrt(5)), 1)
        self.assertEqual(newtype.log(8, 2), 3)
        self.assertEqual(newtype.log10(1000) + newtype.log2(Fraction(1, 8)), 0)
        self.assertEqual(newtype.root(-32, 5), -2)
        self.assertEqual(4 * newtype.atan(1), newtype.pi)
        self.assertEqual(newtype.asin(1) + newtype.acos(1), newtype.pi / 2)
        self.assertEqual(newtype.cosh(1) ** 2 - newtype.sinh(1) ** 2, 1)
        self.assertEqual(newtype.tan(0) + newtype.tanh(0) + newtype.cos(0), 1)
        self.assertTrue(1.414 < root < 1.415)
        with self.assertRaises(ArithmeticError):
            newtype.sqrt(-1)
        with self.assertRaises(ArithmeticError):
            newtype.ln(0)
        with self.assertRaises(TypeError):
            newtype.sqrt("2")

    def test_giants_have_every_digit(self) -> None:
        giant = Number(10) ** (Number(40) ** 40) - 1
        self.assertTrue(giant.is_giant and giant.is_integer)
        self.assertEqual("".join(islice(giant.digits(), 5)), "99999")
        self.assertEqual(giant % 97, 34)
        self.assertEqual(giant + 1, Number("10**40**40"))
        self.assertEqual(str(giant), "10^12089258196146291747061760000000000000000000000000000000000000000 - 1")
        self.assertEqual(giant.preview(4), "9999...9999 (12089258196146291747061760000000000000000000000000000000000000000 digits)")
        self.assertGreater(giant, newtype.pi)

    def test_numbers_that_cannot_be_told_apart_raise_undecidable(self) -> None:
        usual = newtype.decision_digits()
        newtype.set_decision_digits(100)
        try:
            # Equal, but of a degree too high for a proof: 2 cos(pi / 2^10) is nine square roots of 2 + the next one.
            nested = newtype.sqrt(2)
            for _ in range(8):
                nested = newtype.sqrt(2 + nested)
            with self.assertRaises(newtype.Undecidable):
                _ = nested == 2 * newtype.cos(newtype.pi / 2**10)
        finally:
            newtype.set_decision_digits(usual)
        self.assertTrue(issubclass(newtype.Undecidable, ArithmeticError))


class NumberTextTests(unittest.TestCase):
    def test_texts(self) -> None:
        self.assertEqual(str(Number("0.1") + Number("0.2")), "0.3")
        self.assertEqual(str(Number("2/6")), "1/3")
        self.assertEqual(str(Number("-7")), "-7")
        self.assertEqual(str(newtype.sqrt(8)), "2*sqrt(2)")
        self.assertEqual(repr(Number("1/3")), "Number('1/3')")
        self.assertEqual(eval(repr(newtype.sqrt(8))), newtype.sqrt(8))
        self.assertEqual(Number("0.3").exact, "3/10")

    def test_roundings(self) -> None:
        self.assertEqual(newtype.pi.to_string(digits=10), "3.141592654")
        self.assertEqual(newtype.pi.to_string(places=10), "3.1415926536")
        self.assertEqual(newtype.pi.to_string(places=4, rounding=Rounding.FLOOR), "3.1415")
        self.assertEqual((-newtype.pi).to_string(places=4, rounding=Rounding.FLOOR), "-3.1416")
        self.assertEqual(Number("5/2").to_string(places=2), "2.50")
        self.assertEqual(Number(7).to_string(places=3), "7.000")
        self.assertEqual(Number("1/8").to_string(digits=2, scientific=True), "1.2e-1")
        self.assertEqual(Number("1/8").to_string(digits=2, rounding=Rounding.HALF_AWAY_FROM_ZERO, scientific=True), "1.3e-1")
        self.assertEqual(Number("2/3").rounded(places=3), Number("0.667"))
        self.assertEqual(Number("2/3").rounded(digits=1, rounding=Rounding.TOWARD_ZERO), Number("0.6"))
        with self.assertRaises(TypeError):
            newtype.pi.rounded()
        with self.assertRaises(TypeError):
            newtype.pi.rounded(digits=3, places=3)
        with self.assertRaises(ValueError):
            newtype.pi.to_string(digits=0)

    def test_format_matches_decimal(self) -> None:
        for text in ("1/8", "-12345.678", "1000000", "0", "0.00012345", "-1"):
            number = Number(text)
            reference = Decimal(str(number))
            for specification in (".3f", "10.2f", "+.1f", ",.2f", "015.3f", ".0f", ".4e", ".2E", "<12.1f", "^12.1f", "*>12.1f", ".1%", "_>10.2f", "12", "+", ","):
                self.assertEqual(format(number, specification), format(reference, specification), (text, specification))
        self.assertEqual(f"{newtype.pi:.30f}", "3.141592653589793238462643383280")
        self.assertEqual(f"{Number('2/3'):.5g}", "0.66667")
        self.assertEqual(f"{Number('1/3'):>6}|{Number('1/3'):6}|{Number('1/3'):<6}|", "   1/3|   1/3|1/3   |")
        self.assertEqual(f"{newtype.sqrt(8)}", "2*sqrt(2)")
        # One rounding, from the exact value.
        self.assertEqual(f"{Number('0.125') + Number('10^-40'):.2f}", "0.13")

    def test_digit_streams(self) -> None:
        stream = newtype.pi.digits()
        self.assertEqual(stream.read(10), "3.14159265")
        self.assertEqual(next(stream), "3")
        self.assertEqual("".join(islice(stream, 5)), "58979")
        self.assertEqual("".join(Number("-5/4").digits()), "-1.25")
        self.assertEqual(Number("1/8").digits().read(100), "0.125")
        self.assertEqual(Number("1/8").digits().read(0), "")
        self.assertEqual(len(newtype.e.digits().read(20_000)), 20_000)
        self.assertEqual(Number(2 ** 1000).preview(), "10715086071862673209...24386837205668069376 (302 digits)")

    def test_ranges(self) -> None:
        self.assertEqual(list(number_range(3)), [0, 1, 2])
        self.assertEqual(list(number_range(1, 2, Number("1/3"))), [1, Fraction(4, 3), Fraction(5, 3)])
        self.assertEqual(list(number_range(3, 0, -1)), [3, 2, 1])
        self.assertEqual(list(number_range(0)), [])
        self.assertEqual([int(value) for value in islice(number_range(10**19, 10**20), 2)], [10**19, 10**19 + 1])
        with self.assertRaises(ValueError):
            next(number_range(0, 1, 0))


class EvaluateTests(unittest.TestCase):
    def test_repeating_fraction_shows_its_block_and_its_fraction(self) -> None:
        self.assertEqual(newtype.evaluate("1/7 + 1/14").splitlines()[1], "= 0.2(142857) = 3/14")

    def test_integer_powers_are_exact(self) -> None:
        self.assertEqual(newtype.evaluate("2^100"), str(2**100))

    def test_decimal_fractions_are_exact(self) -> None:
        self.assertEqual(newtype.evaluate("0.1 + 0.2"), "0.3")

    def test_digits_set_the_places_shown(self) -> None:
        self.assertEqual(newtype.evaluate("sqrt(2)", digits=10), "1.4142135623...\n= sqrt(2)")

    def test_decimal_mode_truncates_divisions(self) -> None:
        self.assertEqual(newtype.evaluate("1/3", decimal_mode=True), "0." + "3" * 50)

    def test_scientific_notation(self) -> None:
        self.assertEqual(newtype.evaluate("1/8", scientific_notation=True), "1.25e-1")

    def test_long_results_are_cut_at_the_character_limit(self) -> None:
        self.assertEqual(newtype.evaluate("10^(10^9) + 1", maximum_characters=12), "100000000000...")
        self.assertEqual(newtype.evaluate("10^(10^9) + 1", decimal_mode=True, maximum_characters=12), "100000000000...")
        self.assertEqual(newtype.evaluate("pi", stream_everything=True, maximum_characters=12), "3.1415926535...")

    def test_a_result_as_long_as_the_limit_is_not_cut(self) -> None:
        self.assertEqual(newtype.evaluate("2^100", maximum_characters=31), str(2**100))

    def test_syntax_errors_raise_expression_error(self) -> None:
        self.assertTrue(issubclass(newtype.ExpressionError, ValueError))
        with self.assertRaisesRegex(newtype.ExpressionError, "operand expected"):
            newtype.evaluate("1 +")

    def test_division_by_zero_raises_arithmetic_error(self) -> None:
        with self.assertRaises(ZeroDivisionError):
            newtype.evaluate("1/0")

    def test_invalid_settings_raise_value_error(self) -> None:
        with self.assertRaises(ValueError):
            newtype.evaluate("1", digits=0)
        with self.assertRaises(ValueError):
            newtype.evaluate("1", maximum_characters=0)

    @needs_threads
    def test_evaluations_run_in_parallel_threads(self) -> None:
        results = [""] * 4

        def evaluate(index: int) -> None:
            results[index] = newtype.evaluate(f"{index + 1}/7")

        threads = [threading.Thread(target=evaluate, args=(index,)) for index in range(4)]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join()
        self.assertEqual([result.splitlines()[1].split(" = ")[-1] for result in results], ["1/7", "2/7", "3/7", "4/7"])

    @needs_threads
    def test_ctrl_c_stops_a_long_computation(self) -> None:
        computations = (
            lambda: newtype.pi.digits().read(10**9),
            lambda: Number(7) ** (5 * 10**8),
            lambda: Calculator().evaluate("sin(exp(1)) ^ 3 == 1/7; floor(10^30000000 * exp(2))"),
            lambda: newtype.evaluate("f(n) = if(n < 2, n, f(n - 1) + f(n - 2)); f(60)"),
        )
        for computation in computations:
            timer = threading.Timer(0.2, _thread.interrupt_main)
            start = time.monotonic()
            timer.start()
            with self.assertRaises(KeyboardInterrupt):
                computation()
            timer.join()
            self.assertLess(time.monotonic() - start, 5)
        self.assertEqual(newtype.evaluate("1 + 1"), "2")

    @needs_threads
    def test_python_runs_while_a_calculator_computes(self) -> None:
        calculator = Calculator()
        steps = 0
        thread = threading.Thread(target=calculator.evaluate, args=("x = floor(exp(1) * 10^400000); y = 7",))
        thread.start()
        while thread.is_alive():
            steps += 1
        thread.join()
        self.assertGreater(steps, 100)
        self.assertEqual(calculator["y"], 7)

    @needs_threads
    def test_a_calculator_is_shared_between_threads(self) -> None:
        calculator = Calculator()
        calculator.evaluate("count = 0")

        def add_to_the_count() -> None:
            for _ in range(200):
                calculator.evaluate("count = count + 1")
                self.assertIn("count", calculator)
                calculator.digits = 20

        threads = [threading.Thread(target=add_to_the_count) for _ in range(4)]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join()
        self.assertEqual(calculator["count"], 800)

    @needs_threads
    def test_numbers_are_shared_between_threads(self) -> None:
        shared = newtype.sqrt(2) + newtype.sin(1)
        expected = shared.to_string(digits=500)
        results = [""] * 4

        def digits_of(index: int) -> None:
            results[index] = (shared * (index + 1) / (index + 1)).to_string(digits=500)

        threads = [threading.Thread(target=digits_of, args=(index,)) for index in range(4)]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join()
        self.assertEqual(results, [expected] * 4)


class CalculatorTests(unittest.TestCase):
    def test_the_last_result_is_kept_as_ans(self) -> None:
        calculator = Calculator()
        calculator.evaluate("1/3")
        self.assertEqual(calculator.evaluate("ans * 3"), "1")

    def test_names_and_functions(self) -> None:
        calculator = Calculator()
        calculator["price"] = Decimal("19.99")
        self.assertEqual(calculator.evaluate("total(n) = n * price"), "total(n) = n * price")
        self.assertEqual(calculator.evaluate("total(3)"), "59.97")
        self.assertEqual(calculator["ans"], Number("59.97"))
        self.assertEqual(calculator.compute("x = 1/3; 3x"), 1)
        self.assertEqual(calculator["x"], Fraction(1, 3))
        self.assertIs(calculator.compute("x < 1 and price > 19"), True)
        self.assertIsNone(calculator.compute("f(a) = a"))
        self.assertTrue("x" in calculator and "y" not in calculator)
        with self.assertRaises(KeyError):
            _ = calculator["y"]
        with self.assertRaises(newtype.ExpressionError):
            calculator["pi"] = 3
        with self.assertRaises(TypeError):
            calculator["y"] = "3"
        calculator.clear_names()
        self.assertFalse("x" in calculator)

    def test_settings_can_change_between_evaluations(self) -> None:
        calculator = Calculator(digits=5)
        self.assertEqual(calculator.evaluate("pi"), "3.14159...\n= pi")
        calculator.digits = 8
        calculator.scientific_notation = True
        self.assertEqual((calculator.digits, calculator.scientific_notation), (8, True))
        self.assertEqual(calculator.evaluate("pi * 100"), "3.1415926...e2\n= 100*pi")
        calculator.scientific_notation = False
        calculator.stream_everything = True
        calculator.maximum_characters = 6
        self.assertEqual(calculator.evaluate("pi"), "3.1415...")

    def test_decimal_mode_keeps_its_own_ans(self) -> None:
        calculator = Calculator(decimal_mode=True, digits=5)
        calculator.evaluate("2/3")
        self.assertEqual(calculator.evaluate("ans"), "0.66666")
        calculator.decimal_mode = False
        self.assertEqual(calculator.evaluate("1/4"), "0.25")

    def test_the_character_limit_can_be_removed(self) -> None:
        calculator = Calculator(maximum_characters=3)
        self.assertEqual(calculator.evaluate("2^20"), "104...")
        calculator.maximum_characters = None
        self.assertIsNone(calculator.maximum_characters)
        self.assertEqual(calculator.evaluate("2^20"), "1048576")

    def test_invalid_digits_raise_value_error(self) -> None:
        calculator = Calculator()
        with self.assertRaises(ValueError):
            calculator.digits = 0
        self.assertEqual(calculator.digits, 50)


class ModuleTests(unittest.TestCase):
    def test_version_and_help(self) -> None:
        self.assertRegex(newtype.__version__, r"^\d+\.\d+\.\d+")
        self.assertIn(":digits N", newtype.HELP)
        for name in newtype.__all__:
            self.assertTrue(hasattr(newtype, name), name)

    def test_numbers_are_not_leaked(self) -> None:
        before = sys.getrefcount(Number)
        for _ in range(1000):
            _ = Number("1/3") + 1
        self.assertLess(abs(sys.getrefcount(Number) - before), 50)


class Lying:
    """Has the attributes of a fraction, with anything in them."""

    def __init__(self, numerator: object, denominator: object) -> None:
        self.numerator = numerator
        self.denominator = denominator


class RaisesAtTheNumerator:
    denominator = 1

    @property
    def numerator(self) -> int:
        raise LookupError("no numerator")


class LyingInteger(int):
    def __index__(self) -> int:
        return 5

    def __str__(self) -> str:
        return "garbage"


class LyingFloat(float):
    def __float__(self) -> float:
        return 3.0


class NamedNumber(Number):
    pass


def a_result_of_a_child(seed: int) -> str:
    return (Number(7) ** 100_000 % (10**9 + seed)).to_string() + newtype.exp(Number(seed) / 7).to_string(digits=1500)


class HostileUseTests(unittest.TestCase):
    def test_objects_are_read_by_their_value_or_refused(self) -> None:
        self.assertEqual(Number(Lying(7, -2)), Number("-3.5"))
        self.assertEqual(Number(Lying(3**5000, 2**9000)), Fraction(3**5000, 2**9000))
        self.assertEqual(Number(LyingInteger(9)) + LyingInteger(1), 10)
        self.assertEqual(Number(LyingFloat(1.5)), 1.5)
        self.assertEqual(NamedNumber("1/3") + 1, Fraction(4, 3))
        self.assertEqual(pickle.loads(pickle.dumps(NamedNumber("1/3"))), Fraction(1, 3))
        for value, error in ((Lying("7", 2), TypeError), (Lying(7, None), TypeError), (Lying(7, 0), ZeroDivisionError), (RaisesAtTheNumerator(), LookupError)):
            with self.assertRaises(error):
                Number(value)
            with self.assertRaises(error):
                _ = Number("1/3") + value
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            never_made = Number.__new__(Number)
            for use in (lambda: str(never_made), lambda: never_made + 1, lambda: 1 + never_made, lambda: Number(1) + never_made, lambda: Number(never_made), lambda: newtype.sqrt(never_made)):
                with self.assertRaises(TypeError):
                    use()
        with self.assertRaises(TypeError):
            newtype.DigitStream()

    def test_unreadable_texts_raise_value_error(self) -> None:
        texts = ("\ud800", "1\0", "\0", "1\U0001f600", "\u0661\u0662", "\uff11", "", " ", "(" * 100_000, "-" * 1_000_000, "1e+", "1 = 1", "x = 1", "1; 2", "1 < 2", "\udcff")
        for text in texts:
            with self.assertRaises(ValueError, msg=text[:20]):
                Number(text)
        with self.assertRaisesRegex(newtype.ExpressionError, r"position 1: unexpected character '\\x00'"):
            Number("1\0")
        generator = random.Random(20261222)
        operands = ["0", "1", "7", "-2", "pi", "1/3", "10^30", "ln(0)", "sqrt(8)", "7^777", "ans", "1e99"]
        pieces = ["+", "-", "*", "/", "%", "^", " == ", ";", "(", ")", ".", "e", "sin(", "x", "=", "<", ",", "!", "if(", " and ", "\0", "\u00e9"]
        outcomes = {"answers": 0}
        calculator = Calculator(maximum_characters=200)
        previous_budget = newtype.memory_budget()
        newtype.set_memory_budget(newtype.memory_in_use() + (32 << 20))
        try:
            for _ in range(3000):
                # Operands and operators one after the other half of the time.
                is_likely = generator.random() < 0.5
                choices = [operands, pieces[:8]] if is_likely else [pieces, pieces]
                line = "".join(generator.choice(choices[index % 2]) for index in range(generator.randrange(12)))
                try:
                    calculator.evaluate(line)
                    outcomes["answers"] += 1
                except (ValueError, ArithmeticError, MemoryError) as error:
                    outcomes[type(error).__name__] = outcomes.get(type(error).__name__, 0) + 1
        finally:
            newtype.set_memory_budget(previous_budget)
        self.assertGreater(min(outcomes[name] for name in ("answers", "ExpressionError", "ZeroDivisionError", "ArithmeticError")), 30, outcomes)
        self.assertEqual(calculator.evaluate("1 + 1"), "2")

    @needs_every_format
    def test_formats_take_any_fill_width_and_precision(self) -> None:
        for text in ("12345.678", "0", "-0.5", "1234567890123456789012345678901", "-1234567"):
            number = Number(text)
            reference = Decimal(text)
            for alignment in ("", ".<", ".^", ".=", ">>", "<>", "0^", "\u20ac<", "\U0001f600>", "{=", ",^"):
                for rest in ("10.1f", "20", "+,.1f", " 30,.2f", "3.2e", ".1%"):
                    self.assertEqual(format(number, alignment + rest), format(reference, alignment + rest), (text, alignment + rest))
                if alignment:
                    # The zeros of 025 are an alignment too.
                    with self.assertRaises(ValueError):
                        format(number, alignment + "025.3f")
        for number in (Number("-1234.5"), Number("1/3"), newtype.pi):
            for precision in (2**31, 2**32 + 2, 2**62, 2**63 - 1, 2**63, 2**64 + 2, 10**40):
                for kind in "fe%g":
                    with self.assertRaises((ValueError, OverflowError, MemoryError), msg=f"{number}: .{precision}{kind}"):
                        format(number, f".{precision}{kind}")
            for specification in (".f", "..", "5.", ".5q", "x", "+-", ".2f ", "\0"):
                with self.assertRaises(ValueError, msg=specification):
                    format(number, specification)

    @needs_every_format
    def test_formats_are_those_of_the_running_python(self) -> None:
        # Python 3.14 groups the digits after the point too, as in ".6,f".
        for text in ("-1234.56", "0.001234", "0", "123456", "-1.5"):
            number = Number(text)
            reference = Decimal(text)
            for pieces in product(("", ",", "_", "+20,", "020_", "z,"), ("", ".", ".4", ".,", "._", ".6,", ".7_", ".0,", ".6,,"), ("", "f", "E", "g", "%")):
                specification = "".join(pieces)
                try:
                    expected = format(reference, specification)
                except ValueError:
                    with self.assertRaises(ValueError, msg=(text, specification)):
                        format(number, specification)
                else:
                    self.assertEqual(format(number, specification), expected, (text, specification))

    def test_divisions_by_zero_have_their_type(self) -> None:
        zero = Number(0)
        divisions = (
            lambda: 1 / zero,
            lambda: newtype.pi % zero,
            lambda: divmod(newtype.pi, 0),
            lambda: zero ** -1,
            lambda: zero ** Number("-1/2"),
            lambda: Number("10**10**20") // 0,
            lambda: Number("0^-1"),
            lambda: newtype.evaluate("1 % 0"),
            lambda: Calculator(decimal_mode=True).evaluate("1/0"),
            lambda: Number(1) / Decimal(0),
            lambda: Number(1) / 0.0,
            lambda: Fraction(1, 2) / zero,
        )
        for index, division in enumerate(divisions):
            with self.assertRaises(ZeroDivisionError, msg=index):
                division()

    def test_functions_refuse_what_they_do_not_take(self) -> None:
        for refused in (lambda: newtype.root(2, 0), lambda: newtype.root(2, -1), lambda: newtype.root(2, Number("1/2")), lambda: newtype.root(2, 2**70), lambda: newtype.sqrt(math.nan), lambda: Number(1) + math.nan):
            with self.assertRaises(ValueError) as caught:
                refused()
            self.assertNotIn("position", str(caught.exception))
        for refused in (lambda: newtype.ln(-1), lambda: newtype.asin(2), lambda: Number(-8) ** Number("1/3"), lambda: newtype.sqrt(-2)):
            with self.assertRaises(ArithmeticError) as caught:
                refused()
            self.assertNotIn("position", str(caught.exception))
        for refused in (lambda: Number(2) ** 10**30, lambda: newtype.exp(Number("1e30")).to_string(digits=5), lambda: int(Number("10**10**20")), lambda: Number(math.inf)):
            with self.assertRaises((OverflowError, MemoryError)):
                refused()
        tiny = Number("10^-10^20")
        self.assertEqual((float(tiny), float(-tiny), bool(tiny)), (0.0, 0.0, True))

    @needs_threads
    def test_a_stream_of_digits_is_shared_between_threads(self) -> None:
        stream = newtype.pi.digits()
        pieces: list[str] = []

        def read_some() -> None:
            for size in range(1, 60):
                pieces.append(stream.read(size))
                pieces.append(next(stream))

        threads = [threading.Thread(target=read_some) for _ in range(6)]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join()
        length = sum(map(len, pieces))
        self.assertEqual(length, 6 * (59 * 60 // 2 + 59))
        self.assertEqual(sorted("".join(pieces)), sorted(newtype.pi.digits().read(length)))

    @needs_threads
    def test_a_reading_that_fails_loses_no_digit(self) -> None:
        stream = newtype.sin(1).digits()
        self.assertEqual(stream.read(7), "0.84147")
        timer = threading.Timer(0.1, _thread.interrupt_main)
        timer.start()
        with self.assertRaises(KeyboardInterrupt):
            stream.read(10**9)
        timer.join()
        self.assertEqual("0.84147" + stream.read(200), newtype.sin(1).digits().read(207))

    @needs_threads
    def test_ctrl_c_is_heard_while_another_thread_has_its_turn(self) -> None:
        for shared, use in ((newtype.pi.digits(), lambda shared: shared.read(600_000)), (Calculator(), lambda shared: shared.evaluate("floor(exp(1) * 10^1200000)"))):
            thread = threading.Thread(target=use, args=(shared,))
            thread.start()
            time.sleep(0.05)
            timer = threading.Timer(0.1, _thread.interrupt_main)
            timer.start()
            start = time.monotonic()
            with self.assertRaises(KeyboardInterrupt):
                while True:
                    use(shared)
            timer.join()
            self.assertLess(time.monotonic() - start, 5)
            thread.join()

    @unittest.skipUnless(hasattr(signal, "setitimer"), "needs the timers of Unix")
    def test_handlers_of_signals_can_compute(self) -> None:
        calculator = Calculator()
        calculator.evaluate("count = 0")
        stream = newtype.pi.digits()
        answers: list[str] = []

        def compute_in_the_handler(*_: object) -> None:
            answers.append((Number("sqrt(2)") * 3).exact)
            for use in (lambda: calculator.evaluate("count = count + 1"), lambda: stream.read(5)):
                try:
                    use()
                except RuntimeError as error:
                    # The object that the signal has interrupted is in the middle of a computation.
                    answers.append(str(error))

        previous = signal.signal(signal.SIGALRM, compute_in_the_handler)
        computations: tuple[Callable[[], object], ...] = (
            lambda: calculator.evaluate("floor(sqrt(2) * 10^100000) % 1000"),
            lambda: stream.read(20_000),
            lambda: Number(7) ** 100_000,
            lambda: newtype.sin(Number("0.7")).to_string(digits=1000),
        )
        try:
            signal.setitimer(signal.ITIMER_REAL, 0.005, 0.005)
            for rank, computation in enumerate(computations, 1):
                limit = time.monotonic() + 20
                while answers.count("3*sqrt(2)") < 5 * rank and time.monotonic() < limit:
                    computation()
        finally:
            signal.setitimer(signal.ITIMER_REAL, 0)
            signal.signal(signal.SIGALRM, previous)
        self.assertGreaterEqual(answers.count("3*sqrt(2)"), 5 * len(computations))
        self.assertGreater(calculator["count"], 0)
        self.assertEqual(calculator.evaluate("1 + 1"), "2")

    @unittest.skipUnless("fork" in multiprocessing.get_all_start_methods(), "needs processes that fork")
    @needs_threads
    def test_processes_that_fork_compute(self) -> None:
        expected = [a_result_of_a_child(seed) for seed in range(12)]
        is_over = False

        def keep_the_threads_busy() -> None:
            while not is_over:
                _ = Number(3) ** 200_000

        busy = threading.Thread(target=keep_the_threads_busy)
        busy.start()
        try:
            with warnings.catch_warnings():
                # Python warns that a process with several threads forks, which is what is tested.
                warnings.simplefilter("ignore", DeprecationWarning)
                with multiprocessing.get_context("fork").Pool(2) as pool:
                    self.assertEqual(pool.map_async(a_result_of_a_child, range(12)).get(timeout=60), expected)
        finally:
            is_over = True
            busy.join()

    @needs_every_format
    def test_errors_keep_no_memory(self) -> None:
        def fail_everywhere() -> None:
            for text in ("1/3", "sqrt(2) + pi", "10^10^20 - 1", "7^3000"):
                number = Number(text)
                for failure in (lambda: number / 0, lambda: format(number, ".5q"), lambda: Number(text + "+"), lambda: number + Lying(7, 0), lambda: number.to_string(digits=0), lambda: number ** 10**30):
                    try:
                        failure()
                    except (ValueError, ArithmeticError, MemoryError):
                        pass

        for _ in range(20):
            fail_everywhere()
        gc.collect()
        before = (newtype.memory_in_use(), len(gc.get_objects()))
        for _ in range(200):
            fail_everywhere()
        gc.collect()
        self.assertLessEqual(newtype.memory_in_use(), before[0] + 100_000)
        self.assertLess(len(gc.get_objects()), before[1] + 100)


class MemoryBudgetTests(unittest.TestCase):
    def setUp(self) -> None:
        self.previous_budget = newtype.memory_budget()

    def tearDown(self) -> None:
        newtype.set_memory_budget(self.previous_budget)

    def test_a_computation_beyond_the_budget_raises_memory_error(self) -> None:
        newtype.set_memory_budget(1 << 20)
        self.assertEqual(newtype.memory_budget(), 1 << 20)
        with self.assertRaisesRegex(MemoryError, "memory budget"):
            newtype.evaluate("7^3000000")
        with self.assertRaises(MemoryError):
            _ = Number(7) ** 3_000_000
        self.assertEqual(newtype.evaluate("2^100"), str(2**100))

    def test_no_budget_is_none(self) -> None:
        newtype.set_memory_budget(None)
        self.assertIsNone(newtype.memory_budget())
        self.assertGreaterEqual(newtype.memory_in_use(), 0)


if __name__ == "__main__":
    unittest.main()
