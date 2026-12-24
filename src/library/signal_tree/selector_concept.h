#pragma once

#include "./node_traits.h"
#include "./validation/selector.h"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>


namespace bcpp::concurrency
{

    //==============================================================================
    template <typename Selector, std::size_t Depth = 1>
    concept selector_concept = requires (Selector & selector)
    {
        { Selector{std::integral_constant<std::size_t, node_traits<Depth>::node_capacity>{}} } noexcept;
        { static_cast<std::uint64_t>(selector.mask_) } noexcept;
    }
    && (Depth == 0 || requires (Selector & selector, Selector & other)
    {
        { Selector(selector) } noexcept;
        { selector = other } noexcept;
        requires compile_time_validation::supports_branch_levels<Selector, Depth>();
        requires compile_time_validation::validate_root_selection<Selector, Depth>();
    });

} // namespace bcpp::concurrency
