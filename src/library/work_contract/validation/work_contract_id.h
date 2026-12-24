#pragma once


namespace bcpp::concurrency::compile_time_validation
{
    static_assert(not work_contract_id{}.valid());
    static_assert(work_contract_id{} == work_contract_id::invalid());
    static_assert(work_contract_id{0}.valid());
    static_assert(static_cast<std::uint64_t>(work_contract_id{7}) == 7);
    static_assert(work_contract_id{signal_id{7}} == work_contract_id{7});
    static_assert(work_contract_id{7}.to_signal_id() == signal_id{7});
    static_assert(work_contract_id{0} < work_contract_id{7});

} // namespace bcpp::concurrency::compile_time_validation
