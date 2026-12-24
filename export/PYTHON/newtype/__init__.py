"""NewType: exact numbers of any size. Number('1/3') * 3 == 1, sqrt(2) ** 2 == 2, Number('10**10**30') - 1 has every digit."""

from collections.abc import Iterator
from decimal import Decimal
from fractions import Fraction
from numbers import Number as _AbstractNumber

from ._newtype import (
    HELP,
    Calculator,
    DigitStream,
    ExpressionError,
    Number,
    Rounding,
    Undecidable,
    __version__,
    acos,
    asin,
    atan,
    cbrt,
    cos,
    cosh,
    decision_digits,
    e,
    evaluate,
    exp,
    ln,
    log,
    log2,
    log10,
    memory_budget,
    memory_in_use,
    pi,
    root,
    set_decision_digits,
    set_memory_budget,
    sin,
    sinh,
    sqrt,
    tan,
    tanh,
)

_AbstractNumber.register(Number)

_Operand = Number | int | float | Fraction | Decimal


def number_range(start: _Operand, stop: _Operand | None = None, step: _Operand = 1) -> Iterator[Number]:
    """The numbers from start, 0 by default, up to stop excluded: number_range(1, Number('10^19')), number_range(0, 1, Number('1/3'))."""
    first, end = (Number(0), Number(start)) if stop is None else (Number(start), Number(stop))
    increment = Number(step)
    if not increment:
        raise ValueError("the step of number_range() must not be zero")
    value = first
    if increment > 0:
        while value < end:
            yield value
            value += increment
    else:
        while value > end:
            yield value
            value += increment


__all__ = [
    "HELP",
    "Calculator",
    "DigitStream",
    "ExpressionError",
    "Number",
    "Rounding",
    "Undecidable",
    "__version__",
    "acos",
    "asin",
    "atan",
    "cbrt",
    "cos",
    "cosh",
    "decision_digits",
    "e",
    "evaluate",
    "exp",
    "ln",
    "log",
    "log2",
    "log10",
    "memory_budget",
    "memory_in_use",
    "number_range",
    "pi",
    "root",
    "set_decision_digits",
    "set_memory_budget",
    "sin",
    "sinh",
    "sqrt",
    "tan",
    "tanh",
]
