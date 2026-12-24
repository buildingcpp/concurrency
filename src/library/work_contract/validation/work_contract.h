#pragma once

#include <type_traits>


namespace bcpp::concurrency::compile_time_validation
{
    static_assert(std::is_default_constructible_v<work_contract>);
    static_assert(not std::is_copy_constructible_v<work_contract>);
    static_assert(not std::is_copy_assignable_v<work_contract>);
    static_assert(std::is_nothrow_move_constructible_v<work_contract>);
    static_assert(std::is_nothrow_move_assignable_v<work_contract>);
    static_assert(std::is_nothrow_destructible_v<work_contract>);

} // namespace bcpp::concurrency::compile_time_validation
