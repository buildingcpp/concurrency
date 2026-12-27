#include "test_support.h"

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
    void non_empty_tree_count_tracks_physical_trees()
    {
        constexpr auto treeCapacity = test_support::signal_tree<tree_depth>::capacity;
        blocking_signal_set<tree_depth> signals{treeCapacity * 2};
        auto first = bcpp::concurrency::signal_id{1};
        auto second = bcpp::concurrency::signal_id{2};
        auto otherTree = bcpp::concurrency::signal_id{treeCapacity + 1};

        test_support::require(signals.non_empty_tree_count() == 0,
                "new blocking signal set must have zero nonempty trees");
        test_support::require(signals.set(first), "first physical tree must accept a signal");
        test_support::require(signals.non_empty_tree_count() == 1,
                "first signal must increment the nonempty-tree count");
        test_support::require(not signals.set(first), "duplicate signal must remain idempotent");
        test_support::require(signals.non_empty_tree_count() == 1,
                "duplicate signal must not increment the nonempty-tree count");
        test_support::require(signals.set(second), "same physical tree must accept another signal");
        test_support::require(signals.non_empty_tree_count() == 1,
                "additional signal in one tree must not increment the tree count");
        test_support::require(signals.set(otherTree), "second physical tree must accept a signal");
        test_support::require(signals.non_empty_tree_count() == 2,
                "second physical tree must increment the nonempty-tree count");

        auto hint = bcpp::concurrency::signal_id{0};
        test_support::require(signals.select(hint).valid(), "first signal must be selectable");
        test_support::require(signals.non_empty_tree_count() == 2,
                "selecting from a still-nonempty tree must preserve the tree count");
        test_support::require(signals.select(hint).valid(), "second signal must be selectable");
        test_support::require(signals.non_empty_tree_count() == 1,
                "selecting the final signal in one tree must decrement the tree count");
        test_support::require(signals.select(hint).valid(), "other tree signal must be selectable");
        test_support::require(signals.non_empty_tree_count() == 0,
                "draining every tree must restore a zero tree count");
    }


    template <std::size_t tree_depth>
    void blocking_set_counts_preloaded_trees()
    {
        using signal_set = blocking_signal_set<tree_depth>;
        using bcpp::concurrency::signal_id;
        using test_support::require;

        std::array<typename signal_set::tree_type, 3> trees;
        trees[0].set(signal_id{1});
        trees[0].set(signal_id{2});
        trees[2].set(signal_id{3});

        signal_set signals{trees};
        require(signals.non_empty_tree_count() == 2, "count each populated tree once");

        signal_id hint{0};
        require(signals.select(hint) == signal_id{1}, "first preloaded signal must be selectable");
        require(signals.non_empty_tree_count() == 2, "the first tree still contains a signal");
        require(signals.select(hint) == signal_id{2}, "second preloaded signal must be selectable");
        require(signals.non_empty_tree_count() == 1, "only the last tree should remain populated");
        require(signals.select(hint) == signal_id{2 * signal_set::tree_type::capacity + 3},
                "the last preloaded signal must include its tree offset");
        require(signals.non_empty_tree_count() == 0, "all preloaded trees must drain");

        require(signals.set(signal_id{7}), "republish into a drained tree");
        require(signals.non_empty_tree_count() == 1, "republishing must restore the wakeup count");
        require(signals.select(hint, 1s) == signal_id{7}, "timed selection must consume the new signal");
        require(signals.non_empty_tree_count() == 0, "timed selection must balance the count");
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

        template <bcpp::concurrency::branch_node_traits_concept Traits>
        std::size_t select(Traits traits, std::uint64_t hint, std::uint64_t counters) noexcept
        {
            // A depth-two tree reaches level one after claiming the root count.
            if constexpr (Traits::level == 1)
            {
                reserved.release();
                // Let the test finish even if the other selector never times out.
                static_cast<void>(resume.try_acquire_for(2s));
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
        auto stillReserved = signals.non_empty_tree_count() == 1;
        selector::resume.release();
        owner.join();

        test_support::require(stillReserved, "timeout must not depend on the first selector finishing");
        test_support::require(not selected.valid() && not hint.valid() && elapsed >= 5ms,
                "second selector must time out with an invalid signal and hint");
        test_support::require(claimed == ready && signals.non_empty_tree_count() == 0,
                "first selector must consume the reserved signal and balance the count");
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
        require(signals.non_empty_tree_count() == 1, "the republished tree must still be counted");
        require(signals.select(hint) == signal_id{64}, "the last publication must remain selectable");
        require(not signals.select(hint).valid() && signals.non_empty_tree_count() == 0,
                "each publication must drain once and balance the wakeup count");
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
        test_support::require(signals.non_empty_tree_count() == 0,
                "concurrent drain must restore a zero tree count");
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
        test_support::require(signals.non_empty_tree_count() == 0,
                "concurrent physical-tree transitions must leave the shared count balanced");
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
        test_support::require(signals.non_empty_tree_count() == 0,
                "repeated transitions must leave the nonempty-tree count balanced");
    }


} // namespace


int main()
{
    return test_support::run_suite([]
    {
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
        test_support::run("signal_set<0> physical-tree count",
                non_empty_tree_count_tracks_physical_trees<0>);
        test_support::run("signal_set<1> physical-tree count",
                non_empty_tree_count_tracks_physical_trees<1>);
        test_support::run("signal_set<2> physical-tree count",
                non_empty_tree_count_tracks_physical_trees<2>);
        test_support::run("signal_set<0> preloaded trees", blocking_set_counts_preloaded_trees<0>);
        test_support::run("signal_set<1> preloaded trees", blocking_set_counts_preloaded_trees<1>);
        test_support::run("signal_set<2> preloaded trees", blocking_set_counts_preloaded_trees<2>);
        test_support::run("timed select timeout", timed_select_honors_timeout);
        test_support::run("publication during a root reservation", publication_during_reservation);
        test_support::run("private timed select during a reservation", []
        {
            blocking_signal_set<2> signals{64};
            timed_select_expires_during_reservation(signals);
        });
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
