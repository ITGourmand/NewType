#include "NewType/Calculator.hpp"
#include "NewType/Interruption.hpp"
#include "NewType/MemoryBudget.hpp"

#include <atomic>
#include <csignal>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace {

struct CommandLine {
    NewType::CalculatorSettings settings;
    // Nothing for the interactive mode.
    std::optional<std::string> expression;
    bool helpRequested = false;
    std::optional<std::string> error;
};

bool standardInputIsTerminal()
{
#ifdef _WIN32
    return _isatty(_fileno(stdin)) != 0;
#else
    return isatty(0) != 0;
#endif
}

CommandLine readCommandLine(int argumentCount, char** arguments)
{
    CommandLine commandLine;
    for (int index = 1; index < argumentCount; ++index) {
        const std::string_view argument = arguments[index];
        const bool setsDigits = argument == "-d" || argument == "--digits";
        const bool setsLimit = argument == "-n" || argument == "--max-characters";
        const bool setsMemory = argument == "-m" || argument == "--memory";
        if (argument == "-h" || argument == "--help") {
            commandLine.helpRequested = true;
            return commandLine;
        }
        if ((setsDigits || setsLimit || setsMemory) && index + 1 == argumentCount) {
            commandLine.error = std::string(argument) + " needs a value";
            return commandLine;
        }
        if (setsDigits) {
            const std::optional<std::int64_t> digits = NewType::Internal::parsePositiveInteger(arguments[++index], NewType::Calculator::maximumDigits);
            if (!digits) {
                commandLine.error = "Invalid precision: " + std::string(arguments[index]);
                return commandLine;
            }
            commandLine.settings.digits = *digits;
        } else if (setsLimit) {
            const std::optional<std::int64_t> limit = NewType::Internal::parsePositiveInteger(arguments[++index], std::int64_t{1} << 62);
            if (!limit) {
                commandLine.error = "Invalid character limit: " + std::string(arguments[index]);
                return commandLine;
            }
            commandLine.settings.maximumCharacters = static_cast<std::uint64_t>(*limit);
        } else if (setsMemory) {
            const std::optional<std::uint64_t> budget = NewType::parseMemorySize(arguments[++index]);
            if (!budget) {
                commandLine.error = "Invalid memory budget: " + std::string(arguments[index]) + " (512M, 2G, unlimited)";
                return commandLine;
            }
            NewType::setMemoryBudget(*budget);
        } else if (argument == "-s" || argument == "--scientific") {
            commandLine.settings.scientificNotation = true;
        } else if (argument == "-a" || argument == "--stream") {
            commandLine.settings.streamEverything = true;
        } else if (argument == "-f" || argument == "--float") {
            commandLine.settings.decimalMode = true;
        } else {
            commandLine.expression = commandLine.expression ? *commandLine.expression + ' ' + std::string(argument) : std::string(argument);
        }
    }
    return commandLine;
}

void printUsage(std::string_view programName)
{
    std::cout << "Usage: " << programName << " [-d N] [-s] [-f] [-a] [-n N] [-m SIZE] [statements]\n"
              << "  -d, --digits N          digits shown of the numbers that do not end (default 50)\n"
              << "  -s, --scientific        scientific notation\n"
              << "  -f, --float             truncated decimal mode (Decimal) instead of exact mode\n"
              << "  -a, --stream            every digit of the numbers that do not end or are too long to store\n"
              << "  -n, --max-characters N  cut each result after N characters\n"
              << "  -m, --memory SIZE       memory budget of the computations: 512M, 2G, unlimited (default: half the memory)\n"
              << "Statements are separated by ';' (\"x = 1/3; 3x\"). Without a statement: interactive mode, or one\n"
              << "statement per line of the standard input.\n\n"
              << NewType::Calculator::helpText();
}

int evaluateOnce(NewType::Calculator& calculator, const std::string& expression)
{
    try {
        calculator.evaluate(expression, std::cout, std::cerr);
        return 0;
    } catch (const NewType::Expressions::ExpressionError& error) {
        std::cerr << "Syntax error, " << error.what() << '\n';
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
    }
    return 1;
}

// Ctrl-C stops the computation in progress and gives the prompt back. At the prompt, or a second time, it leaves.
std::atomic<bool> isComputing{false};
std::atomic<bool> interruptionRequested{false};
static_assert(std::atomic<bool>::is_always_lock_free);

void onInterruptSignal(int signalNumber)
{
    if (!isComputing || interruptionRequested.exchange(true)) {
        std::signal(signalNumber, SIG_DFL);
        std::raise(signalNumber);
        return;
    }
    // Windows forgets the function after each signal.
    std::signal(signalNumber, onInterruptSignal);
}

void stopWhenRequested()
{
    if (interruptionRequested.load(std::memory_order_relaxed)) {
        throw NewType::Interrupted();
    }
}

int runInteractiveSession(NewType::Calculator& calculator)
{
    const bool terminal = standardInputIsTerminal();
    if (terminal) {
        std::cout << "NewType - arbitrary-precision calculator (:help for help, :quit to leave)\n";
        std::signal(SIGINT, onInterruptSignal);
        NewType::setInterruptionCheck(stopWhenRequested);
    }
    std::string line;
    while (true) {
        if (terminal) {
            std::cout << "> " << std::flush;
        }
        if (!std::getline(std::cin, line)) {
            return 0;
        }
        isComputing = true;
        const NewType::CommandOutcome outcome = calculator.execute(line, std::cout, std::cerr);
        isComputing = false;
        interruptionRequested = false;
        if (outcome == NewType::CommandOutcome::Quit || !std::cout) {
            return 0;
        }
    }
}

}

int main(int argumentCount, char** arguments)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    const CommandLine commandLine = readCommandLine(argumentCount, arguments);
    if (commandLine.error) {
        std::cerr << *commandLine.error << '\n';
        return 2;
    }
    if (commandLine.helpRequested) {
        printUsage(arguments[0]);
        return 0;
    }
    NewType::Calculator calculator(commandLine.settings);
    const int status = commandLine.expression ? evaluateOnce(calculator, *commandLine.expression) : runInteractiveSession(calculator);
    if (!std::cout.flush()) {
        std::cerr << "Error: the results cannot be written\n";
        return 1;
    }
    return status;
}
