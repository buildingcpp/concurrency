#pragma once

#include "./node_traits.h"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>


namespace bcpp::concurrency
{

    //==============================================================================
    template <typename Selector>
    concept selector_concept = requires(Selector selector, std::uint64_t hint, std::uint64_t counters)
    {
        Selector{std::integral_constant<std::size_t, node_traits<1>::node_capacity>{}};
        { selector.mask_ } -> std::convertible_to<std::uint64_t>;
        { selector.select(node_traits<1>{}, hint, counters) } -> std::same_as<std::size_t>;
    };

} // namespace bcpp::concurrency
