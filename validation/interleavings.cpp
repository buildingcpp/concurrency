// Built only by run_interleavings.py against the temporary copy with pauses.patch.
#include <cassert>
#include <chrono>
#include <cstdio>
#include <semaphore>
#include <thread>
#include <vector>

#ifdef NDEBUG
#error This test executes operations inside assert. Build with assertions enabled.
#endif


namespace probe
{
    enum point { none, leaf, root, loaded, cleared, selected };

    struct gate
    {
        std::binary_semaphore entered{0};
        std::binary_semaphore resume{0};

        void wait() { assert(entered.try_acquire_for(std::chrono::seconds{3})); }
    };

    thread_local point target = none;
    thread_local gate * pause{};

    // Stop once on the designated thread. Retries must be free to complete.
    void stop_at(point here)
    {
        if (here == target)
        {
            target = none;
            pause->entered.release();
            pause->resume.acquire();
        }
    }

    template <typename Function>
    std::jthread run(point at, gate & checkpoint, Function operation)
    {
        return std::jthread([at, &checkpoint, operation]
        {
            target = at;
            pause = &checkpoint;
            operation();
        });
    }
}


// Keep the thread-local this_contract definition and the instrumented templates
// in a single translation unit. No normally built library is linked here.
#include <library/work_contract.h>
#include <library/work_contract/work_contract_this.cpp>


namespace
{
    using namespace bcpp::concurrency;
    using initial_state = work_contract::initial_state;

    template <std::size_t Depth>
    void partial_publication()
    {
        using tree_type = signal_tree<signal_tree_traits<Depth, signal_tree_wrap_policy::wrap>>;
        tree_type tree;
        assert(tree.set(signal_id{1}).setSuccessful_);
        signal_id hint{0}, otherHint{0};
        typename tree_type::select_result claimed;
        typename tree_type::set_result published;
        probe::gate reserved, written;

        auto reader = probe::run(probe::root, reserved, [&] { claimed = tree.select(hint); });
        reserved.wait();
        assert(tree.empty());

        auto writer = probe::run(probe::leaf, written, [&] { published = tree.set(signal_id{0}); });
        written.wait();
        assert(tree.empty() && not tree.select(otherHint).signal_.valid());
        assert(not tree.set(signal_id{0}).setSuccessful_);

        reserved.resume.release();
        reader.join();
        assert(claimed.signal_ == signal_id{0});
        assert(claimed.transition_ == tree_type::select_transition::transitioned_to_empty);
        assert(tree.empty() && not tree.select(otherHint).signal_.valid());

        written.resume.release();
        writer.join();
        assert(published.setSuccessful_);
        assert(published.transition_ == tree_type::set_transition::transitioned_from_empty);
        assert(tree.select(otherHint).signal_ == signal_id{1});
        assert(not tree.select(otherHint).signal_.valid() && tree.empty());
    }


    enum class request { schedule, release };

    void reuse_during_request(request action)
    {
        work_contract_group<64> group({.capacity_ = 64});
        auto old = group.create_contract([] { this_contract::release(); });
        std::vector<work_contract> occupants;
        for (std::size_t i = 1; i < group.capacity(); ++i)
        {
            occupants.push_back(group.create_contract([] {}));
            assert(occupants.back());
        }

        // Avoid any other use of the handle while its release() is in flight.
        if (action == request::release)
            old.schedule();
        probe::gate loaded;
        bool accepted = false;
        auto requester = probe::run(probe::loaded, loaded, [&]
        {
            if (action == request::release)
                accepted = old.release();
            else
                old.schedule();
        });
        loaded.wait();

        if (action == request::schedule)
            old.schedule();
        assert(group.execute_next_contract());
        assert(group.execute_next_contract());
        assert(not group.execute_next_contract());

        // Recreate the observed flags in the new generation.
        unsigned runs{};
        auto state = action == request::release ? initial_state::scheduled : initial_state::unscheduled;
        auto replacement = group.create_contract([&] { ++runs; }, state);
        assert(replacement);
        loaded.resume.release();
        requester.join();

        assert(not old && not accepted && replacement);
        if (action == request::schedule)
        {
            assert(not group.execute_next_contract());
            replacement.schedule();
        }
        assert(group.execute_next_contract() && runs == 1);
        assert(not group.execute_next_contract() && replacement);
    }


    void release_after_selection()
    {
        unsigned runs{}, releases{};
        work_contract_group<64> group({.capacity_ = 64});
        auto handle = group.create_contract([&] { ++runs; }, [&] { ++releases; }, initial_state::scheduled);
        probe::gate selected;
        auto worker = probe::run(probe::selected, selected, [&] { assert(group.execute_next_contract()); });
        selected.wait();
        assert(runs == 0 && handle.release());
        assert(not group.execute_next_contract());
        selected.resume.release();
        worker.join();
        assert(not handle && releases == 1 && runs == 0);
        assert(not group.execute_next_contract());
    }


    void request_after_execution(bool pending)
    {
        unsigned runs{}, releases{};
        work_contract_group<64> group({.capacity_ = 64});
        auto handle = group.create_contract(
                [&]
                {
                    if (++runs == 1 && pending)
                        this_contract::schedule();
                },
                [&] { ++releases; }, initial_state::scheduled);

        probe::gate cleared;
        auto worker = probe::run(probe::cleared, cleared, [&] { assert(group.execute_next_contract()); });
        cleared.wait();
        assert(runs == 1);
        if (pending)
        {
            // The worker owns publication of the pending follow-up.
            assert(handle.release());
            assert(not group.execute_next_contract());
            cleared.resume.release();
            worker.join();
            assert(group.execute_next_contract());
            assert(not handle && releases == 1 && runs == 1);
        }
        else
        {
            // With no pending follow-up the caller can publish immediately.
            handle.schedule();
            assert(group.execute_next_contract() && runs == 2);
            cleared.resume.release();
            worker.join();
            assert(handle && releases == 0);
        }
        assert(not group.execute_next_contract());
    }
}


int main()
{
    for (unsigned round = 0; round < 100; ++round)
    {
        partial_publication<1>();
        partial_publication<2>();
        partial_publication<3>();
        reuse_during_request(request::schedule);
        reuse_during_request(request::release);
        release_after_selection();
        request_after_execution(true);
        request_after_execution(false);
    }
    std::puts("PASS 100 rounds x 8 forced schedules");
}
