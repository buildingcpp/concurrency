#pragma once

#include "./selector.h"


namespace bcpp::concurrency::compile_time_validation
{
    static_assert(selector_concept<fairness_selector>);


    template <std::size_t Depth>
    consteval bool follows_hinted_path()
    {
        using node = node_traits<Depth>;
        constexpr std::integral_constant<std::size_t, node::node_capacity> capacity{};

        for (std::uint64_t ready = 1; ready < (1ull << node::lanes_per_node); ++ready)
        {
            auto counters = child_counters<node>(ready);
            for (std::size_t child = 0; child < node::lanes_per_node; ++child)
            {
                auto hint = child * node::lane_capacity;
                auto selected = fairness_selector{capacity}.select(node{}, hint, counters);

                // Increasing XOR distance tries the hinted child, its sibling,
                // then the neighboring pair, in order of preference.
                std::size_t distance = 0;
                while ((ready & (1ull << (child ^ distance))) == 0)
                    ++distance;
                if (selected != (child ^ distance))
                    return false;
            }
        }
        return true;
    }

    // The three branch layouts have 8, 4 and 2 children respectively.
    static_assert(follows_hinted_path<1>());
    static_assert(follows_hinted_path<2>());
    static_assert(follows_hinted_path<6>());

} // namespace bcpp::concurrency::compile_time_validation
