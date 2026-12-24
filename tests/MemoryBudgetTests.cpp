#include "NewType/Calculator.hpp"
#include "NewType/DecimalNumber.hpp"
#include "NewType/MemoryBudget.hpp"
#include "NewType/NewMath.hpp"

#include "tools/Testing.hpp"

#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace NewType;

namespace {

// Puts the budget back, even when an expectation fails.
class BudgetRestorer {
public:
    BudgetRestorer() noexcept
        : previous(memoryBudget())
    {
    }
    ~BudgetRestorer() { setMemoryBudget(previous); }
    BudgetRestorer(const BudgetRestorer&) = delete;
    BudgetRestorer& operator=(const BudgetRestorer&) = delete;

private:
    std::uint64_t previous;
};

}

TEST_CASE(memorySizesReadAndWrite)
{
    Testing::expectEqual(parseMemorySize("1048576"), std::optional<std::uint64_t>(1048576));
    Testing::expectEqual(parseMemorySize(" 512M "), std::optional<std::uint64_t>(512ull << 20));
    Testing::expectEqual(parseMemorySize("2GB"), std::optional<std::uint64_t>(2ull << 30));
    Testing::expectEqual(parseMemorySize("3k"), std::optional<std::uint64_t>(3ull << 10));
    Testing::expectEqual(parseMemorySize("1T"), std::optional<std::uint64_t>(1ull << 40));
    Testing::expectEqual(parseMemorySize("unlimited"), std::optional<std::uint64_t>(unlimitedMemoryBudget));
    for (const char* invalid : {"", "0", "-1", "12X", "1.5G", "G", "99999999999999999999", "20000000000G"}) {
        Testing::expectTrue(!parseMemorySize(invalid).has_value(), std::string("rejects \"") + invalid + "\"");
    }
    Testing::expectEqual(memorySizeText(2ull << 30), std::string("2.0 GB"));
    Testing::expectEqual(memorySizeText(3ull << 20), std::string("3.0 MB"));
    Testing::expectEqual(memorySizeText(1000), std::string("1 KB"));
    Testing::expectEqual(memorySizeText(0), std::string("0 KB"));
    Testing::expectEqual(memorySizeText(5ull << 40), std::string("5.0 TB"));
    Testing::expectEqual(memoryBudgetText(unlimitedMemoryBudget), std::string("unlimited"));
    Testing::expectEqual(memoryBudgetText(1ull << 30), std::string("1.0 GB"));
    Testing::expectTrue(defaultMemoryBudget() > 0, "a default budget");
}

TEST_CASE(memoryInUseFollowsTheNumbers)
{
    const std::uint64_t before = memoryInUse();
    {
        const Integer big = Math::power(Integer(7), 200000);
        Testing::expectTrue(memoryInUse() >= before + 60000, "the digits of 7^200000 are counted");
        const Integer copy = big;
        Testing::expectTrue(memoryInUse() < before + 2 * 80000 + 4096, "a copy shares them");
    }
    Testing::expectEqual(memoryInUse(), before);
}

TEST_CASE(computationsBeyondTheBudgetThrowAndLeaveNothing)
{
    const BudgetRestorer restorer;
    const std::uint64_t before = memoryInUse();
    setMemoryBudget(before + (1u << 20));
    Testing::expectThrows<MemoryBudgetExceeded>([] { (void)Math::power(Integer(7), 3'000'000); }, "7^3000000 within 1 MB");
    Testing::expectEqual(memoryInUse(), before);
    Testing::expectEqual(Math::power(Integer(2), 100).toString(), std::string("1267650600228229401496703205376"));
    try {
        (void)Math::power(Integer(3), 5'000'000);
        Testing::fail("3^5000000 fits in 1 MB");
    } catch (const MemoryBudgetExceeded& error) {
        Testing::expectTrue(error.budgetBytes() == before + (1u << 20) && error.requestedBytes() > 0, "the error tells the sizes");
        Testing::expectTrue(std::string(error.what()).find("memory budget") != std::string::npos, "the message names the budget");
    }
    setMemoryBudget(unlimitedMemoryBudget);
    Testing::expectEqual(Math::power(Integer(7), 300000).toString().size(), 253530u);
}

TEST_CASE(calculatorShowsAndSetsTheMemoryBudget)
{
    const BudgetRestorer restorer;
    Calculator calculator;
    std::ostringstream output;
    std::ostringstream errors;
    calculator.execute(":memory 3G", output, errors);
    Testing::expectEqual(memoryBudget(), 3ull << 30);
    calculator.execute(":memory", output, errors);
    Testing::expectTrue(output.str().find("budget 3.0 GB") != std::string::npos, "the budget is shown");
    calculator.execute(":memory lots", output, errors);
    Testing::expectTrue(errors.str().find("Usage: :memory") != std::string::npos, "an invalid size shows the usage");
    calculator.execute(":memory 1M", output, errors);
    calculator.execute("7^3000000", output, errors);
    Testing::expectTrue(errors.str().find("Error: NewType: the memory budget of 1.0 MB is not enough") != std::string::npos, "the error is reported");
}

TEST_CASE(numbersSharedBetweenThreadsKeepTheirDigits)
{
    const Integer base = Math::power(Integer(7), 20000) + Integer(1);
    const std::uint64_t before = memoryInUse();
    std::vector<std::string> results(4);
    {
        std::vector<std::thread> threads;
        for (std::size_t index = 0; index < results.size(); ++index) {
            threads.emplace_back([&, index] {
                Integer local = base;
                for (int round = 0; round < 200; ++round) {
                    Integer copy = local;
                    local = copy + Integer(static_cast<std::int64_t>(index));
                    local = local - Integer(static_cast<std::int64_t>(index));
                }
                results[index] = (local - base).toString();
            });
        }
        for (std::thread& thread : threads) {
            thread.join();
        }
    }
    for (const std::string& result : results) {
        Testing::expectEqual(result, std::string("0"));
    }
    Testing::expectEqual(memoryInUse(), before);
}
