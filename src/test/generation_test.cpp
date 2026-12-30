#include "./test_support.h"

#include <library/work_contract.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <semaphore>
#include <thread>
#include <vector>


void test_generation_preserved_across_cycles(wc_test::suite & suite)
{
    constexpr std::size_t target = 500'000;
    bcpp::concurrency::work_contract_group<64> group({.capacity_ = 64});
    bcpp::concurrency::signal_id hint{0};
    std::size_t runs{};
    auto contract = group.create_contract(
            [&]
            {
                if (++runs < target)
                    bcpp::concurrency::this_contract::schedule();
            },
            bcpp::concurrency::work_contract::initial_state::scheduled);

    while (group.execute_next_contract(hint))
        if (not contract.is_valid())
        {
            suite.check(false, "the handle must stay valid across execution cycles");
            return;
        }
    suite.check(runs == target, "self-scheduling reached the target invocation count");
}


void test_stale_handle_cannot_touch_recycled_slot(wc_test::suite & suite)
{
    std::binary_semaphore releasing{0};
    std::binary_semaphore resume{0};
    bcpp::concurrency::work_contract_group<64> group({.capacity_ = 64});
    bcpp::concurrency::signal_id hint{0};
    auto original = group.create_contract(
            []
            {
                bcpp::concurrency::this_contract::schedule();
                bcpp::concurrency::this_contract::release();
            },
            [&]
            {
                releasing.release();
                resume.acquire();
            });

    // Occupy every other slot so the replacement must reuse this one.
    std::vector<bcpp::concurrency::work_contract> occupants;
    for (std::size_t i = 1; i < group.capacity(); ++i)
    {
        occupants.push_back(group.create_contract([] {}));
        if (not occupants.back().is_valid())
        {
            suite.check(false, "fill the remaining slots");
            return;
        }
    }

    original.schedule();
    suite.check(group.execute_next_contract(hint), "the original schedules itself and requests release");
    std::jthread finalizer([&]
    {
        bcpp::concurrency::signal_id workerHint{0};
        group.execute_next_contract(workerHint);
    });
    auto entered = releasing.try_acquire_for(std::chrono::seconds{2});
    if (entered)
        original.schedule();
    auto occupied = not group.create_contract([] {});
    resume.release();
    finalizer.join();

    suite.check(entered, "release takes precedence over the pending follow-up");
    suite.check(occupied, "the slot stays occupied during the release handler");
    if (not entered || not occupied)
        return;
    suite.check(not original.is_valid(), "finalization invalidates the original handle");

    std::uint64_t runs{};
    auto replacement = group.create_contract([&] { ++runs; });
    if (not replacement.is_valid())
    {
        suite.check(false, "the recycled slot accepted a new contract");
        return;
    }
    suite.check(not group.execute_next_contract(hint), "scheduling during release cannot run the replacement");

    original.schedule();
    suite.check(not original.release(), "a stale handle cannot release the replacement");
    suite.check(wc_test::drain(group, hint) == 0 && runs == 0, "a stale handle cannot schedule the replacement");

    replacement.schedule();
    suite.check(wc_test::drain(group, hint) == 1 && runs == 1, "the replacement still runs on request");
}


void test_concurrent_slot_reuse(wc_test::suite & suite)
{
    constexpr std::size_t count = 500'000;
    bcpp::concurrency::work_contract_group<64> group({.capacity_ = 64});
    std::vector<bcpp::concurrency::work_contract> handles(count);
    std::vector<std::atomic<bool>> ready(count);
    std::vector<std::atomic<std::uint32_t>> runs(count);
    std::atomic<std::size_t> nextIndex{};

    auto producer = [&]
    {
        bcpp::concurrency::signal_id workerHint{0};
        for (;;)
        {
            auto i = nextIndex.fetch_add(1, std::memory_order_relaxed);
            if (i >= count)
                return;

            // Create idle so an early self-release cannot look like exhaustion.
            auto & handle = handles[i];
            do
            {
                handle = group.create_contract([&, i]
                {
                    runs[i].fetch_add(1, std::memory_order_relaxed);
                    bcpp::concurrency::this_contract::release();
                });
                if (not handle.is_valid())
                    group.execute_next_contract(workerHint);
            }
            while (not handle.is_valid());

            handle.schedule();
            ready[i].store(true, std::memory_order_release);
            ready[i].notify_one();
        }
    };

    // Each handle is written once. Retry scheduling after its generation has changed.
    auto replay = [&](std::size_t first)
    {
        for (auto i = first; i < count; i += 2)
        {
            ready[i].wait(false, std::memory_order_acquire);
            handles[i].schedule();
            while (handles[i].is_valid())
                std::this_thread::yield();
            handles[i].schedule();
        }
    };

    std::vector<std::jthread> workers;
    for (auto i = 0; i < 3; ++i)
        workers.emplace_back([&](std::stop_token stop)
        {
            bcpp::concurrency::signal_id workerHint{0};
            while (not stop.stop_requested())
                group.execute_next_contract(workerHint);
        });

    std::jthread even(replay, 0);
    std::jthread odd(replay, 1);
    std::vector<std::jthread> producers;
    for (auto i = 0; i < 3; ++i)
        producers.emplace_back(producer);

    for (auto & thread : producers)
        thread.join();
    even.join();
    odd.join();
    for (auto & worker : workers)
        worker.request_stop();
    for (auto & worker : workers)
        worker.join();

    bcpp::concurrency::signal_id hint{0};
    suite.check(wc_test::drain(group, hint) == 0, "no work remains after every handle has gone stale");
    suite.check(std::all_of(runs.begin(), runs.end(), [](auto const & n) { return n.load() == 1; }),
            "each self-releasing contract ran exactly once");
}


int main()
{
    wc_test::suite suite{"Work Contract generation"};
    test_generation_preserved_across_cycles(suite);
    test_stale_handle_cannot_touch_recycled_slot(suite);
    test_concurrent_slot_reuse(suite);
    return suite.finish();
}
