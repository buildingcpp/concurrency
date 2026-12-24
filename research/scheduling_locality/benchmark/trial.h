#pragma once

#include "cycles.h"
#include "selection.h"

#include <algorithm>
#include <atomic>
#include <barrier>
#include <chrono>
#include <cmath>
#include <iostream>
#include <numeric>
#include <sched.h>
#include <stdexcept>
#include <thread>


namespace locality
{
    using bcpp::concurrency::signal_id;
    using counts = std::vector<std::uint64_t>;

    struct trial
    {
        std::string_view backend_;
        std::string_view layout_;
        std::string_view policy_;
        std::chrono::milliseconds duration_;
        std::size_t ranges_;
        std::vector<std::size_t> cpus_;
    };

    inline double variation(counts const & samples)
    {
        auto mean = std::accumulate(samples.begin(), samples.end(), 0.0) / samples.size();
        if (samples.size() == 1 || mean == 0)
            return 0;
        double sum = 0;
        for (auto n : samples)
            sum += (n - mean) * (n - mean);
        return std::sqrt(sum / (samples.size() - 1)) / mean;
    }

    // After the last publication each cycle must contain exactly its next stage.
    inline void report(trial const & test, workload const & graph, std::vector<counts> const & visits,
                       counts const & ready, std::chrono::nanoseconds elapsed)
    {
        counts byThread(visits.size());
        counts byId;
        counts byChain;
        byId.reserve(population);
        byChain.reserve(chain_count);
        for (auto const & path : graph.cycles_)
        {
            std::uint64_t completed = 0;
            std::uint64_t pending = 0;
            for (auto id : path)
            {
                std::uint64_t n = 0;
                for (std::size_t i = 0; i < visits.size(); ++i)
                {
                    n += visits[i][id];
                    byThread[i] += visits[i][id];
                }
                byId.push_back(n);
                completed += n;
                pending += ready[id];
            }
            if (pending != 1 || ready[path[completed % length]] != 1)
                throw std::runtime_error("Unexpected pending stage after drain");
            byChain.push_back(completed);
        }
        if (std::accumulate(ready.begin(), ready.end(), std::uint64_t{}) != chain_count)
            throw std::runtime_error("Unexpected ready ID outside the cycles");

        auto total = std::accumulate(byThread.begin(), byThread.end(), std::uint64_t{});
        if (total == 0)
            throw std::runtime_error("No completed operations");
        auto covered = [](counts const & samples)
        {
            return std::count_if(samples.begin(), samples.end(), [](auto n) { return n != 0; });
        };
        std::cout << test.backend_ << ',' << test.layout_ << ',' << test.policy_ << ','
                  << test.cpus_.size() << ',' << test.ranges_ << ',';
        for (std::size_t i = 0; i < test.cpus_.size(); ++i)
            std::cout << (i == 0 ? "" : " ") << test.cpus_[i];
        std::cout << ',' << elapsed.count() << ',' << total << ',' << total * 1000.0 / elapsed.count()
                  << ',' << covered(byId) << ',' << covered(byChain) << ',' << variation(byId)
                  << ',' << variation(byChain) << ',' << variation(byThread) << ',';
        if (test.backend_ == "wc")
            std::cout << ",,";
        else
        {
            std::cout << graph.leafCrossings_ << ',' << graph.treeCrossings_ << ',';
            if (test.backend_ == "st0")
                std::cout << graph.leafCrossings_;
            if (test.backend_ == "st1")
                std::cout << graph.treeCrossings_;
        }
        std::cout << '\n';
    }

    template <typename Step, typename Drain>
    void measure(trial const & test, workload const & graph, std::size_t width, Step step, Drain drain)
    {
        using clock = std::chrono::steady_clock;
        auto threads = test.cpus_.size();
        std::vector<counts> visits(threads, counts(capacity));
        std::atomic<bool> done{false};
        std::atomic<bool> pinFailed{false};
        clock::time_point start;
        std::barrier gate(threads + 1, [&]() noexcept { start = clock::now(); });
        std::vector<std::jthread> pool;
        for (std::size_t i = 0; i < threads; ++i)
        {
            pool.emplace_back([&, i]
            {
                cpu_set_t mask;
                CPU_ZERO(&mask);
                CPU_SET(test.cpus_[i], &mask);
                if (sched_setaffinity(0, sizeof(mask), &mask) != 0)
                    pinFailed = true;

                selection search{test.policy_, i, width};
                auto & local = visits[i];
                gate.arrive_and_wait();
                while (not done.load(std::memory_order_relaxed))
                {
                    auto id = step(i, search.next());
                    if (id != capacity)
                        ++local[id];
                }
            });
        }
        gate.arrive_and_wait();
        if (not pinFailed)
            std::this_thread::sleep_until(start + test.duration_);
        done.store(true, std::memory_order_relaxed);
        for (auto & thread : pool)
            thread.join();
        auto elapsed = clock::now() - start;
        if (pinFailed)
            throw std::runtime_error("Could not pin every thread to its requested CPU");

        counts ready(capacity);
        drain(ready);
        report(test, graph, visits, ready, elapsed);
    }
}
