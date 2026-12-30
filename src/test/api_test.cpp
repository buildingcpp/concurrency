#include "./test_support.h"

#include <library/work_contract/work_contract_group.h>

#include <cstdint>
#include <exception>
#include <memory>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <vector>


namespace
{
    struct construction_error : std::runtime_error
    {
        construction_error() : std::runtime_error("callable construction failed") {}
    };

    struct throwing_callable
    {
        throwing_callable() = default;
        throwing_callable(throwing_callable const &) { throw construction_error{}; }
        throwing_callable(throwing_callable &&) { throw construction_error{}; }
        void operator () () const {}
        void operator () (std::exception_ptr) const {}
    };

}


//=============================================================================
void test_id_hash(wc_test::suite & suite)
{
    using bcpp::concurrency::signal_id;
    using bcpp::concurrency::work_contract_id;
    std::unordered_set<work_contract_id> ids
    {
        work_contract_id{0}, work_contract_id{7}, work_contract_id{signal_id{7}}
    };
    suite.check(ids.size() == 2, "std::hash is consistent with id equality");
}


//=============================================================================
void test_default_handle(wc_test::suite & suite)
{
    bcpp::concurrency::work_contract contract;

    suite.check(not contract.is_valid(), "a default handle is invalid");
    suite.check(not static_cast<bool>(contract), "the bool conversion mirrors is_valid()");
    suite.check(not contract.release(), "releasing a default handle is a safe no-op");

    bcpp::concurrency::work_contract moved{std::move(contract)};
    suite.check(not moved.is_valid() && not contract.is_valid(), "moving a default handle keeps both handles invalid");
}


//=============================================================================
void test_capacity(wc_test::suite & suite)
{
    using namespace bcpp::concurrency;
    work_contract_group defaultGroup;
    work_contract_group<work_contract_profile::low_latency> zeroRequested({.capacity_ = 0});
    work_contract_group<work_contract_profile::low_latency> oneRequested({.capacity_ = 1});
    work_contract_group<work_contract_profile::low_latency> exactRequested({.capacity_ = 64});

    suite.check(defaultGroup.capacity() == 512, "the default group has 512 slots");
    suite.check(zeroRequested.capacity() == 0 && not zeroRequested.create_contract([] {}),
            "a zero-capacity group cannot create a contract");
    auto only = oneRequested.create_contract([] {});
    suite.check(oneRequested.capacity() == 1 && only && not oneRequested.create_contract([] {}),
            "a one-slot group admits exactly one live contract");
    suite.check(exactRequested.capacity() == 64, "an exact subtree capacity is preserved");
}


//=============================================================================
void test_creation_rotates_trees(wc_test::suite & suite)
{
    using namespace bcpp::concurrency;
    constexpr std::size_t width = 64;
    constexpr std::size_t treeCount = 3;
    work_contract_group<width> group({.capacity_ = width * treeCount - 1});
    signal_id hint{0};
    std::size_t tree{};
    auto create = [&]
    {
        return group.create_contract([&] { tree = static_cast<std::uint64_t>(this_contract::get_id()) / width; },
                work_contract::initial_state::scheduled);
    };

    std::vector<work_contract> handles;
    bool rotated = true;
    for (std::size_t i = 0; i < group.capacity(); ++i)
    {
        handles.push_back(create());
        rotated &= handles.back().is_valid() && group.execute_next_contract(hint) && tree == i % treeCount;
    }
    suite.check(rotated, "creation rotates across all three trees, including the partial final tree");

    // The last allocation came from tree 1. Start at full tree 2 and wrap to tree 0.
    handles[0].release();
    handles[3].release();
    handles[1].release();
    wc_test::drain(group, hint);
    auto first = create();
    suite.check(first && group.execute_next_contract(hint) && tree == 0, "creation skips a full starting tree");
    auto second = create();
    suite.check(second && group.execute_next_contract(hint) && tree == 1, "creation resumes after the tree that supplied the slot");
}


//=============================================================================
template <typename Group>
void test_creation_and_exhaustion(wc_test::suite & suite)
{
    using namespace bcpp::concurrency;
    constexpr auto requested = Group::signals_per_subtree_v + 1;
    Group group({.capacity_ = requested});
    signal_id hint{0};
    std::vector<work_contract> contracts(requested);
    work_contract_id id;
    auto create = [&] {
        return group.create_contract([&] { id = this_contract::get_id(); }, work_contract::initial_state::scheduled);
    };

    suite.check(group.capacity() == requested, "capacity includes exactly one slot in the final tree");
    for (std::size_t i = 0; i < requested; ++i)
    {
        auto contract = create();
        if ((not contract) || (not group.execute_next_contract(hint)))
        {
            suite.check(false, "every requested slot can be created and executed");
            return;
        }
        auto index = static_cast<std::uint64_t>(id);
        if ((index >= requested) || contracts[index])
        {
            suite.check(false, "each live contract has a distinct ID below the requested capacity");
            return;
        }
        contracts[index] = std::move(contract);
    }

    auto overflow = group.create_contract([] {});
    suite.check(not overflow.is_valid(), "creation fails cleanly when the group is full");
    suite.check(not overflow.release(), "a pool-exhaustion handle releases safely");

    suite.check(contracts.back().release() && group.execute_next_contract(hint),
            "the worker releases the only slot in the final tree");

    auto replacement = create();
    suite.check(replacement && group.execute_next_contract(hint) && id == work_contract_id{requested - 1},
            "the next contract reuses the released slot in the final tree");
}


//=============================================================================
void test_creation_exception_safety(wc_test::suite & suite)
{
    bcpp::concurrency::work_contract_group<64> group({.capacity_ = 64});
    bcpp::concurrency::signal_id hint{0};
    suite.throws<construction_error>([&]
    {
        static_cast<void>(group.create_contract(throwing_callable{}));
    }, "work construction failure propagates");

    std::weak_ptr<std::uint32_t> workCapture;
    suite.throws<construction_error>([&]
    {
        auto work = std::make_shared<std::uint32_t>();
        workCapture = work;
        static_cast<void>(group.create_contract([work] {}, throwing_callable{}));
    }, "release handler construction failure propagates");
    suite.check(workCapture.expired(), "failed release handler construction frees the work capture");

    std::weak_ptr<std::uint32_t> releaseCapture;
    suite.throws<construction_error>([&]
    {
        auto work = std::make_shared<std::uint32_t>();
        auto release = std::make_shared<std::uint32_t>();
        workCapture = work;
        releaseCapture = release;
        static_cast<void>(group.create_contract([work] {}, [release] {}, throwing_callable{}));
    }, "exception handler construction failure propagates");
    suite.check(workCapture.expired(), "failed exception handler construction frees the work capture");
    suite.check(releaseCapture.expired(), "failed exception handler construction frees the release capture");
    suite.check(not group.execute_next_contract(hint), "failed creation leaves no executable work");

    std::vector<bcpp::concurrency::work_contract> contracts;
    contracts.reserve(group.capacity());
    for (auto index = 0ull; index < group.capacity(); ++index)
    {
        auto contract = group.create_contract([] {});
        if (not contract)
            break;
        contracts.push_back(std::move(contract));
    }

    suite.check(contracts.size() == group.capacity(), "failed callable installation returns its reserved slot");
}


//=============================================================================
void test_initial_state_and_empty_execution(wc_test::suite & suite)
{
    bcpp::concurrency::work_contract_group<64> group({.capacity_ = 64});
    bcpp::concurrency::signal_id hint{0};
    std::uint64_t unscheduledRuns{};
    std::uint64_t scheduledRuns{};

    auto unscheduled = group.create_contract([&] { ++unscheduledRuns; });
    suite.check(unscheduled.is_valid(), "an unscheduled contract is valid");
    suite.check(not group.execute_next_contract(hint), "an unscheduled contract is not executable");
    suite.check(unscheduledRuns == 0, "unscheduled work did not run");

    auto scheduled = group.create_contract(
            [&] { ++scheduledRuns; },
            bcpp::concurrency::work_contract::initial_state::scheduled);
    suite.check(group.execute_next_contract(hint), "a scheduled initial state is immediately executable");
    suite.check(scheduledRuns == 1, "the initially scheduled work ran once");
    suite.check(not group.execute_next_contract(hint), "the group reports empty after its signal is consumed");
    suite.check(scheduled.is_valid(), "execution alone does not release a contract");

    unscheduled.schedule();
    suite.check(group.execute_next_contract(hint), "schedule makes an unscheduled contract executable");
    suite.check(unscheduledRuns == 1, "externally scheduled work ran once");
}


//=============================================================================
int main()
{
    wc_test::suite suite{"public API and capacity"};
    test_id_hash(suite);
    test_default_handle(suite);
    test_capacity(suite);
    test_creation_rotates_trees(suite);
    test_creation_and_exhaustion<bcpp::concurrency::work_contract_group<>>(suite);
    test_creation_and_exhaustion<bcpp::concurrency::blocking_work_contract_group<64>>(suite);
    test_creation_exception_safety(suite);
    test_initial_state_and_empty_execution(suite);
    return suite.finish();
}
