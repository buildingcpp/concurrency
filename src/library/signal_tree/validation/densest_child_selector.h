#pragma once

#include "./selector.h"


namespace bcpp::concurrency::compile_time_validation
{
    static_assert(selector_concept<densest_child_selector>);
    static_assert(selects_occupied_child<densest_child_selector, 1>());
    static_assert(selects_occupied_child<densest_child_selector, 2>());
    static_assert(selects_occupied_child<densest_child_selector, 6>());

    // Depth one packs one child per byte, with child 0 in the low byte.
    using root = node_traits<1>;
    inline constexpr densest_child_selector densest{std::integral_constant<std::size_t, root::node_capacity>{}};
    static_assert(densest.select(root{}, 0, 0x00'00'00'03'00'00'02'02ull) == 0);
    static_assert(densest.select(root{}, 0, 0x00'00'00'03'00'00'02'01ull) == 1);
    static_assert(densest.select(root{}, 0, 0x00'00'00'03'00'00'01'01ull) == 4);

} // namespace bcpp::concurrency::compile_time_validation
