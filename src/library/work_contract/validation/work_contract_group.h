#pragma once


namespace bcpp::concurrency::compile_time_validation
{
    template <typename Group, typename WorkFunction>
    concept can_create_contract = requires (Group & group, WorkFunction && workFunction)
    {
        {group.create_contract(std::forward<WorkFunction>(workFunction))}
            -> std::same_as<work_contract>;
    };

    template <typename Group>
    concept can_try_execute = requires (Group & group, signal_id & hint)
    {
        {group.try_execute_next_contract()} -> std::same_as<bool>;
        {group.try_execute_next_contract(hint)} -> std::same_as<bool>;
    };

    static_assert(not std::is_copy_constructible_v<work_contract_group<>>);
    static_assert(not std::is_move_constructible_v<work_contract_group<>>);

    struct move_only_callable
    {
        move_only_callable(move_only_callable &&) = default;
        void operator()() const;
    };

    static_assert(std::invocable<move_only_callable &>);
    static_assert(not std::copy_constructible<move_only_callable>);
    static_assert(not can_create_contract<work_contract_group<>, move_only_callable>);
    static_assert(can_create_contract<work_contract_group<>, std::function<void()>>);
    static_assert(not can_try_execute<work_contract_group<>>);

    static_assert(work_contract_group<>::default_capacity == 512);
    static_assert(work_contract_group<64>::signals_per_subtree_v == 64);
    static_assert(not work_contract_group<>::blocking);
#ifndef BCPP_CONCURRENCY_POLLING_ONLY
    static_assert(can_try_execute<blocking_work_contract_group<>>);
    static_assert(blocking_work_contract_group<>::blocking);
    static_assert(std::is_same_v<
            blocking_work_contract_group<64>,
            work_contract_group<64, synchronization_mode::blocking>>);
#endif

    using deduced_group = decltype(work_contract_group(
            work_contract_group_configuration{.capacity_ = 64}));
    static_assert(std::is_same_v<deduced_group, work_contract_group<>>);

} // namespace bcpp::concurrency::compile_time_validation
