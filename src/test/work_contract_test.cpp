#include "./test_support.h"

#include <library/work_contract.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <thread>
#include <vector>


template <std::size_t subtree>
void test_concurrent_execution(wc_test::suite & suite)
{
    constexpr std::size_t contractCount = 400;
    constexpr std::uint64_t target = 500;

    bcpp::concurrency::work_contract_group<subtree> group({.capacity_ = contractCount});
    std::vector<std::atomic<std::uint64_t>> counts(contractCount);
    std::vector<bcpp::concurrency::work_contract> contracts;
    contracts.reserve(contractCount);

    for (std::size_t i = 0; i < contractCount; ++i)
    {
        contracts.push_back(group.create_contract(
                [&counts, i]
                {
                    if (++counts[i] < target)
                        bcpp::concurrency::this_contract::schedule();
                },
                bcpp::concurrency::work_contract::initial_state::scheduled));
        if (not contracts.back().is_valid())
        {
            suite.check(false, "create all contracts before starting execution");
            return;
        }
    }

    std::atomic<std::uint64_t> executed{};
    std::vector<std::jthread> workers;
    for (auto i = 0; i < 8; ++i)
        workers.emplace_back([&](std::stop_token stop)
        {
            bcpp::concurrency::signal_id workerHint{0};
            while (not stop.stop_requested())
                if (group.execute_next_contract(workerHint))
                    executed.fetch_add(1, std::memory_order_relaxed);
        });

    auto completed = wc_test::eventually(
            [&] { return executed.load() >= contractCount * target; }, std::chrono::seconds{30});
    for (auto & worker : workers)
        worker.request_stop();
    for (auto & worker : workers)
        worker.join();

    bcpp::concurrency::signal_id hint{0};
    suite.check(completed, "workers completed the scheduled runs");
    suite.check(std::all_of(counts.begin(), counts.end(), [](auto const & n) { return n.load() == target; }),
            "each contract ran exactly the target number of times");
    suite.check(not group.execute_next_contract(hint), "no work remains after the final runs");
}


void test_slot_recycling(wc_test::suite & suite)
{
    bcpp::concurrency::work_contract_group<64> group({.capacity_ = 64});
    bcpp::concurrency::signal_id hint{0};
    for (auto round = 0; round < 1000; ++round)
    {
        auto contract = group.create_contract([] {});
        if (not contract.release() || wc_test::drain(group, hint) != 1)
        {
            suite.check(false, "recycle a slot on every create/release cycle");
            return;
        }
    }
}


void test_handle_outlives_group(wc_test::suite & suite)
{
    bcpp::concurrency::work_contract contract;
    {
        bcpp::concurrency::work_contract_group group;
        contract = group.create_contract([] {});
        suite.check(contract.is_valid(), "handle is valid while the group is alive");
    }
    suite.check(not contract.is_valid(), "group destruction invalidates outstanding handles");
    contract.schedule();
    suite.check(not contract.release(), "release after group destruction is a safe no-op");
}


int main()
{
    wc_test::suite suite{"Work Contract execution and lifetime"};
    test_concurrent_execution<64>(suite);
    test_concurrent_execution<512>(suite);
    test_slot_recycling(suite);
    test_handle_outlives_group(suite);
    return suite.finish();
}
