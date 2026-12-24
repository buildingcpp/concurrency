#pragma once


namespace bcpp::concurrency::compile_time_validation
{
    static_assert(not signal_id{}.valid());
    static_assert(signal_id{} == signal_id::invalid());
    static_assert(signal_id{0}.valid());
    static_assert(signal_id{0} < signal_id{1});

} // namespace bcpp::concurrency::compile_time_validation
