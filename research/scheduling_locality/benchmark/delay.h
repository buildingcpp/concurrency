#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>


namespace locality
{
    using clock_type = std::chrono::steady_clock;
    using time_point = clock_type::time_point;

    // Exact maximum. Round each percentile up to the next microsecond.
    // Keep the rare waits above the histogram in full, including long pauses.
    class delays
    {
    public:
        delays() : bins_(32'769) {}

        void record(clock_type::duration wait)
        {
            if (wait < clock_type::duration::zero())
                throw std::logic_error("Selection predates publication");
            auto us = std::chrono::ceil<std::chrono::microseconds>(wait).count();
            if (static_cast<std::size_t>(us) < bins_.size())
                ++bins_[us];
            else
                tail_.push_back(us);
            ++count_;
            longest_ = std::max(longest_, wait);
        }

        void merge(delays const & other)
        {
            for (std::size_t i = 0; i < bins_.size(); ++i)
                bins_[i] += other.bins_[i];
            tail_.insert(tail_.end(), other.tail_.begin(), other.tail_.end());
            count_ += other.count_;
            longest_ = std::max(longest_, other.longest_);
        }

        std::uint64_t percentile(std::uint64_t perThousand)
        {
            if (count_ == 0 || perThousand == 0 || perThousand > 1000)
                throw std::logic_error("Invalid percentile or empty sample");
            auto rank = (count_ * perThousand + 999) / 1000;
            for (std::size_t i = 0; i < bins_.size(); ++i)
            {
                if (rank <= bins_[i])
                    return i;
                rank -= bins_[i];
            }
            std::sort(tail_.begin(), tail_.end());
            return tail_.at(rank - 1);
        }

        std::uint64_t count() const { return count_; }
        auto maximum() const { return std::chrono::duration_cast<std::chrono::nanoseconds>(longest_).count(); }

    private:
        std::vector<std::uint64_t> bins_;
        std::vector<std::uint64_t> tail_;
        std::uint64_t count_{};
        clock_type::duration longest_{};
    };
}
