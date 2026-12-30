#pragma once

#include "./fairness_selector.h"
#include "./signal_id.h"
#include "./signal_tree.h"

#include <include/non_copyable.h>
#include <include/synchronization_mode.h>

#ifndef BCPP_CONCURRENCY_POLLING_ONLY
#include "./blocking_state.h"
#endif

#include <bit>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>
#include <vector>


namespace bcpp::concurrency::detail
{
    struct no_blocking_state
    {
        constexpr explicit no_blocking_state(std::size_t) noexcept {}
    };

#ifdef BCPP_CONCURRENCY_POLLING_ONLY
    struct process_shared_blocking_state;
    template <process_sharing> class blocking_state;
#endif
}


namespace bcpp::concurrency
{

    //==============================================================================
    template
    <
        std::size_t tree_depth = default_signal_tree_traits::tree_size,
        synchronization_mode mode = synchronization_mode::non_blocking,
        process_sharing sharing = process_sharing::process_private
    >
    class signal_set :
        non_copyable
    {
    public:

        static auto constexpr blocking = (mode == synchronization_mode::blocking);
#ifndef __linux__
        static_assert(!blocking || sharing == process_sharing::process_private,
                "Process-shared blocking signal sets require Linux futexes");
#endif

        using tree_traits = signal_tree_traits<tree_depth, (tree_depth == 0) ? signal_tree_wrap_policy::no_wrap : signal_tree_wrap_policy::wrap>;

        using tree_type = signal_tree<tree_traits>;
        using shared_state_type = detail::process_shared_blocking_state;

        constexpr signal_set(std::size_t capacity) requires (sharing == process_sharing::process_private);

        constexpr explicit signal_set(std::span<tree_type>) noexcept(not blocking)
            requires ((not blocking) || (sharing == process_sharing::process_private));

        signal_set(std::span<tree_type>, shared_state_type &) noexcept
            requires (blocking && (sharing == process_sharing::process_shared));

        // Requires consistent trees and exclusive access, including no suspended operations.
        static void initialize_shared_state(std::span<tree_type const>, shared_state_type &) noexcept
            requires (blocking && (sharing == process_sharing::process_shared));

        static constexpr std::size_t required_tree_count(std::size_t capacity) noexcept
        {
            return (capacity == 0) ? 1ull : (1ull + ((capacity - 1) / tree_type::capacity));
        }

        bool set(signal_id) noexcept;

        template <selector_concept<tree_depth> Selector = fairness_selector>
        signal_id select(signal_id & hint) noexcept;

        template <selector_concept<tree_depth> Selector = fairness_selector, typename Rep, typename Period>
        signal_id select(signal_id & hint, std::chrono::duration<Rep, Period> timeout) requires (blocking);

        void stop() noexcept requires (blocking);

        constexpr std::uint64_t max() const noexcept {return (capacity_ - 1ull);}

    private:

        using blocking_state_type = std::conditional_t<blocking, detail::blocking_state<sharing>, detail::no_blocking_state>;

        static constexpr std::uint64_t tree_capacity = tree_type::capacity;
        static constexpr std::uint64_t tree_capacity_mask = tree_capacity - 1ull;

        static std::uint64_t initial_signal_count(tree_type const & tree) noexcept requires (blocking)
        {
            using root = node_traits<tree_depth>;
            auto word = tree.node_.back().value_.load(std::memory_order_relaxed);
            if constexpr (root::is_leaf)
                return std::popcount(word);
            else
            {
                std::uint64_t signals = 0;
                for (std::size_t lane = 0; lane < root::lanes_per_node; ++lane)
                    signals += (word >> (lane * root::lane_width)) & lane_traits<tree_depth>::capacity;
                return signals;
            }
        }

        std::vector<tree_type>                  ownedSignalTrees_;
        std::span<tree_type>                    signalTrees_;
        std::size_t                             capacity_;
        [[no_unique_address]] blocking_state_type blockingState_;
    };

    template
    <
        std::size_t tree_depth,
        synchronization_mode mode = synchronization_mode::non_blocking
    >
    using shared_signal_set = signal_set<tree_depth, mode, process_sharing::process_shared>;

} // namespace bcpp::concurrency


//==============================================================================
template <std::size_t tree_depth, bcpp::synchronization_mode mode, bcpp::concurrency::process_sharing sharing>
constexpr bcpp::concurrency::signal_set<tree_depth, mode, sharing>::signal_set
(
    std::size_t capacity
) requires (sharing == process_sharing::process_private) :
    ownedSignalTrees_(required_tree_count(capacity)),
    signalTrees_(ownedSignalTrees_),
    capacity_(signalTrees_.size() * tree_capacity),
    blockingState_(signalTrees_.size())
{
}


//==============================================================================
template <std::size_t tree_depth, bcpp::synchronization_mode mode, bcpp::concurrency::process_sharing sharing>
constexpr bcpp::concurrency::signal_set<tree_depth, mode, sharing>::signal_set
(
    std::span<tree_type> signalTrees
) noexcept(not blocking) requires ((not blocking) || (sharing == process_sharing::process_private)) :
    signalTrees_(signalTrees),
    capacity_(signalTrees_.size() * tree_capacity),
    blockingState_(signalTrees_.size())
{
    assert(not signalTrees_.empty());

    if constexpr (blocking)
        for (std::size_t treeId = 0; treeId < signalTrees_.size(); ++treeId)
            blockingState_.initialize_signal_count(treeId, initial_signal_count(signalTrees_[treeId]));
}


//==============================================================================
template <std::size_t tree_depth, bcpp::synchronization_mode mode, bcpp::concurrency::process_sharing sharing>
inline bcpp::concurrency::signal_set<tree_depth, mode, sharing>::signal_set
(
    std::span<tree_type> signalTrees,
    shared_state_type & blockingState
) noexcept requires (blocking && (sharing == process_sharing::process_shared)) :
    signalTrees_(signalTrees),
    capacity_(signalTrees_.size() * tree_capacity),
    blockingState_(blockingState)
{
    assert(not signalTrees_.empty());
}


#ifndef BCPP_CONCURRENCY_POLLING_ONLY
//==============================================================================
template <std::size_t tree_depth, bcpp::synchronization_mode mode, bcpp::concurrency::process_sharing sharing>
inline void bcpp::concurrency::signal_set<tree_depth, mode, sharing>::initialize_shared_state
(
    std::span<tree_type const> signalTrees,
    shared_state_type & blockingState
) noexcept requires (blocking && (sharing == process_sharing::process_shared))
{
    assert(not signalTrees.empty());
    std::uint64_t signals = 0;
    for (auto const & tree : signalTrees)
        signals += initial_signal_count(tree);
    blockingState.signals_.initialize(signals);
}
#endif


#include "./validation/signal_set.h"


//==============================================================================
template <std::size_t tree_depth, bcpp::synchronization_mode mode, bcpp::concurrency::process_sharing sharing>
inline bool bcpp::concurrency::signal_set<tree_depth, mode, sharing>::set
(
    signal_id signalId
) noexcept
{
    if ((not signalId.valid()) || (signalId.value_ >= capacity_))
        return false;

    auto treeId = signalId.value_ / tree_capacity;
    auto localSignal = signal_id{signalId.value_ & tree_capacity_mask};
    if constexpr (blocking)
        blockingState_.increment_signal_count(treeId);

    auto published = signalTrees_[treeId].set(localSignal).setSuccessful_;
    if constexpr (blocking)
        if (not published)
            blockingState_.decrement_signal_count(treeId);

    return published;
}


//==============================================================================
template <std::size_t tree_depth, bcpp::synchronization_mode mode, bcpp::concurrency::process_sharing sharing>
template <bcpp::concurrency::selector_concept<tree_depth> Selector>
inline bcpp::concurrency::signal_id bcpp::concurrency::signal_set<tree_depth, mode, sharing>::select
(
    signal_id & hint
) noexcept
{
    auto treeId = 0ull;

    if ((hint.valid()) && (hint.value_ < capacity_))
        treeId = static_cast<std::size_t>(hint.value_ / tree_capacity);
    auto localHint = ((hint.valid()) && (hint.value_ < capacity_)) ? signal_id{hint.value_ & tree_capacity_mask} : signal_id{0};
    auto scanCount = signalTrees_.size();

    if constexpr (tree_depth == 0)
        if (localHint.value_ != 0)
            ++scanCount;

    for (auto scanned = 0ull; scanned < scanCount; ++scanned)
    {
        auto offset = treeId * tree_capacity;
        auto selected = signalTrees_[treeId].template select<Selector>(localHint).signal_;

        if (selected.valid())
        {
            if constexpr (blocking)
                blockingState_.decrement_signal_count(treeId);

            if (localHint.valid())
            {
                hint = signal_id{offset + localHint.value_};
            }
            else
            {
                treeId = (treeId + 1ull < signalTrees_.size()) ? treeId + 1ull : 0ull;
                hint = signal_id{treeId * tree_capacity};
            }
            return signal_id{offset + selected.value_};
        }
        treeId = (treeId + 1ull < signalTrees_.size()) ? treeId + 1ull : 0ull;
        localHint = signal_id{0};
        hint = signal_id{treeId * tree_capacity};
    }
    hint = {};
    return {};
}


//==============================================================================
template <std::size_t tree_depth, bcpp::synchronization_mode mode, bcpp::concurrency::process_sharing sharing>
template <bcpp::concurrency::selector_concept<tree_depth> Selector, typename Rep, typename Period>
inline bcpp::concurrency::signal_id bcpp::concurrency::signal_set<tree_depth, mode, sharing>::select
(
    signal_id & hint,
    std::chrono::duration<Rep, Period> timeout
) requires (blocking)
{
    if (timeout <= std::chrono::duration<Rep, Period>::zero())
        return select<Selector>(hint);

    using clock = std::chrono::steady_clock;
    using ticks = std::chrono::duration<long double, clock::period>;

    auto now = clock::now();
    auto deadline = clock::time_point::max();
    // Converting to integral clock ticks can overflow even before adding the timeout.
    auto requested = ticks{timeout};
    if (requested < deadline - now)
        deadline = now + std::chrono::ceil<clock::duration>(requested);

    while (true)
    {
        if (auto selected = select<Selector>(hint); selected.valid())
            return selected;
        // The count can stay positive after the last signal is claimed.
        if (clock::now() >= deadline)
            return {};
        if (not blockingState_.wait_until(deadline))
            return {};
    }
}


//==============================================================================
template <std::size_t tree_depth, bcpp::synchronization_mode mode, bcpp::concurrency::process_sharing sharing>
inline void bcpp::concurrency::signal_set<tree_depth, mode, sharing>::stop
(
) noexcept requires (blocking)
{
    blockingState_.stop();
}
