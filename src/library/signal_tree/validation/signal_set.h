#pragma once

#include <array>
#include <concepts>


namespace bcpp::concurrency::compile_time_validation
{
    static_assert(std::same_as<decltype(signal_set{std::size_t{1}}), signal_set<default_signal_tree_traits::tree_size>>);
    static_assert(signal_set<0>::required_tree_count(0) == 1);
    static_assert(signal_set<0>::required_tree_count(1) == 1);
    static_assert(signal_set<0>::required_tree_count(tree<0>::capacity + 1) == 2);

    using external_signal_set = signal_set<0>;
    using external_tree_span = std::span<typename external_signal_set::tree_type>;
    using blocking_signal_set = signal_set<0, synchronization_mode::blocking>;
    using shared_nonblocking_signal_set = shared_signal_set<0>;
    using shared_blocking_signal_set = shared_signal_set<0, synchronization_mode::blocking>;

    static_assert(std::constructible_from<external_signal_set, external_tree_span>);
    static_assert(std::constructible_from<shared_nonblocking_signal_set, external_tree_span>);
    static_assert(std::same_as<shared_nonblocking_signal_set,
            signal_set<0, synchronization_mode::non_blocking,
                    process_sharing::process_shared>>);


    template <std::size_t N>
    consteval bool capacity_rounding()
    {
        using set = signal_set<N>;
        constexpr auto capacity = set::tree_type::capacity;
        std::array<typename set::tree_type, 2> trees{};

        return set{0}.max() == capacity - 1
            && set{1}.max() == capacity - 1
            && set{capacity}.max() == capacity - 1
            && set{capacity + 1}.max() == 2 * capacity - 1
            && set{2 * capacity + 7}.max() == 3 * capacity - 1
            && set{trees}.max() == 2 * capacity - 1;
    }

    static_assert(capacity_rounding<0>());
    static_assert(capacity_rounding<1>());
    static_assert(capacity_rounding<2>());


    template <typename T>
    concept has_simple_signal_api = requires (T & signals, signal_id signal, signal_id & hint)
    {
        { signals.set(signal) } -> std::same_as<bool>;
        { signals.select(hint) } -> std::same_as<signal_id>;
    };

    static_assert(not has_timed_select<signal_set<0>>);
    static_assert(has_simple_signal_api<signal_set<0>>);

#ifndef BCPP_CONCURRENCY_POLLING_ONLY
    static_assert(std::constructible_from<blocking_signal_set, external_tree_span>);
#ifdef __linux__
    static_assert(not std::constructible_from<shared_blocking_signal_set, external_tree_span>);
    static_assert(std::constructible_from<shared_blocking_signal_set, external_tree_span,
            typename shared_blocking_signal_set::shared_state_type &>);
#endif
    static_assert(has_timed_select<blocking_signal_set>);
    static_assert(has_simple_signal_api<blocking_signal_set>);
#endif

} // namespace bcpp::concurrency::compile_time_validation
