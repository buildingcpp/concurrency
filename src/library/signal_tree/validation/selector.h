#pragma once

#include <cstddef>
#include <cstdint>


namespace bcpp::concurrency::compile_time_validation
{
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

} // namespace bcpp::concurrency::compile_time_validation
