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
    work_contract_group<work_contract_profile::low_latency> roundedRequested({.capacity_ = 65});

    suite.check(defaultGroup.capacity() == 512, "the default group has 512 slots");
    suite.check(zeroRequested.capacity() == 64, "zero capacity still allocates one subtree");
    suite.check(oneRequested.capacity() == 64, "capacity rounds up to one subtree");
    suite.check(exactRequested.capacity() == 64, "an exact subtree capacity is preserved");
    suite.check(roundedRequested.capacity() == 128, "capacity rounds up across a subtree boundary");
}


//=============================================================================
void test_creation_rotates_trees(wc_test::suite & suite)
{
    using namespace bcpp::concurrency;
    constexpr std::size_t width = 64;
    constexpr std::size_t treeCount = 3;
    work_contract_group<width> group({.capacity_ = width * treeCount});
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
    suite.check(rotated, "creation rotates across three trees until the group is full");

    // Leave two free slots in tree 1 and one in tree 2. The next search starts at full tree 0.
    handles[1].release();
    handles[4].release();
    handles[2].release();
    wc_test::drain(group, hint);
    auto first = create();
    suite.check(first && group.execute_next_contract(hint) && tree == 1, "creation skips a full starting tree");
    auto second = create();
    suite.check(second && group.execute_next_contract(hint) && tree == 2, "creation resumes after the tree that supplied the slot");
}


//=============================================================================
void test_creation_and_exhaustion(wc_test::suite & suite)
{
    bcpp::concurrency::work_contract_group<64> group({.capacity_ = 65});
    bcpp::concurrency::signal_id hint{0};
    std::vector<bcpp::concurrency::work_contract> contracts;
    bool allWithinCapacityValid = true;
    contracts.reserve(group.capacity());

    for (auto index = 0ull; index < group.capacity(); ++index)
    {
        auto contract = group.create_contract([] {});
        allWithinCapacityValid &= contract.is_valid();
        contracts.push_back(std::move(contract));
    }

    suite.check(contracts.size() == 128, "all rounded-capacity slots can be allocated");
    suite.check(allWithinCapacityValid, "every creation within capacity returns a valid handle");

    auto overflow = group.create_contract([] {});
    suite.check(not overflow.is_valid(), "creation fails cleanly when the group is full");
    suite.check(not overflow.release(), "a pool-exhaustion handle releases safely");

    suite.check(contracts.back().release(), "a live slot accepts release");
    suite.check(wc_test::drain(group, hint) == 1, "one executor action processes the release");

    auto replacement = group.create_contract([] {});
    suite.check(replacement.is_valid(), "a processed release returns its slot to the pool");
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
    test_creation_and_exhaustion(suite);
    test_creation_exception_safety(suite);
    test_initial_state_and_empty_execution(suite);
    return suite.finish();
}
