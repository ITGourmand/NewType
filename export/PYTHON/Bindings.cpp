#include "NewType/Calculator.hpp"
#include "NewType/Errors.hpp"
#include "NewType/Hexadecimal.hpp"
#include "NewType/Interruption.hpp"
#include "NewType/MemoryBudget.hpp"
#include "NewType/NewMath.hpp"
#include "NewType/Number.hpp"
#include "NewType/Preview.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <nanobind/nanobind.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/string_view.h>
#include <nanobind/stl/unique_ptr.h>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

namespace nb = nanobind;
using namespace nb::literals;
using NewType::Calculator;
using NewType::Integer;
using NewType::Number;
using NewType::Precision;
using NewType::Rational;
using NewType::RoundingMode;

namespace {

constexpr std::uint64_t defaultMaximumCharacters = 1'000'000;

[[noreturn]] void raise(PyObject* type, const std::string& message)
{
    PyErr_SetString(type, message.c_str());
    throw nb::python_error();
}

[[noreturn]] void raiseUnsupportedType(nb::handle object)
{
    raise(PyExc_TypeError, "a number is expected, not " + nb::cast<std::string>(nb::type_name(object.type())));
}

// ─── Long computations ───────────────────────────────────────────────────────

// Other threads run, and Ctrl-C is heard, during the computations that are long enough to be worth it.
constexpr std::uint64_t mostDigitsOfAShortNumber = 2000;
bool isLong(const Number& number)
{
    return !number.isRational() || number.rational().numerator().significantDigitCount() + number.rational().denominator().significantDigitCount() > mostDigitsOfAShortNumber;
}
bool isLong(const Number& number, const Precision& precision) { return isLong(number) || precision.count() > static_cast<std::int64_t>(mostDigitsOfAShortNumber); }

// The time between two looks at the signals of Python.
constexpr auto signalPeriod = std::chrono::milliseconds(50);

// Lets the other threads of Python run during a computation, that Ctrl-C can still stop.
class InterpreterRelease {
public:
    InterpreterRelease() noexcept = default;
    ~InterpreterRelease() { isInUse = wasInUse_; }
    InterpreterRelease(const InterpreterRelease&) = delete;
    InterpreterRelease& operator=(const InterpreterRelease&) = delete;

    // The computations call it: several times a second, the handlers of the signals of Python have their turn.
    static void runSignalHandlers()
    {
        thread_local std::chrono::steady_clock::time_point next;
        if (!isInUse) {
            return;
        }
        if (const auto now = std::chrono::steady_clock::now(); now >= next) {
            next = now + signalPeriod;
            const nb::gil_scoped_acquire acquire;
            if (PyErr_CheckSignals() != 0) {
                throw nb::python_error();
            }
        }
    }

private:
    static inline thread_local bool isInUse = false;
    // The handler of a signal may compute too, in the middle of a computation of its thread.
    const bool wasInUse_ = std::exchange(isInUse, true);
    nb::gil_scoped_release release_;
};

template <class Computation>
auto computed(bool releaseTheInterpreter, Computation&& computation)
{
    if (!releaseTheInterpreter) {
        return computation();
    }
    const InterpreterRelease release;
    return computation();
}

// The threads that share an object use it one after the other.
class Turns {
public:
    class Turn {
    public:
        // The interpreter is free while this thread waits: the one whose turn it is needs it now and then.
        explicit Turn(Turns& turns)
            : turns_(turns)
        {
            if (turns_.current_ == std::this_thread::get_id()) {
                raise(PyExc_RuntimeError, "this object is in use by the computation that the handler of a signal stopped for a moment");
            }
            while (!turns_.mutex_.try_lock()) {
                {
                    const nb::gil_scoped_release release;
                    if (turns_.mutex_.try_lock_for(signalPeriod)) {
                        break;
                    }
                }
                if (PyErr_CheckSignals() != 0) {
                    throw nb::python_error();
                }
            }
            turns_.current_ = std::this_thread::get_id();
        }
        ~Turn()
        {
            turns_.current_ = std::thread::id();
            turns_.mutex_.unlock();
        }
        Turn(const Turn&) = delete;
        Turn& operator=(const Turn&) = delete;

    private:
        Turns& turns_;
    };

private:
    std::timed_mutex mutex_;
    std::atomic<std::thread::id> current_{};
};

// ─── Between Python numbers and numbers ──────────────────────────────────────

nb::object checked(PyObject* result)
{
    if (result == nullptr) {
        throw nb::python_error();
    }
    return nb::steal(result);
}

// The attribute of an object, nothing when it has none.
nb::object attributeOf(nb::handle object, const char* name)
{
    PyObject* const attribute = PyObject_GetAttrString(object.ptr(), name);
    if (attribute == nullptr) {
        if (PyErr_ExceptionMatches(PyExc_AttributeError) == 0) {
            throw nb::python_error();
        }
        PyErr_Clear();
    }
    return nb::steal(attribute);
}

// Raises UnicodeEncodeError for half of a surrogate pair.
std::string textOf(nb::handle text)
{
    Py_ssize_t length = 0;
    const char* const characters = PyUnicode_AsUTF8AndSize(text.ptr(), &length);
    if (characters == nullptr) {
        throw nb::python_error();
    }
    return std::string(characters, static_cast<std::size_t>(length));
}

Integer integerOfPythonInt(nb::handle object)
{
    int overflow = 0;
    const long long small = PyLong_AsLongLongAndOverflow(object.ptr(), &overflow);
    if (overflow == 0) {
        if (small == -1 && PyErr_Occurred() != nullptr) {
            throw nb::python_error();
        }
        return Integer(small);
    }
    // Base 16 has no limit of digits, and takes a time proportional to them.
    const std::string text = nb::cast<std::string>(checked(PyNumber_ToBase(object.ptr(), 16)));
    return computed(text.size() > mostDigitsOfAShortNumber, [&] { return NewType::integerFromHexadecimal(text); });
}

nb::object pythonIntOf(const Integer& value)
{
    constexpr std::int64_t mostDigitsOfAWord = 18;
    if (value.isZero() || value.leadingDigitExponent() < mostDigitsOfAWord) {
        return checked(PyLong_FromLongLong(value.toInt64()));
    }
    const std::string text = computed(value.significantDigitCount() > mostDigitsOfAShortNumber, [&] { return NewType::toHexadecimal(value); });
    return checked(PyLong_FromString(text.c_str(), nullptr, 16));
}

// The exact value of the double, like fractions.Fraction and decimal.Decimal.
Rational rationalOfDouble(double value)
{
    if (std::isnan(value)) {
        raise(PyExc_ValueError, "cannot convert NaN to a number");
    }
    if (std::isinf(value)) {
        raise(PyExc_OverflowError, "cannot convert infinity to a number");
    }
    constexpr int mantissaBits = 53;
    int exponent = 0;
    const double mantissa = std::frexp(value, &exponent);
    return Rational(Integer(static_cast<std::int64_t>(std::ldexp(mantissa, mantissaBits)))) * NewType::Math::power(Rational(2), exponent - mantissaBits);
}

bool isDecimal(nb::handle object)
{
    // Only a program that has imported decimal can hold one.
    const nb::dict modules = nb::module_::import_("sys").attr("modules");
    return modules.contains("decimal") && nb::isinstance(object, modules["decimal"].attr("Decimal"));
}

// The number of any Python object that is one, nothing for the others.
std::optional<Number> numberOf(nb::handle object)
{
    if (nb::isinstance<Number>(object)) {
        if (!nb::inst_ready(object)) {
            raise(PyExc_TypeError, "this Number has no value: its __init__() was not called");
        }
        return nb::cast<const Number&>(object);
    }
    if (PyLong_Check(object.ptr())) {
        return Number(integerOfPythonInt(object));
    }
    if (PyFloat_Check(object.ptr())) {
        return Number(rationalOfDouble(PyFloat_AsDouble(object.ptr())));
    }
    if (PyType_Check(object.ptr())) {
        return std::nullopt;
    }
    if (const nb::object numerator = attributeOf(object, "numerator"); numerator.is_valid()) {
        if (const nb::object denominator = attributeOf(object, "denominator"); denominator.is_valid()) {
            return Number(Rational(integerOfPythonInt(checked(PyNumber_Index(numerator.ptr()))), integerOfPythonInt(checked(PyNumber_Index(denominator.ptr())))));
        }
    }
    if (isDecimal(object)) {
        if (!nb::cast<bool>(object.attr("is_finite")())) {
            raise(PyExc_ValueError, "cannot convert " + nb::cast<std::string>(nb::str(object)) + " to a number");
        }
        return Number::fromDecimalLiteral(nb::cast<std::string>(nb::str(object)));
    }
    return std::nullopt;
}

Number requireNumber(nb::handle object)
{
    if (std::optional<Number> number = numberOf(object)) {
        return std::move(*number);
    }
    raiseUnsupportedType(object);
}

nb::object pythonResultOf(const std::optional<std::variant<Number, bool>>& result)
{
    if (!result) {
        return nb::none();
    }
    return std::visit([](const auto& value) { return nb::cast(value); }, *result);
}

// ─── Operators ───────────────────────────────────────────────────────────────

using BinaryOperation = Number (*)(const Number&, const Number&);

// Rounded towards minus infinity, like the quotient of Python integers and fractions: the remainder has the sign of
// the divisor.
Number floorQuotient(const Number& dividend, const Number& divisor)
{
    const Number quotient = Number::integerQuotient(dividend, divisor);
    const bool isAbove = dividend.signum() * divisor.signum() < 0 && quotient * divisor != dividend;
    return isAbove ? quotient - 1 : quotient;
}

Number floorRemainder(const Number& dividend, const Number& divisor)
{
    const Number remainder = Number::remainder(dividend, divisor);
    return remainder.signum() * divisor.signum() < 0 ? remainder + divisor : remainder;
}

Number powerOf(const Number& base, const Number& exponent) { return NewType::Math::power(base, exponent); }

// A power is as long as its exponent is large.
template <BinaryOperation operation>
bool isLongOperation(const Number& left, const Number& right)
{
    constexpr int largestExponentOfAShortPower = 100;
    const bool isLongPower = operation == &powerOf && right.isRational() && NewType::Math::abs(right.rational()) > largestExponentOfAShortPower;
    return isLongPower || isLong(left) || isLong(right);
}

template <BinaryOperation operation>
nb::object leftOperator(const Number& self, nb::handle other)
{
    const std::optional<Number> right = numberOf(other);
    return right ? nb::cast(computed(isLongOperation<operation>(self, *right), [&] { return operation(self, *right); })) : nb::borrow(Py_NotImplemented);
}

template <BinaryOperation operation>
nb::object rightOperator(const Number& self, nb::handle other)
{
    const std::optional<Number> left = numberOf(other);
    return left ? nb::cast(computed(isLongOperation<operation>(*left, self), [&] { return operation(*left, self); })) : nb::borrow(Py_NotImplemented);
}

template <bool selfIsTheDividend>
nb::object divisionWithRemainder(const Number& self, nb::handle other)
{
    const std::optional<Number> number = numberOf(other);
    if (!number) {
        return nb::borrow(Py_NotImplemented);
    }
    const Number& dividend = selfIsTheDividend ? self : *number;
    const Number& divisor = selfIsTheDividend ? *number : self;
    const auto [quotient, remainder] = computed(isLong(self) || isLong(*number), [&] {
        Number whole = floorQuotient(dividend, divisor);
        Number rest = dividend - divisor * whole;
        return std::pair(std::move(whole), std::move(rest));
    });
    return nb::make_tuple(quotient, remainder);
}

enum class Comparison {
    Less,
    LessOrEqual,
    Equal,
    NotEqual,
    Greater,
    GreaterOrEqual
};

template <Comparison comparison>
nb::object compared(const Number& self, nb::handle other)
{
    int order = 0;
    if (PyFloat_Check(other.ptr()) && !std::isfinite(PyFloat_AsDouble(other.ptr()))) {
        const double value = PyFloat_AsDouble(other.ptr());
        if (std::isnan(value)) {
            return nb::bool_(comparison == Comparison::NotEqual);
        }
        order = value > 0 ? -1 : 1;
    } else {
        const std::optional<Number> right = numberOf(other);
        if (!right) {
            return nb::borrow(Py_NotImplemented);
        }
        order = computed(isLong(self) || isLong(*right), [&] { return Number::compare(self, *right); });
    }
    switch (comparison) {
    case Comparison::Less:
        return nb::bool_(order < 0);
    case Comparison::LessOrEqual:
        return nb::bool_(order <= 0);
    case Comparison::Equal:
        return nb::bool_(order == 0);
    case Comparison::NotEqual:
        return nb::bool_(order != 0);
    case Comparison::Greater:
        return nb::bool_(order > 0);
    case Comparison::GreaterOrEqual:
        break;
    }
    return nb::bool_(order >= 0);
}

// ─── Properties and conversions ──────────────────────────────────────────────

const Rational& requireFraction(const Number& number)
{
    if (!number.isRational()) {
        raise(PyExc_ValueError, number.isGiant() ? "the numerator and the denominator of this number are too long to be stored" : "an irrational number has no numerator and no denominator");
    }
    return number.rational();
}

bool isInteger(const Number& number) { return number.isRational() ? number.rational().isInteger() : number.isGiant() && number.giant().isInteger(); }

nb::object toPythonInt(const Number& number, RoundingMode mode)
{
    const Number rounded = computed(isLong(number), [&] { return number.rounded(mode); });
    if (!rounded.isRational()) {
        raise(PyExc_OverflowError, "the integer has too many digits to be stored");
    }
    return pythonIntOf(rounded.rational().numerator());
}

double toPythonFloat(const Number& number)
{
    const double value = computed(isLong(number), [&] { return number.toDouble(); });
    if (std::isinf(value)) {
        raise(PyExc_OverflowError, "the number is too large to convert to float");
    }
    return value;
}

// hash(1) == hash(1.0) == hash(Fraction(1)): the library hashes a number like Python does, for which -1 is an error.
Py_hash_t hashOf(const Number& number)
{
    static_assert(sizeof(void*) == 8, "the hashes of 32-bit Python are different");
    const auto hash = static_cast<Py_hash_t>(computed(isLong(number), [&] { return std::hash<Number>()(number); }));
    return hash == -1 ? -2 : hash;
}

Precision precisionOf(std::optional<std::int64_t> digits, std::optional<std::int64_t> places, RoundingMode rounding)
{
    if (digits.has_value() == places.has_value()) {
        raise(PyExc_TypeError, "one of digits and places is expected");
    }
    return digits ? Precision::significantDigits(*digits, rounding) : Precision::decimalPlaces(*places, rounding);
}

std::string readableTextOf(const Number& number)
{
    return computed(isLong(number), [&] { return number.toReadableString(); });
}

std::string toText(const Number& number, std::optional<std::int64_t> digits, std::optional<std::int64_t> places, RoundingMode rounding, bool scientific)
{
    if (!digits && !places && !scientific) {
        return readableTextOf(number);
    }
    const Precision precision = precisionOf(digits, places, rounding);
    return computed(isLong(number, precision), [&] {
        const Number rounded = number.rounded(precision);
        if (!rounded.isRational()) {
            return rounded.toExactString();
        }
        const NewType::Decimal decimal = rounded.toDecimal(precision);
        const std::string text = decimal.toString(scientific && !decimal.isZero());
        // Exactly the places asked for: "2.50".
        return places && !scientific ? NewType::Internal::withPlaces(text, *places) : text;
    });
}

// What a specification of Python says about the digits:
// [[fill]align][sign]["z"]["#"]["0"][width][grouping]["." precision[grouping]][type].
struct FormatSpecification {
    bool hasAlignment = false;
    std::optional<std::int64_t> precision;
    // Nothing for another specification, which Python refuses.
    char type = '\0';
};

FormatSpecification readSpecification(std::string_view text)
{
    std::size_t cursor = 0;
    const auto isAt = [&](std::size_t position, std::string_view characters) { return position < text.size() && characters.find(text[position]) != std::string_view::npos; };
    const auto skip = [&](std::string_view characters) { cursor += isAt(cursor, characters) ? 1 : 0; };
    constexpr std::string_view alignments = "<>=^";
    constexpr std::string_view digits = "0123456789";

    FormatSpecification specification;
    // Any character may fill the width, whose other bytes follow the first one in UTF-8.
    std::size_t fillEnd = text.empty() ? 0 : 1;
    while (fillEnd < text.size() && (static_cast<unsigned char>(text[fillEnd]) & 0xC0) == 0x80) {
        ++fillEnd;
    }
    if (isAt(fillEnd, alignments)) {
        cursor = fillEnd + 1;
    } else {
        skip(alignments);
    }
    specification.hasAlignment = cursor != 0;
    skip("+- ");
    skip("z");
    skip("#");
    while (isAt(cursor, digits)) {
        ++cursor;
    }
    skip(",_");
    if (isAt(cursor, ".")) {
        const std::size_t firstDigit = ++cursor;
        std::int64_t precision = 0;
        for (; isAt(cursor, digits); ++cursor) {
            precision = precision * 10 + (text[cursor] - '0');
            if (precision > static_cast<std::int64_t>(NewType::defaultMaximumStringLength)) {
                raise(PyExc_ValueError, "the precision of the format is too large");
            }
        }
        if (cursor != firstDigit) {
            specification.precision = precision;
        }
        skip(",_");
    }
    if (cursor + 1 == text.size() && isAt(cursor, "eEfFgGn%")) {
        specification.type = text[cursor];
    }
    return specification;
}

// Rounds once to what the specification shows, then leaves signs, separators and alignment to decimal.Decimal.
nb::object formatted(const Number& number, const std::string& specification)
{
    const nb::object format = nb::module_::import_("builtins").attr("format");
    const auto [hasAlignment, count, last] = readSpecification(specification);
    if (last == '\0' && !count) {
        const std::string text = readableTextOf(number);
        const bool isDecimalText = text.find_first_not_of("-0123456789.") == std::string::npos;
        if (isDecimalText && !specification.empty()) {
            return format(nb::module_::import_("decimal").attr("Decimal")(text), specification);
        }
        // A text aligned to the right, as numbers are.
        return format(nb::str(text.c_str()), specification.empty() || hasAlignment ? specification : ">" + specification);
    }
    constexpr std::int64_t defaultCount = 6;
    const std::int64_t shown = count.value_or(defaultCount);
    Number value = number;
    Precision precision = Precision::significantDigits(std::max<std::int64_t>(shown, 1));
    if (last == 'f' || last == 'F') {
        precision = Precision::decimalPlaces(shown);
    } else if (last == '%') {
        precision = Precision::decimalPlaces(shown + 2);
    } else if (last == 'e' || last == 'E') {
        precision = Precision::significantDigits(shown + 1);
    }
    const std::string text = computed(isLong(value, precision), [&] { return value.toDecimal(precision).toString(true); });
    return format(nb::module_::import_("decimal").attr("Decimal")(text), specification);
}

// ─── Digits ──────────────────────────────────────────────────────────────────

// The decimal text of a number, read as far as wanted.
class DigitStream {
public:
    explicit DigitStream(const Number& number)
        : reader_(number.openDigitStream())
    {
    }

    [[nodiscard]] std::string read(std::uint64_t count)
    {
        const Turns::Turn turn(turns_);
        return computed(!reader_.hasRead(count), [&] { return reader_.read(count); });
    }

    [[nodiscard]] std::string next()
    {
        std::string character = read(1);
        return !character.empty() ? character : throw nb::stop_iteration();
    }

private:
    Turns turns_;
    NewType::Internal::TextStreamReader reader_;
};

// ─── Functions ───────────────────────────────────────────────────────────────

Number called(std::string_view function, const std::vector<Number>& arguments)
{
    const InterpreterRelease release;
    try {
        return NewType::Expressions::NumberTraits().call(function, arguments, 0);
    } catch (const NewType::Expressions::ExpressionError& error) {
        // There is no expression here, where the error would have a position.
        throw std::invalid_argument(error.reason());
    }
}

template <std::size_t length>
struct FunctionName {
    char text[length];
    consteval FunctionName(const char (&name)[length]) { std::copy_n(name, length, text); } // NOLINT: implicit on purpose
};

template <FunctionName name>
Number functionOf(nb::handle value)
{
    return called(name.text, {requireNumber(value)});
}

// ─── The calculator ──────────────────────────────────────────────────────────

// A calculator that threads can share: one statement at a time, while the rest of Python runs.
class CalculatorSession {
public:
    explicit CalculatorSession(const NewType::CalculatorSettings& settings)
        : calculator_(settings)
    {
    }

    // The action runs without the interpreter: no Python object in it, nor in its result.
    template <class Action>
    auto with(Action&& action)
    {
        const Turns::Turn turn(turns_);
        const InterpreterRelease release;
        return action(calculator_);
    }

private:
    Calculator calculator_;
    Turns turns_;
};

NewType::CalculatorSettings settingsOf(std::int64_t digits, bool scientificNotation, bool decimalMode, bool streamEverything, std::optional<std::uint64_t> maximumCharacters)
{
    return {
        .digits = digits,
        .scientificNotation = scientificNotation,
        .decimalMode = decimalMode,
        .streamEverything = streamEverything,
        .maximumCharacters = maximumCharacters.value_or(NewType::unlimitedCharacters),
    };
}

std::optional<std::uint64_t> characterLimitOf(CalculatorSession& session)
{
    const std::uint64_t maximumCharacters = session.with([](const Calculator& calculator) { return calculator.settings().maximumCharacters; });
    return maximumCharacters == NewType::unlimitedCharacters ? std::nullopt : std::optional(maximumCharacters);
}

template <auto setting>
auto settingOf(CalculatorSession& session)
{
    return session.with([](const Calculator& calculator) { return calculator.settings().*setting; });
}

template <auto setter, class Setting>
void changeSetting(CalculatorSession& session, Setting value)
{
    session.with([&](Calculator& calculator) { (calculator.*setter)(value); });
}

nb::object valueOfName(CalculatorSession& session, std::string_view name)
{
    const std::optional<std::variant<Number, bool>> value = session.with([&](const Calculator& calculator) { return calculator.valueOf(name); });
    if (!value) {
        raise(PyExc_KeyError, std::string(name));
    }
    return pythonResultOf(value);
}

void translateErrors(const std::exception_ptr& exception, void*)
{
    try {
        std::rethrow_exception(exception);
    } catch (const NewType::DivisionByZero& error) {
        PyErr_SetString(PyExc_ZeroDivisionError, error.what());
    } catch (const std::domain_error& error) {
        PyErr_SetString(PyExc_ArithmeticError, error.what());
    } catch (const NewType::MemoryBudgetExceeded& error) {
        PyErr_SetString(PyExc_MemoryError, error.what());
    } catch (const std::length_error& error) {
        PyErr_SetString(PyExc_OverflowError, error.what());
    } catch (const std::out_of_range& error) {
        PyErr_SetString(PyExc_OverflowError, error.what());
    }
}

std::optional<std::uint64_t> budgetOrNone(std::uint64_t bytes) { return bytes == NewType::unlimitedMemoryBudget ? std::nullopt : std::optional(bytes); }

void bindNumber(nb::module_& module)
{
    nb::class_<DigitStream>(module, "DigitStream", "The decimal text of a number, one character at a time or by read(count), for as long as it is read.")
        .def("read", &DigitStream::read, "count"_a, "The next `count` characters, fewer at the end of a finite text.")
        .def("__iter__", [](nb::handle self) { return nb::borrow(self); }, nb::sig("def __iter__(self) -> DigitStream"))
        .def("__next__", &DigitStream::next);

    nb::class_<Number>(module, "Number",
        "An exact number of any size: a fraction, a number written with roots, pi, e and functions, or a number with "
        "too many digits to store such as 10**10**30 - 1. Built from an int, a float (its exact value), a Fraction, a "
        "Decimal, or the text of an expression: Number('1/3'), Number('sqrt(8) / 2'). It works with the operators and "
        "the numbers of Python; // and % round towards minus infinity, as they do for int and Fraction.")
        .def(
            "__init__",
            [](Number* number, nb::handle value) {
                if (PyUnicode_Check(value.ptr())) {
                    const std::string text = textOf(value);
                    new (number) Number(computed(true, [&] { return Number(text); }));
                } else {
                    new (number) Number(requireNumber(value));
                }
            },
            "value"_a.none() = 0, nb::sig("def __init__(self, value: object = 0) -> None"))
        .def("__add__", &leftOperator<&Number::add>, nb::is_operator(), nb::sig("def __add__(self, arg: object, /) -> Number"))
        .def("__radd__", &rightOperator<&Number::add>, nb::is_operator(), nb::sig("def __radd__(self, arg: object, /) -> Number"))
        .def("__sub__", &leftOperator<&Number::subtract>, nb::is_operator(), nb::sig("def __sub__(self, arg: object, /) -> Number"))
        .def("__rsub__", &rightOperator<&Number::subtract>, nb::is_operator(), nb::sig("def __rsub__(self, arg: object, /) -> Number"))
        .def("__mul__", &leftOperator<&Number::multiply>, nb::is_operator(), nb::sig("def __mul__(self, arg: object, /) -> Number"))
        .def("__rmul__", &rightOperator<&Number::multiply>, nb::is_operator(), nb::sig("def __rmul__(self, arg: object, /) -> Number"))
        .def("__truediv__", &leftOperator<&Number::divide>, nb::is_operator(), nb::sig("def __truediv__(self, arg: object, /) -> Number"))
        .def("__rtruediv__", &rightOperator<&Number::divide>, nb::is_operator(), nb::sig("def __rtruediv__(self, arg: object, /) -> Number"))
        .def("__floordiv__", &leftOperator<&floorQuotient>, nb::is_operator(), nb::sig("def __floordiv__(self, arg: object, /) -> Number"))
        .def("__rfloordiv__", &rightOperator<&floorQuotient>, nb::is_operator(), nb::sig("def __rfloordiv__(self, arg: object, /) -> Number"))
        .def("__mod__", &leftOperator<&floorRemainder>, nb::is_operator(), nb::sig("def __mod__(self, arg: object, /) -> Number"))
        .def("__rmod__", &rightOperator<&floorRemainder>, nb::is_operator(), nb::sig("def __rmod__(self, arg: object, /) -> Number"))
        .def("__divmod__", &divisionWithRemainder<true>, nb::is_operator(), nb::sig("def __divmod__(self, arg: object, /) -> tuple[Number, Number]"))
        .def("__rdivmod__", &divisionWithRemainder<false>, nb::is_operator(), nb::sig("def __rdivmod__(self, arg: object, /) -> tuple[Number, Number]"))
        .def("__pow__", &leftOperator<&powerOf>, nb::is_operator(), nb::sig("def __pow__(self, arg: object, /) -> Number"))
        .def("__rpow__", &rightOperator<&powerOf>, nb::is_operator(), nb::sig("def __rpow__(self, arg: object, /) -> Number"))
        .def("__neg__", [](const Number& number) { return -number; })
        .def("__pos__", [](const Number& number) { return number; })
        .def("__abs__", [](const Number& number) { return computed(isLong(number), [&] { return NewType::Math::abs(number); }); })
        .def("__lt__", &compared<Comparison::Less>, nb::is_operator(), nb::sig("def __lt__(self, arg: object, /) -> bool"))
        .def("__le__", &compared<Comparison::LessOrEqual>, nb::is_operator(), nb::sig("def __le__(self, arg: object, /) -> bool"))
        .def("__eq__", &compared<Comparison::Equal>, nb::is_operator(), nb::sig("def __eq__(self, arg: object, /) -> bool"))
        .def("__ne__", &compared<Comparison::NotEqual>, nb::is_operator(), nb::sig("def __ne__(self, arg: object, /) -> bool"))
        .def("__gt__", &compared<Comparison::Greater>, nb::is_operator(), nb::sig("def __gt__(self, arg: object, /) -> bool"))
        .def("__ge__", &compared<Comparison::GreaterOrEqual>, nb::is_operator(), nb::sig("def __ge__(self, arg: object, /) -> bool"))
        .def("__hash__", &hashOf)
        .def("__bool__", [](const Number& number) { return computed(isLong(number), [&] { return !number.isZero(); }); })
        .def("__float__", &toPythonFloat)
        .def("__int__", [](const Number& number) { return toPythonInt(number, RoundingMode::TowardZero); }, nb::sig("def __int__(self) -> int"))
        .def("__trunc__", [](const Number& number) { return toPythonInt(number, RoundingMode::TowardZero); }, nb::sig("def __trunc__(self) -> int"))
        .def("__floor__", [](const Number& number) { return toPythonInt(number, RoundingMode::Floor); }, nb::sig("def __floor__(self) -> int"))
        .def("__ceil__", [](const Number& number) { return toPythonInt(number, RoundingMode::Ceiling); }, nb::sig("def __ceil__(self) -> int"))
        .def("__round__", [](const Number& number, std::optional<std::int64_t> places) {
                if (!places) {
                    return toPythonInt(number, RoundingMode::HalfEven);
                }
                const Precision precision = Precision::decimalPlaces(*places);
                return nb::cast(computed(isLong(number, precision), [&] { return number.rounded(precision); })); }, "ndigits"_a.none() = nb::none(), nb::sig("def __round__(self, ndigits: int | None = None) -> Number | int"))
        .def("__str__", &readableTextOf)
        .def("__repr__", [](const Number& number) {
                const std::string text = readableTextOf(number);
                // First digits only: a text that would not give the number back.
                return text.ends_with("...") ? "<Number " + text + ">" : "Number('" + text + "')"; })
        .def("__format__", &formatted, "format_spec"_a, nb::sig("def __format__(self, format_spec: str) -> str"))
        .def("__copy__", [](nb::handle self) { return nb::borrow(self); })
        .def("__deepcopy__", [](nb::handle self, nb::handle) { return nb::borrow(self); }, "memo"_a)
        .def("__reduce__", [](nb::handle self) {
                const Number& number = nb::cast<const Number&>(self);
                return nb::make_tuple(self.type(), nb::make_tuple(computed(isLong(number), [&] { return number.toExactString(); }))); })
        .def_prop_ro("exact", [](const Number& number) { return computed(isLong(number), [&] { return number.toExactString(); }); }, "The exact text, which gives the same number back: '1/3', '2*sqrt(2)', '10^1000000000000 - 1'.")
        .def_prop_ro("is_integer", [](const Number& number) { return computed(isLong(number), [&] { return isInteger(number); }); })
        .def_prop_ro("is_fraction", &Number::isRational, "True for a stored fraction, integers included.")
        .def_prop_ro("is_irrational", &Number::isReal, "True for a number written with roots, pi, e or functions.")
        .def_prop_ro("is_giant", &Number::isGiant, "True for a number with too many digits to store, kept as a sum of powers of ten.")
        .def_prop_ro("sign", [](const Number& number) { return computed(isLong(number), [&] { return number.signum(); }); }, "-1, 0 or 1.")
        .def_prop_ro("numerator", [](const Number& number) { return pythonIntOf(requireFraction(number).numerator()); }, nb::sig("def numerator(self) -> int"))
        .def_prop_ro("denominator", [](const Number& number) { return pythonIntOf(requireFraction(number).denominator()); }, nb::sig("def denominator(self) -> int"))
        .def("as_integer_ratio", [](const Number& number) { return nb::make_tuple(pythonIntOf(requireFraction(number).numerator()), pythonIntOf(requireFraction(number).denominator())); }, nb::sig("def as_integer_ratio(self) -> tuple[int, int]"))
        .def("rounded", [](const Number& number, std::optional<std::int64_t> digits, std::optional<std::int64_t> places, RoundingMode rounding) {
                const Precision precision = precisionOf(digits, places, rounding);
                return computed(isLong(number, precision), [&] { return number.rounded(precision); }); }, nb::kw_only(), "digits"_a.none() = nb::none(), "places"_a.none() = nb::none(), "rounding"_a = RoundingMode::HalfEven, "The exact value rounded once, to `digits` significant digits or to `places` places after the point.")
        .def("to_string", &toText, nb::kw_only(), "digits"_a.none() = nb::none(), "places"_a.none() = nb::none(), "rounding"_a = RoundingMode::HalfEven, "scientific"_a = false, "The decimal text rounded once, to `digits` significant digits or with exactly `places` places; str(self) without them.")
        .def("preview", [](const Number& number, std::size_t edgeDigits) { return computed(isLong(number) || edgeDigits > mostDigitsOfAShortNumber, [&] { return number.preview(edgeDigits); }); }, "edge_digits"_a = 20, "The first and the last digits of a long number: '10715086071862673209...24386837205668069376 (302 digits)'.")
        .def("digits", [](const Number& number) { return computed(isLong(number), [&] { return std::make_unique<DigitStream>(number); }); }, "The decimal text as a stream: ''.join(islice(Number('pi').digits(), 10)) is '3.14159265'.");

    module.def("sqrt", &functionOf<"sqrt">, "x"_a);
    module.def("cbrt", &functionOf<"cbrt">, "x"_a);
    module.def("root", [](nb::handle x, nb::handle degree) { return called("root", {requireNumber(x), requireNumber(degree)}); }, "x"_a, "n"_a, "The real n-th root, negative for a negative number and an odd n.");
    module.def("exp", &functionOf<"exp">, "x"_a);
    module.def("ln", &functionOf<"ln">, "x"_a);
    module.def(
        "log",
        [](nb::handle x, nb::handle base) { return base.is_none() ? called("log", {requireNumber(x)}) : called("log", {requireNumber(x), requireNumber(base)}); },
        "x"_a, "base"_a.none() = nb::none(), "The natural logarithm, or the logarithm in the given base.");
    module.def("log10", &functionOf<"log10">, "x"_a);
    module.def("log2", &functionOf<"log2">, "x"_a);
    module.def("sin", &functionOf<"sin">, "x"_a);
    module.def("cos", &functionOf<"cos">, "x"_a);
    module.def("tan", &functionOf<"tan">, "x"_a);
    module.def("asin", &functionOf<"asin">, "x"_a);
    module.def("acos", &functionOf<"acos">, "x"_a);
    module.def("atan", &functionOf<"atan">, "x"_a);
    module.def("sinh", &functionOf<"sinh">, "x"_a);
    module.def("cosh", &functionOf<"cosh">, "x"_a);
    module.def("tanh", &functionOf<"tanh">, "x"_a);
    module.attr("pi") = Number(NewType::Math::pi());
    module.attr("e") = Number(NewType::Math::e());
}

void bindCalculator(nb::module_& module)
{
    using NewType::CalculatorSettings;
    nb::class_<CalculatorSession>(module, "Calculator",
        "A calculator session: exact by default, with names for values and functions, keeping its last result as `ans`. "
        "digits sets the decimals shown for an infinite expansion and the significant digits of the decimal mode; "
        "maximum_characters cuts long results (None for no limit). calculator['x'] reads and sets the value of a name. "
        "Other threads run while it computes; a session shared by threads runs one statement at a time.")
        .def(
            "__init__",
            [](CalculatorSession* session, std::int64_t digits, bool scientificNotation, bool decimalMode, bool streamEverything, std::optional<std::uint64_t> maximumCharacters) {
                new (session) CalculatorSession(settingsOf(digits, scientificNotation, decimalMode, streamEverything, maximumCharacters));
            },
            nb::kw_only(), "digits"_a = 50, "scientific_notation"_a = false, "decimal_mode"_a = false, "stream_everything"_a = false, "maximum_characters"_a.none() = defaultMaximumCharacters)
        .def(
            "evaluate", [](CalculatorSession& session, std::string_view statements) { return session.with([&](Calculator& calculator) { return calculator.evaluateToText(statements); }); }, "statements"_a,
            "The text of the results, one per statement; raises ExpressionError for a syntax error and ArithmeticError for a division by zero or a domain error.")
        .def("compute", [](CalculatorSession& session, std::string_view statements) { return pythonResultOf(session.with([&](Calculator& calculator) { return calculator.compute(statements); })); }, "statements"_a, nb::sig("def compute(self, statements: str) -> Number | bool | None"), "The value of the last statement: a Number, a bool for a condition, None for the definition of a function.")
        .def("__getitem__", &valueOfName, "name"_a, nb::sig("def __getitem__(self, name: str) -> Number | bool"))
        .def("__setitem__", [](CalculatorSession& session, std::string_view name, nb::handle value) {
                const Number number = requireNumber(value);
                session.with([&](Calculator& calculator) { calculator.setValue(name, number); }); }, "name"_a, "value"_a)
        .def("__contains__", [](CalculatorSession& session, std::string_view name) { return session.with([&](const Calculator& calculator) { return calculator.valueOf(name).has_value(); }); }, "name"_a)
        .def("clear_names", [](CalculatorSession& session) { session.with([](Calculator& calculator) { calculator.clearNames(); }); }, "Forgets the values, the functions and the last result.")
        .def_prop_rw("digits", &settingOf<&CalculatorSettings::digits>, &changeSetting<&Calculator::setDigits, std::int64_t>)
        .def_prop_rw("scientific_notation", &settingOf<&CalculatorSettings::scientificNotation>, &changeSetting<&Calculator::setScientificNotation, bool>)
        .def_prop_rw("decimal_mode", &settingOf<&CalculatorSettings::decimalMode>, &changeSetting<&Calculator::setDecimalMode, bool>)
        .def_prop_rw("stream_everything", &settingOf<&CalculatorSettings::streamEverything>, &changeSetting<&Calculator::setStreamEverything, bool>)
        .def_prop_rw("maximum_characters", &characterLimitOf, [](CalculatorSession& session, std::optional<std::uint64_t> maximumCharacters) { changeSetting<&Calculator::setMaximumCharacters>(session, maximumCharacters.value_or(NewType::unlimitedCharacters)); }, nb::for_setter("value"_a.none()));

    module.def(
        "evaluate",
        [](std::string_view statements, std::int64_t digits, bool scientificNotation, bool decimalMode, bool streamEverything, std::optional<std::uint64_t> maximumCharacters) {
            const InterpreterRelease release;
            Calculator calculator(settingsOf(digits, scientificNotation, decimalMode, streamEverything, maximumCharacters));
            return calculator.evaluateToText(statements);
        },
        "statements"_a, nb::kw_only(), "digits"_a = 50, "scientific_notation"_a = false, "decimal_mode"_a = false, "stream_everything"_a = false,
        "maximum_characters"_a.none() = defaultMaximumCharacters,
        "The text that a new calculator writes: evaluate('1/7 + 1/14') gives the 50 first decimals, then '= 0.2(142857) = 3/14'.");
}

void bindMemoryBudget(nb::module_& module)
{
    module.def(
        "set_memory_budget",
        [](std::optional<std::uint64_t> bytes) {
            if (bytes == 0u) {
                throw std::invalid_argument("NewType: the memory budget must be at least 1 byte, or None for no budget");
            }
            NewType::setMemoryBudget(bytes.value_or(NewType::unlimitedMemoryBudget));
        },
        "bytes"_a.none(),
        "Sets the memory budget, in bytes, of the digits of every number and of the computations in progress, shared by "
        "the whole program (None for no budget); a computation that would exceed it raises MemoryError.");
    module.def("memory_budget", [] { return budgetOrNone(NewType::memoryBudget()); }, "The memory budget in bytes, None when there is none.");
    module.def("memory_in_use", &NewType::memoryInUse, "The bytes taken from the memory budget now.");
    module.def("decision_digits", &NewType::Real::decisionDigits, "The digits beyond which the comparison of two irrational numbers gives up and raises Undecidable.");
    module.def("set_decision_digits", &NewType::Real::setDecisionDigits, "digits"_a);
}

}

NB_MODULE(_newtype, module)
{
    module.doc() = "Exact numbers of any size, and their calculator.";
    module.attr("__version__") = PROJECT_VERSION;

    // The translators registered last are tried first.
    nb::register_exception_translator(translateErrors);
    nb::exception<NewType::Expressions::ExpressionError>(module, "ExpressionError", PyExc_ValueError);
    nb::exception<NewType::Undecidable>(module, "Undecidable", PyExc_ArithmeticError);

    nb::enum_<RoundingMode>(module, "Rounding", "What to do with a value between two results.")
        .value("HALF_EVEN", RoundingMode::HalfEven)
        .value("HALF_AWAY_FROM_ZERO", RoundingMode::HalfAwayFromZero)
        .value("HALF_TOWARD_ZERO", RoundingMode::HalfTowardZero)
        .value("TOWARD_ZERO", RoundingMode::TowardZero)
        .value("AWAY_FROM_ZERO", RoundingMode::AwayFromZero)
        .value("FLOOR", RoundingMode::Floor)
        .value("CEILING", RoundingMode::Ceiling);

    bindNumber(module);
    bindCalculator(module);
    bindMemoryBudget(module);
    module.attr("HELP") = std::string(Calculator::helpText());
    NewType::setInterruptionCheck(&InterpreterRelease::runSignalHandlers);
}
