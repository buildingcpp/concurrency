#include "./test_support.h"

#include <library/signal_tree.h>
#include <include/synchronization_mode.h>

#include <atomic>
#include <array>
#include <barrier>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <latch>
#include <semaphore>
#include <thread>
#include <vector>


namespace
{

    using namespace std::chrono_literals;
    template <std::size_t tree_depth>
    using blocking_signal_set = bcpp::concurrency::signal_set<tree_depth, bcpp::synchronization_mode::blocking>;

    void publisher_paused_before_wake()
    {
        using namespace bcpp::concurrency;
        using test_support::require;

        // Pause the first publisher after it increments the signal count
        // and before it wakes the registered waiter.
        detail::outstanding_signals signals;
        require(signals.try_register_waiter(), "an idle selector must be able to register");

        std::binary_semaphore incremented{0};
        std::binary_semaphore resume{0};
        std::jthread first([&]
        {
            signals.increment([&]
            {
                incremented.release();
                static_cast<void>(resume.try_acquire_for(5s));
            });
            signals.decrement();
        });

        require(incremented.try_acquire_for(2s), "the first publisher must observe the sleeper");
        bool notified = false;
        signals.increment([&] { notified = true; });
        signals.decrement();
        auto registeredEarly = signals.try_register_waiter();
        resume.release();
        first.join();
        require(notified, "the second publisher must issue its own wake");
        require(not registeredEarly, "a positive signal count must prevent registration");
        require(signals.try_register_waiter(), "a zero signal count must allow registration");
    }


    void idle_shared_wait_reaches_deadline()
    {
        using namespace bcpp::concurrency;
        using clock = std::chrono::steady_clock;
        detail::shared_blocking_storage storage;
        detail::process_shared_signal_counter state{storage};
        // A wait on the count half would see a mismatch on every attempt.
        // Permit a spurious return from a wait on the flags.
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            auto deadline = clock::now() + 10ms;
            if (!state.wait_if_zero(deadline) && clock::now() >= deadline)
                return;
        }
        test_support::require(false, "an empty shared set must sleep on the registered wait flag");
    }


    void signal_count_balance()
    {
        using namespace bcpp::concurrency;
        using test_support::require;
        using set_type = shared_signal_set<0, bcpp::synchronization_mode::blocking>;
        set_type::shared_state_type state;
        std::array<set_type::tree_type, 1> trees;
        set_type producer{trees, state};
        set_type consumer{trees, state};

        require(not producer.set(signal_id{}), "reject an invalid ID before incrementing the count");
        require(producer.set(signal_id{2}), "publish with no sleepers");
        require(not producer.set(signal_id{2}), "a duplicate must leave the count unchanged");
        require(producer.set(signal_id{3}), "publish into the same tree");

        signal_id hint;
        require(consumer.select(hint).valid(), "consume the first signal");
        require(not state.signals_.try_register_waiter(), "the second signal must keep selectors awake");
        require(consumer.select(hint, 1s).valid(), "consume the last signal through a timed call");
        require(state.signals_.try_register_waiter(), "the count must return to zero after both signals drain");
        require(producer.set(signal_id{4}), "republish after the drain");
        require(consumer.select(hint) == signal_id{4}, "the next signal must drain normally");
        require(state.signals_.try_register_waiter(), "the next drain must allow sleep again");
    }


    struct pause_before_kernel_wait
    {
        using duration = std::chrono::steady_clock::duration;
        using time_point = std::chrono::time_point<pause_before_kernel_wait>;

        static inline std::binary_semaphore registered{0};
        static inline std::binary_semaphore resume{0};

        static time_point now() noexcept
        {
            // The shared waiter reads the clock after registering to sleep.
            registered.release();
            static_cast<void>(resume.try_acquire_for(3s));
            return time_point{};
        }
    };


    void wake_before_kernel_wait(bool stop)
    {
        using namespace bcpp::concurrency;
        using test_support::require;
        using clock = pause_before_kernel_wait;

        detail::shared_blocking_storage storage;
        detail::process_shared_signal_counter state{storage};
        std::binary_semaphore returned{0};
        bool retry = false;
        std::jthread worker([&]
        {
            retry = state.wait_if_zero(clock::time_point{} + 5s);
            returned.release();
        });

        require(clock::registered.try_acquire_for(2s), "the waiter must register before the wake");
        if (stop)
            state.stop();
        else
            state.increment(0);
        clock::resume.release();

        auto prompt = returned.try_acquire_for(2s);
        if (not prompt)
            state.stop();
        worker.join();
        require(prompt, "a completed wake must invalidate the kernel wait value");
        require(retry == (not stop), "only publication should cause another scan");
        if (not stop)
            state.decrement(0);
    }



    void ordinary_select_remains_immediate()
    {
        blocking_signal_set<0> signals{64};
        auto hint = bcpp::concurrency::signal_id{0};

        test_support::require(not signals.select(hint).valid(),
                "ordinary select on a blocking signal set must remain immediate");
    }


    void timed_select_returns_ready_signal()
    {
        blocking_signal_set<0> signals{64};
        auto hint = bcpp::concurrency::signal_id{0};
        auto ready = bcpp::concurrency::signal_id{7};

        test_support::require(signals.set(ready), "ready signal must be publishable");
        test_support::require(signals.select(hint, 1s) == ready,
                "timed select must consume an already-ready signal without waiting");
    }


    void timed_select_wakes_for_set(auto timeout)
    {
        blocking_signal_set<0> signals{64};
        auto hint = bcpp::concurrency::signal_id{0};
        auto ready = bcpp::concurrency::signal_id{9};

        std::jthread publisher([&]
        {
            std::this_thread::sleep_for(5ms);
            signals.set(ready);
        });

        test_support::require(signals.select(hint, timeout) == ready,
                "empty-to-nonempty transition must wake a timed selector");
    }


    void stop_wakes_timed_select()
    {
        blocking_signal_set<0> signals{64};
        std::latch entered{1};
        std::atomic<bool> returnedInvalid{false};

        std::jthread waiter
        {
            [&]
            {
                auto hint = bcpp::concurrency::signal_id{0};
                entered.count_down();
                returnedInvalid.store(not signals.select(hint, 30s).valid());
            }
        };

        entered.wait();
        signals.stop();
        waiter.join();

        test_support::require(returnedInvalid.load(), "stop must wake a timed selector with an invalid signal");
    }


    void zero_timeout_is_one_immediate_attempt()
    {
        blocking_signal_set<0> signals{64};
        auto setHint = bcpp::concurrency::signal_id{0};

        test_support::require(not signals.select(setHint, 0ns).valid(),
                "zero-timeout set select must immediately report no signal");

        test_support::require(signals.set(bcpp::concurrency::signal_id{7}), "set try-select signal must be publishable");
        setHint = bcpp::concurrency::signal_id{0};

        test_support::require(signals.select(setHint, 0ns) == bcpp::concurrency::signal_id{7},
                "zero-timeout set select must consume a ready signal");
    }


    template <std::size_t tree_depth>
    void initialize_shared_state_from_populated_trees()
    {
        using namespace bcpp::concurrency;
        using test_support::require;
        using set_type = shared_signal_set<tree_depth, bcpp::synchronization_mode::blocking>;
        constexpr auto capacity = set_type::tree_type::capacity;
        std::array<typename set_type::tree_type, 3> trees;
        typename set_type::shared_state_type state;

        {
            set_type previous{trees, state};
            previous.stop();
            set_type attached{trees, state};
            require(not state.signals_.try_register_waiter(), "ordinary attachment must preserve stop");
        }

        // Exercise every root lane, an empty tree, and two bits in the last lane.
        for (std::size_t id = 0; id < capacity; ++id)
            trees[0].set(signal_id{id});
        trees[2].set(signal_id{capacity - 2});
        trees[2].set(signal_id{capacity - 1});

        set_type::initialize_shared_state(trees, state);
        set_type signals{trees, state};
        for (std::size_t id = 0; id < capacity; ++id)
        {
            signal_id hint{id};
            require(signals.select(hint) == signal_id{id}, "initialization must preserve every ready ID");
        }

        signal_id hint{3 * capacity - 2};
        require(signals.select(hint) == signal_id{3 * capacity - 2}, "preserve the last tree's offset");
        require(not state.signals_.try_register_waiter(), "the final signal must still prevent sleep");
        require(signals.select(hint, 1s) == signal_id{3 * capacity - 1}, "drain the last signal");
        require(state.signals_.try_register_waiter(), "initialization must clear stop and balance the full population");
        require(signals.set(signal_id{7}), "publish after draining the restored set");
        require(signals.select(hint, 1s) == signal_id{7}, "consume a new publication after restart");
    }


    template <std::size_t tree_depth>
    void blocking_set_drains_preloaded_trees()
    {
        using signal_set = blocking_signal_set<tree_depth>;
        using bcpp::concurrency::signal_id;
        using test_support::require;

        std::array<typename signal_set::tree_type, 3> trees;
        trees[0].set(signal_id{1});
        trees[0].set(signal_id{2});
        trees[2].set(signal_id{3});

        signal_set signals{trees};

        signal_id hint{0};
        require(signals.select(hint) == signal_id{1}, "first preloaded signal must be selectable");
        require(signals.select(hint) == signal_id{2}, "second preloaded signal must be selectable");
        require(signals.select(hint) == signal_id{2 * signal_set::tree_type::capacity + 3},
                "the last preloaded signal must include its tree offset");
        require(not signals.select(hint).valid(), "all preloaded trees must drain");

        auto ready = signal_id{2 * signal_set::tree_type::capacity + 7};
        require(signals.set(ready), "republish into the last tree");
        require(not signals.set(ready), "reject a duplicate in the last tree");
        require(signals.select(hint, 1s) == ready, "timed selection must consume the new signal");
        require(not signals.select(hint).valid(), "each publication must drain exactly once");
    }


    void timed_select_honors_timeout()
    {
        blocking_signal_set<0> signals{64};
        auto hint = bcpp::concurrency::signal_id{0};
        auto timeout = 20ms;
        auto started = std::chrono::steady_clock::now();

        auto selected = signals.select(hint, timeout);
        auto elapsed = std::chrono::steady_clock::now() - started;

        test_support::require(not selected.valid(), "timed select must return invalid on timeout");
        test_support::require(elapsed >= timeout / 2, "timed select must not return immediately");
        test_support::require(elapsed < 1s, "timed select must not substantially exceed its timeout");
    }


    struct pause_after_root_reservation : bcpp::concurrency::fairness_selector
    {
        using fairness_selector::fairness_selector;

        static inline std::binary_semaphore reserved{0};
        static inline std::binary_semaphore resume{0};
        static inline bool resumed = false;

        template <bcpp::concurrency::branch_node_traits_concept Traits>
        std::size_t select(Traits traits, std::uint64_t hint, std::uint64_t counters) noexcept
        {
            // A depth-two tree reaches level one after claiming the root count.
            if constexpr (Traits::level == 1)
            {
                reserved.release();
                // Let the test finish even if the other selector never times out.
                resumed = resume.try_acquire_for(2s);
            }
            return fairness_selector::select(traits, hint, counters);
        }
    };


    void timed_select_expires_during_reservation(auto & signals)
    {
        using selector = pause_after_root_reservation;
        auto ready = bcpp::concurrency::signal_id{7};
        test_support::require(signals.set(ready), "the only signal must be publishable");

        bcpp::concurrency::signal_id claimed;
        std::jthread owner([&]
        {
            auto hint = bcpp::concurrency::signal_id{0};
            claimed = signals.template select<selector>(hint);
        });

        test_support::require(selector::reserved.try_acquire_for(2s), "first selector must reserve the root");
        auto hint = bcpp::concurrency::signal_id{0};
        auto started = std::chrono::steady_clock::now();
        auto selected = signals.select(hint, 5ms);
        auto elapsed = std::chrono::steady_clock::now() - started;
        selector::resume.release();
        owner.join();

        test_support::require(selector::resumed, "timeout must not depend on the first selector finishing");
        test_support::require(not selected.valid() && not hint.valid() && elapsed >= 5ms,
                "second selector must time out with an invalid signal and hint");
        test_support::require(claimed == ready && not signals.select(hint).valid(),
                "first selector must consume the only reserved signal");
    }


    void publication_during_reservation()
    {
        using bcpp::concurrency::signal_id;
        using test_support::require;
        using selector = pause_after_root_reservation;
        blocking_signal_set<2> signals{512};
        require(signals.set(signal_id{128}), "publish the only signal");

        signal_id claimed;
        signal_id hint{0};
        std::jthread owner([&] { claimed = signals.select<selector>(hint); });
        require(selector::reserved.try_acquire_for(2s), "reserve the last root count");

        // The owner saw only 128. Publish into two other leaves and take
        // 128 before the owner tries its level-one compare-exchange.
        signal_id otherHint;
        require(not signals.select(otherHint).valid(), "the reservation must exclude other selectors");
        require(not signals.set(signal_id{128}), "the reserved bit is still set");
        require(signals.set(signal_id{0}) && signals.set(signal_id{64}), "publish two other leaves");
        otherHint = signal_id{128};
        require(signals.select(otherHint) == signal_id{128}, "a new reservation can take the original ID");
        selector::resume.release();
        require(selector::reserved.try_acquire_for(2s), "the changed counters must force a retry");
        selector::resume.release();
        owner.join();

        require(claimed == signal_id{0} && hint == signal_id{64},
                "the retry must choose a live leaf and discard the failed attempt's hint state");
        require(signals.select(hint) == signal_id{64}, "the last publication must remain selectable");
        require(not signals.select(hint).valid(), "each publication must drain exactly once");
    }


    void one_transition_wakes_multiple_selectors()
    {
        constexpr auto waiterCount = 4;
        blocking_signal_set<0> signals{64};
        std::latch ready{waiterCount};
        std::latch start{1};
        std::atomic<std::uint32_t> selectedCount{0};
        std::atomic<std::uint64_t> selectedMask{0};
        std::vector<std::jthread> waiters;

        for (auto waiter = 0; waiter < waiterCount; ++waiter)
            waiters.emplace_back([&]
            {
                auto hint = bcpp::concurrency::signal_id{0};
                ready.count_down();
                start.wait();
                auto selected = signals.select(hint, 2s);

                if (selected.valid())
                {
                    selectedCount.fetch_add(1);
                    selectedMask.fetch_or(1ull << static_cast<bcpp::concurrency::signal_id::value_type>(selected));
                }
            });

        ready.wait();
        start.count_down();

        for (auto signal = 0; signal < waiterCount; ++signal)
            test_support::require(signals.set(bcpp::concurrency::signal_id{static_cast<std::uint64_t>(signal)}),
                    "each waiting selector must receive a distinct signal");

        for (auto & waiter : waiters)
            waiter.join();

        test_support::require(selectedCount.load() == waiterCount,
                "one nonempty transition must release every selector needed to drain the tree");
        test_support::require(selectedMask.load() == 0xfull,
                "concurrent selectors must consume each published signal exactly once");
        bcpp::concurrency::signal_id hint;
        test_support::require(not signals.select(hint).valid(), "all signals must have drained");
    }


    template <std::size_t tree_depth>
    void concurrent_shard_transitions_do_not_lose_wakes()
    {
        constexpr std::size_t shardCount = 4;
        constexpr std::size_t consumerCount = 4;
        constexpr std::size_t repetitionCount = 5'000;
        constexpr auto treeCapacity = test_support::signal_tree<tree_depth>::capacity;
        constexpr auto selectionCount = shardCount * repetitionCount;

        blocking_signal_set<tree_depth> signals{treeCapacity * shardCount};
        std::array<std::atomic<std::size_t>, shardCount> selectedPerShard;
        std::atomic<std::size_t> nextSelection{0};
        std::atomic<bool> failed{false};
        std::barrier start{shardCount + consumerCount};
        std::vector<std::jthread> producers;
        std::vector<std::jthread> consumers;

        for (auto & selected : selectedPerShard)
            selected.store(0, std::memory_order_relaxed);

        for (std::size_t shard = 0; shard < shardCount; ++shard)
            producers.emplace_back([&, shard]
            {
                auto signal = bcpp::concurrency::signal_id{(shard * treeCapacity) + 7};
                start.arrive_and_wait();

                for (std::size_t repetition = 0; repetition < repetitionCount; ++repetition)
                {
                    while ((not signals.set(signal)) && (not failed.load(std::memory_order_relaxed)))
                        std::this_thread::yield();

                    if (failed.load(std::memory_order_relaxed))
                        return;
                }
            });

        for (std::size_t consumer = 0; consumer < consumerCount; ++consumer)
            consumers.emplace_back([&, consumer]
            {
                auto hint = bcpp::concurrency::signal_id{(consumer % shardCount) * treeCapacity};
                start.arrive_and_wait();

                for (;;)
                {
                    auto selection = nextSelection.fetch_add(1, std::memory_order_relaxed);
                    if (selection >= selectionCount)
                        return;

                    auto selected = signals.select(hint, 10s);
                    if (not selected.valid())
                    {
                        if (not failed.exchange(true, std::memory_order_relaxed))
                            signals.stop();
                        return;
                    }

                    auto selectedValue = static_cast<bcpp::concurrency::signal_id::value_type>(selected);
                    auto shard = selectedValue / treeCapacity;
                    if ((shard >= shardCount) || (selectedValue != ((shard * treeCapacity) + 7)))
                    {
                        if (not failed.exchange(true, std::memory_order_relaxed))
                            signals.stop();
                        return;
                    }

                    selectedPerShard[shard].fetch_add(1, std::memory_order_relaxed);
                }
            });

        for (auto & producer : producers)
            producer.join();
        for (auto & consumer : consumers)
            consumer.join();

        test_support::require(not failed.load(std::memory_order_relaxed),
                "concurrent physical-tree transitions must not lose a blocking wake");
        for (auto const & selected : selectedPerShard)
            test_support::require(selected.load(std::memory_order_relaxed) == repetitionCount,
                    "every physical tree transition must be selected exactly once");
        bcpp::concurrency::signal_id hint;
        test_support::require(not signals.select(hint).valid(), "all signals must have drained");
    }


    void repeated_set_select_transitions_do_not_lose_wakes()
    {
        constexpr auto repetitionCount = 10'000;
        blocking_signal_set<0> signals{64};
        std::atomic<bool> failed{false};

        std::jthread selector
        {
            [&]
            {
                auto hint = bcpp::concurrency::signal_id{0};

                for (auto repetition = 0; repetition < repetitionCount; ++repetition)
                    if (signals.select(hint, 5s) != bcpp::concurrency::signal_id{7})
                    {
                        failed.store(true);
                        return;
                    }
            }
        };

        for (auto repetition = 0; repetition < repetitionCount; ++repetition)
            while (not signals.set(bcpp::concurrency::signal_id{7}))
                std::this_thread::yield();

        selector.join();

        test_support::require(not failed.load(), "repeated empty transitions must not lose a wake");
        bcpp::concurrency::signal_id hint;
        test_support::require(not signals.select(hint).valid(), "all signals must have drained");
    }


} // namespace


int main()
{
    return test_support::run_suite([]
    {
        test_support::run("publisher paused before wake", publisher_paused_before_wake);
        test_support::run("ordinary blocking-set select", ordinary_select_remains_immediate);
        test_support::run("timed select of ready signal", timed_select_returns_ready_signal);
        test_support::run("timed select wakes for set", [] { timed_select_wakes_for_set(5s); });
        test_support::run("maximum nanoseconds wait for set", []
        {
            timed_select_wakes_for_set(std::chrono::nanoseconds::max());
        });
        test_support::run("maximum milliseconds wait for set", []
        {
            timed_select_wakes_for_set(std::chrono::milliseconds::max());
        });
        test_support::run("stop wakes timed select", stop_wakes_timed_select);
        test_support::run("zero timeout is immediate selection", zero_timeout_is_one_immediate_attempt);
        test_support::run("signal_set<0> preloaded trees", blocking_set_drains_preloaded_trees<0>);
        test_support::run("signal_set<1> preloaded trees", blocking_set_drains_preloaded_trees<1>);
        test_support::run("signal_set<2> preloaded trees", blocking_set_drains_preloaded_trees<2>);
        test_support::run("timed select timeout", timed_select_honors_timeout);
        test_support::run("publication during a root reservation", publication_during_reservation);
        test_support::run("private timed select during a reservation", []
        {
            blocking_signal_set<2> signals{64};
            timed_select_expires_during_reservation(signals);
        });
        test_support::run("signal count balance", signal_count_balance);
        test_support::run("idle shared wait", idle_shared_wait_reaches_deadline);
        test_support::run("publication before kernel wait", [] { wake_before_kernel_wait(false); });
        test_support::run("stop before kernel wait", [] { wake_before_kernel_wait(true); });
        test_support::run("shared_signal_set<0> explicit initialization",
                initialize_shared_state_from_populated_trees<0>);
        test_support::run("shared_signal_set<1> explicit initialization",
                initialize_shared_state_from_populated_trees<1>);
        test_support::run("shared_signal_set<2> explicit initialization",
                initialize_shared_state_from_populated_trees<2>);
        test_support::run("shared timed select during a reservation", []
        {
            using shared_set = bcpp::concurrency::shared_signal_set<2, bcpp::synchronization_mode::blocking>;
            std::array<shared_set::tree_type, 1> trees;
            shared_set::shared_state_type state;
            shared_set signals{trees, state};
            timed_select_expires_during_reservation(signals);
        });
        test_support::run("one transition wakes multiple selectors",
                one_transition_wakes_multiple_selectors);
        test_support::run("signal_set<0> concurrent blocking shard transitions",
                concurrent_shard_transitions_do_not_lose_wakes<0>);
        test_support::run("signal_set<1> concurrent blocking shard transitions",
                concurrent_shard_transitions_do_not_lose_wakes<1>);
        test_support::run("signal_set<2> concurrent blocking shard transitions",
                concurrent_shard_transitions_do_not_lose_wakes<2>);
        test_support::run("repeated set/select transitions",
                repeated_set_select_transitions_do_not_lose_wakes);
    });
}
