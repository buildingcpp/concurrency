#pragma once

#include <library/signal_tree/node_traits.h>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>


namespace bcpp::concurrency::compile_time_validation
{
    template <typename Selector, std::size_t Level>
    consteval bool supports_branch_levels()
    {
        if constexpr (Level == 0)
            return true;
        else
            return requires (Selector & selector, std::uint64_t hint, std::uint64_t counters)
            {
                { selector.select(node_traits<Level>{}, hint, counters) } noexcept -> std::same_as<std::size_t>;
            } && supports_branch_levels<Selector, Level - 1>();
    }


    // Put one signal in each occupied child.
    template <typename Node>
    consteval std::uint64_t child_counters(std::uint64_t ready)
    {
        std::uint64_t counters{};
        for (std::size_t child = 0; child < Node::lanes_per_node; ++child)
            if (ready & (1ull << child))
                counters |= 1ull << (child * Node::lane_width);
        return counters;
    }


    template <typename Selector, std::size_t Depth>
    consteval bool selects_occupied_child()
    {
        using root = node_traits<Depth>;
        for (std::uint64_t ready = 1; ready < (1ull << root::lanes_per_node); ++ready)
        {
            auto counters = child_counters<root>(ready);
            for (std::uint64_t child = 0; child < root::lanes_per_node; ++child)
            {
                Selector selector{std::integral_constant<std::size_t, root::node_capacity>{}};
                auto hint = child * root::lane_capacity;
                auto selected = selector.select(root{}, hint, counters);
                if (selected >= root::lanes_per_node || (ready & (1ull << selected)) == 0)
                    return false;
            }
        }
        return true;
    }


    template <typename Selector, std::size_t Depth>
    consteval bool validate_root_selection()
    {
        // A selector may depend on runtime state. Check its choices when constant evaluation is possible.
        if constexpr (requires { typename std::bool_constant<selects_occupied_child<Selector, Depth>()>; })
            return selects_occupied_child<Selector, Depth>();
        else
            return true;
    }

} // namespace bcpp::concurrency::compile_time_validation
