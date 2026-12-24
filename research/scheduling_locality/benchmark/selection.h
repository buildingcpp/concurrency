#pragma once

#include <library/signal_tree.h>

#include <cstddef>
#include <cstdint>
#include <string_view>


namespace locality
{
    using bcpp::concurrency::signal_id;

    // A zero width gives each disjoint view its own local origin.
    class selection
    {
    public:
        selection(std::string_view policy, std::size_t index, std::size_t width) :
            begin_(index * width),
            end_(begin_ + width),
            prefer_(policy == "prefer" || policy == "scan"),
            scan_(policy == "scan"),
            hint_(begin_),
            independent_(begin_)
        {
        }

        signal_id & next()
        {
            auto value = static_cast<std::uint64_t>(hint_);
            if (prefer_ && (value < begin_ || value >= end_))
                hint_ = signal_id{begin_};
            if (scan_ && ++attempt_ % 64 == 0)
                return independent_;
            return hint_;
        }

    private:
        std::size_t begin_;
        std::size_t end_;
        bool prefer_;
        bool scan_;
        signal_id hint_;
        signal_id independent_;
        std::uint64_t attempt_{};
    };
}
