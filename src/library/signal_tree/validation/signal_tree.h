#pragma once

#include <chrono>


namespace bcpp::concurrency::compile_time_validation
{
    template <std::size_t Depth>
    using tree = signal_tree<signal_tree_traits<Depth, signal_tree_wrap_policy::wrap>>;

    using default_tree = signal_tree<default_signal_tree_traits>;

    static_assert(tree<0>::capacity == 64);
    static_assert(tree<1>::capacity == 512);
    static_assert(tree<2>::capacity == 2'048);

    static_assert(detail::signal_tree_layout<0>::node_count == 1);
    static_assert(detail::signal_tree_layout<1>::level_node_count<0>() == 8);
    static_assert(detail::signal_tree_layout<1>::level_offset<1>() == 8);
    static_assert(detail::signal_tree_layout<1>::node_count == 9);
    static_assert(detail::signal_tree_layout<2>::level_node_count<0>() == 32);
    static_assert(detail::signal_tree_layout<2>::level_offset<1>() == 32);
    static_assert(detail::signal_tree_layout<2>::level_node_count<1>() == 4);
    static_assert(detail::signal_tree_layout<2>::level_offset<2>() == 36);
    static_assert(detail::signal_tree_layout<2>::node_count == 37);

    static_assert(alignof(tree<0>) == 64);
    static_assert(alignof(tree<1>) == 64);
    static_assert(alignof(tree<2>) == 64);
    static_assert(sizeof(tree<0>) == 64);
    static_assert(sizeof(tree<1>) == 576);
    static_assert(sizeof(tree<2>) == 2'368);
    static_assert(std::is_standard_layout_v<tree<0>>);
    static_assert(std::is_standard_layout_v<tree<1>>);
    static_assert(std::is_standard_layout_v<tree<2>>);

    static_assert(signal_tree_traits_concept<default_signal_tree_traits>);
    static_assert(not signal_tree_traits_concept<std::int32_t>);
    static_assert(std::same_as<decltype(signal_tree{}), default_tree>);
    static_assert(std::same_as<decltype(default_tree::set_result::setSuccessful_), bool>);
    static_assert(std::same_as<decltype(default_tree::set_result::transition_), default_tree::set_transition>);
    static_assert(std::same_as<decltype(default_tree::select_result::signal_), signal_id>);
    static_assert(std::same_as<decltype(default_tree::select_result::transition_), default_tree::select_transition>);


    template <typename T>
    concept has_timed_select = requires (T & signals, signal_id & hint)
    {
        signals.select(hint, std::chrono::milliseconds{1});
    };

    static_assert(not has_timed_select<tree<0>>);

} // namespace bcpp::concurrency::compile_time_validation
