// Built only by run_interleavings.py against the temporary copy with pauses.patch.
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <semaphore>
#include <thread>
#include <vector>

#ifdef NDEBUG
#error This test executes operations inside assert. Build with assertions enabled.
#endif


namespace probe
{
    enum point { none, leaf, root, loaded, executing, cleared, selected, registered, published };

    struct gate
    {
        point nextPoint{none};
        std::binary_semaphore entered{0};
        std::binary_semaphore resume{0};

        void wait() { assert(entered.try_acquire_for(std::chrono::seconds{3})); }
    };

    thread_local point target = none;
    thread_local gate * pause{};

    // A test can name a second pause on the same thread.
    void stop_at(point here)
    {
        if (here == target)
        {
            target = pause->nextPoint;
            pause->nextPoint = none;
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


    enum class publication { first, second };

    void select_before_publisher_resumes(auto & signals, signal_id id, publication target)
    {
        using namespace std::chrono_literals;
        probe::gate registered, published;
        auto pause_publisher = [&](signal_id value)
        {
            auto publisher = probe::run(probe::published, published, [&, value] { assert(signals.set(value)); });
            published.wait();
            return publisher;
        };

        std::jthread publisher;
        if (target == publication::second)
        {
            // Consume A's signal while A is paused. In v0.1.0 this took
            // the wakeup count to -1, so B's increment to zero missed the wake.
            publisher = pause_publisher(signal_id{0});
            signal_id hint;
            assert(signals.select(hint) == signal_id{0});
        }

        std::binary_semaphore completed{0};
        signal_id claimed;
        auto waiter = probe::run(probe::registered, registered, [&]
        {
            signal_id hint;
            claimed = signals.select(hint, 15s);
            completed.release();
        });

        // The waiter has registered on an empty set. Its deadline must not
        // provide the retry that discovers the signal.
        registered.wait();
        registered.resume.release();
        if (target == publication::first)
            publisher = pause_publisher(id);
        else
            assert(signals.set(id)); // B returns while A is still paused.

        bool selected = completed.try_acquire_for(3s);
        published.resume.release();
        publisher.join();
        waiter.join();

        signal_id hint;
        assert(claimed == id && not signals.select(hint).valid());
        if (not selected)
        {
            std::fputs("[fail] waiter did not select before the publisher resumed\n", stderr);
            std::exit(1);
        }
    }


    template <std::size_t Depth>
    void pause_after_publication(unsigned round)
    {
        using local_set = signal_set<Depth, bcpp::synchronization_mode::blocking>;
        using shared_set = shared_signal_set<Depth, bcpp::synchronization_mode::blocking>;
        constexpr auto capacity = local_set::tree_type::capacity;
        constexpr std::size_t treeCount = 4;
        signal_id id{(round % 2 == 0) ? 17 : (treeCount - 1) * capacity + 17};

        for (auto target : {publication::first, publication::second})
        {
            local_set local{treeCount * capacity};
            select_before_publisher_resumes(local, id, target);

            typename shared_set::tree_type trees[treeCount];
            typename shared_set::shared_state_type state;
            shared_set shared{trees, state};
            select_before_publisher_resumes(shared, id, target);
        }
    }


    enum class request { schedule, release };

    void reuse_during_request(request action)
    {
        work_contract_group<64> group({.capacity_ = 64});
        signal_id hint{0};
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
        assert(group.execute_next_contract(hint));
        assert(group.execute_next_contract(hint));
        assert(not group.execute_next_contract(hint));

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
            assert(not group.execute_next_contract(hint));
            replacement.schedule();
        }
        assert(group.execute_next_contract(hint) && runs == 1);
        assert(not group.execute_next_contract(hint) && replacement);
    }


    void schedule_as_worker_finishes(bool recycleSlot)
    {
        work_contract_group<64> group({.capacity_ = 64});
        signal_id hint{0};
        unsigned runs{};
        std::binary_semaphore entered{0}, finish{0};
        auto handle = group.create_contract([&]
        {
            if (++runs == 1)
            {
                entered.release();
                finish.acquire();
                if (recycleSlot)
                    this_contract::release();
            }
        }, initial_state::scheduled);

        std::vector<work_contract> occupants;
        if (recycleSlot)
            for (std::size_t i = 1; i < group.capacity(); ++i)
                occupants.push_back(group.create_contract([] {}));

        // The producer reads scheduled. Let the worker take the callback
        // before the producer's first CAS, so its zero-add observes executing.
        probe::gate producerGate;
        producerGate.nextPoint = probe::executing;
        auto producer = probe::run(probe::loaded, producerGate, [&] { handle.schedule(); });
        producerGate.wait();
        std::jthread worker([&]
        {
            signal_id workerHint{0};
            assert(group.execute_next_contract(workerHint));
        });
        assert(entered.try_acquire_for(std::chrono::seconds{3}));
        producerGate.resume.release();
        producerGate.wait();

        // The producer is about to request a follow-up from the executing state.
        // Finish that callback before the CAS, leaving an idle or recycled slot.
        finish.release();
        worker.join();
        work_contract replacement;
        if (recycleSlot)
        {
            assert(group.execute_next_contract(hint) && !handle);
            replacement = group.create_contract([] { assert(false && "stale schedule ran the replacement"); });
            assert(replacement);
        }
        producerGate.resume.release();
        producer.join();

        if (!recycleSlot)
            assert(group.execute_next_contract(hint) && runs == 2);
        assert(!group.execute_next_contract(hint));
    }


    void self_release_before_external_release_cas()
    {
        work_contract_group<64> group({.capacity_ = 64});
        signal_id hint{0};
        unsigned releases{};
        auto handle = group.create_contract([] { this_contract::release(); },
                [&] { ++releases; }, initial_state::scheduled);

        probe::gate loaded;
        auto requester = probe::run(probe::loaded, loaded, [&] { assert(not handle.release()); });
        loaded.wait();
        assert(group.execute_next_contract(hint)); // The callback sets the release flag first.
        loaded.resume.release();
        requester.join();

        assert(handle.is_valid());
        assert(group.execute_next_contract(hint) && releases == 1);
        assert(not group.execute_next_contract(hint));
    }


    void release_after_selection()
    {
        unsigned runs{}, releases{};
        work_contract_group<64> group({.capacity_ = 64});
        signal_id hint{0};
        auto handle = group.create_contract([&] { ++runs; }, [&] { ++releases; }, initial_state::scheduled);
        probe::gate selected;
        auto worker = probe::run(probe::selected, selected, [&]
        {
            signal_id workerHint{0};
            assert(group.execute_next_contract(workerHint));
        });
        selected.wait();
        assert(runs == 0 && handle.release());
        assert(not group.execute_next_contract(hint));
        selected.resume.release();
        worker.join();
        assert(not handle && releases == 1 && runs == 0);
        assert(not group.execute_next_contract(hint));
    }


    void request_after_execution(bool pending)
    {
        unsigned runs{}, releases{};
        work_contract_group<64> group({.capacity_ = 64});
        signal_id hint{0};
        auto handle = group.create_contract(
                [&]
                {
                    if (++runs == 1 && pending)
                        this_contract::schedule();
                },
                [&] { ++releases; }, initial_state::scheduled);

        probe::gate cleared;
        auto worker = probe::run(probe::cleared, cleared, [&]
        {
            signal_id workerHint{0};
            assert(group.execute_next_contract(workerHint));
        });
        cleared.wait();
        assert(runs == 1);
        if (pending)
        {
            // The worker owns publication of the pending follow-up.
            assert(handle.release());
            assert(not group.execute_next_contract(hint));
            cleared.resume.release();
            worker.join();
            assert(group.execute_next_contract(hint));
            assert(not handle && releases == 1 && runs == 1);
        }
        else
        {
            // With no pending follow-up the caller can publish immediately.
            handle.schedule();
            assert(group.execute_next_contract(hint) && runs == 2);
            cleared.resume.release();
            worker.join();
            assert(handle && releases == 0);
        }
        assert(not group.execute_next_contract(hint));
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
        pause_after_publication<0>(round);
        pause_after_publication<1>(round);
        pause_after_publication<2>(round);
        schedule_as_worker_finishes(false);
        schedule_as_worker_finishes(true);
        self_release_before_external_release_cas();
    }
    std::puts("PASS 100 rounds x 23 forced schedules (including 600 first and 600 second publications)");
}
