#pragma once

#include <library/signal_tree.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>


namespace locality
{
    inline constexpr std::size_t chain_count = 16'384;
    inline constexpr std::size_t length = 7;
    inline constexpr std::size_t population = chain_count * length;
    inline constexpr std::size_t capacity = bcpp::concurrency::tree_capacity_v<5>;
    static_assert(capacity == 131'072);

    using cycle = std::array<std::size_t, length>;

    struct workload
    {
        explicit workload(std::string_view layout);

        std::vector<cycle> cycles_;
        std::vector<std::size_t> next_;
        std::size_t leafCrossings_{};
        std::size_t treeCrossings_{};
    };
}
