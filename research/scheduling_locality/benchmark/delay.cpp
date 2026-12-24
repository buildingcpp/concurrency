#include "cycles.h"
#include "delay.h"
#include "selection.h"

#include <library/work_contract.h>

#include <atomic>
#include <barrier>
#include <charconv>
#include <iostream>
#include <sched.h>
#include <span>
#include <thread>


namespace locality
{
    using namespace bcpp::concurrency;
    using namespace std::chrono_literals;

    struct experiment
    {
        std::string_view backend_;
        std::string_view layout_;
        std::string_view policy_;
        std::string_view scenario_;
        std::vector<std::size_t> cpus_;
        bool progress_{};
    };

    // One outstanding stage per chain. The selecting thread owns this record
    // until it publishes the successor. No writes follow that publication.
    struct alignas(64) chain
    {
        time_point published_{};
        time_point first_{};
        std::uint64_t steps_{};
        std::size_t ready_{};
        bool release_{};
        bool drained_{};
    };

    struct observation
    {
        explicit observation(workload const & graph) : chains_(chain_count), owner_(capacity)
        {
            for (std::size_t i = 0; i < chain_count; ++i)
            {
                for (auto id : graph.cycles_[i])
                    owner_[id] = i;
                chains_[i].ready_ = graph.cycles_[i].front();
            }
        }

        // During warmup only keep the time of the outstanding request. The
        // final drain verifies the remaining work without creating samples.
        bool selected(std::size_t id, time_point now, std::size_t next, bool release = false)
        {
            auto & item = chains_[owner_[id]];
            if (item.ready_ != id || item.release_ != release || item.drained_)
                throw std::logic_error("Unexpected stage or duplicate service");
            if (draining_)
            {
                item.drained_ = true;
                return false;
            }
            if (local_)
            {
                if (item.first_ == time_point{})
                    item.first_ = now;
                if (item.published_ == time_point{})
                    throw std::logic_error("Warmup left an untimed seed");
                if (release)
                    return false;
                local_->record(now - item.published_);
            }
            ++item.steps_;
            item.ready_ = next;
            item.published_ = clock_type::now();
            return true;
        }

        std::vector<chain> chains_;
        std::vector<std::size_t> owner_;
        static inline thread_local delays * local_{};
        bool draining_ = false;
    };

    // Reconstruct the initial backlog after the drain. Later publications
    // never add to this count, even when a chain runs many times.
    void progress(experiment const & test, observation const & state, time_point start)
    {
        std::cout << "policy";
        for (std::size_t ms = 0; ms <= 120; ++ms)
            std::cout << ',' << ms;
        std::cout << '\n' << test.policy_;
        for (std::size_t ms = 0; ms <= 120; ++ms)
        {
            auto cutoff = start + std::chrono::milliseconds{ms};
            auto pending = std::count_if(state.chains_.begin(), state.chains_.end(), [&](chain const & item)
            {
                return item.first_ == time_point{} || item.first_ >= cutoff;
            });
            std::cout << ',' << pending;
        }
        std::cout << '\n';
    }

    void report(experiment const & test, workload const & graph, observation const & state,
                delays & measured, time_point start, time_point middle, time_point finish)
    {
        auto releases = test.backend_ == "release";
        std::size_t populationSize = 0, waiting = 0, untouched = 0, overdue = 0;
        clock_type::duration oldest{};
        delays callbacks;
        for (std::size_t i = 0; i < chain_count; ++i)
        {
            auto const & item = state.chains_[i];
            if (item.published_ == time_point{})
                throw std::runtime_error("Warmup left a seed unserved");
            if (graph.cycles_[i][item.steps_ % length] != item.ready_)
                throw std::logic_error("Wrong final stage");
            auto pending = item.first_ == time_point{};
            if (item.drained_ != (not item.release_ || pending))
                throw std::logic_error("Outstanding work disagrees with drain");
            if (item.release_ != releases)
                continue;
            ++populationSize;
            if (pending || item.first_ >= middle)
                ++waiting;
            if (pending)
                ++untouched;
            if (releases && not pending)
                callbacks.record(item.first_ - item.published_);
            else
            {
                auto age = finish - item.published_;
                oldest = std::max(oldest, age);
                if (age >= 100ms)
                    ++overdue;
            }
        }

        if (test.progress_)
        {
            progress(test, state, start);
            return;
        }
        auto & waits = releases ? callbacks : measured;
        auto ns = [](auto dt) { return std::chrono::duration_cast<std::chrono::nanoseconds>(dt).count(); };
        std::cout << "backend,layout,policy,scenario,cpus,window_ns,total_ns,completed,p50_us,p99_us,p999_us,"
                     "max_ns,initial_ready,unserved_at_window,unserved_at_end,pending_100ms,oldest_pending_ns\n"
                  << test.backend_ << ',' << test.layout_ << ',' << test.policy_ << ',' << test.scenario_ << ',';
        for (std::size_t i = 0; i < test.cpus_.size(); ++i)
            std::cout << (i ? " " : "") << test.cpus_[i];
        std::cout << ',' << ns(middle - start) << ',' << ns(finish - start) << ',' << waits.count() << ',';
        if (waits.count())
            std::cout << waits.percentile(500) << ',' << waits.percentile(990) << ','
                      << waits.percentile(999) << ',' << waits.maximum();
        else
            std::cout << ",,,";
        std::cout << ',' << populationSize << ',' << waiting << ',' << untouched << ',' << overdue << ',' << ns(oldest) << '\n';
    }

    template <typename Step, typename Prepare, typename Drain>
    void run(experiment const & test, workload const & graph, observation & state,
             std::size_t width, Step step, Prepare prepare, Drain drain)
    {
        auto n = test.cpus_.size();
        std::vector<delays> samples(n);
        std::atomic<bool> warmup{true}, done{false}, pinFailed{false};
        std::barrier gate(n + 1);
        std::vector<std::jthread> pool;
        time_point start, middle;
        for (std::size_t i = 0; i < n; ++i)
        {
            pool.emplace_back([&, i]
            {
                cpu_set_t mask;
                CPU_ZERO(&mask);
                CPU_SET(test.cpus_[i], &mask);
                if (sched_setaffinity(0, sizeof(mask), &mask) != 0)
                    pinFailed = true;
                selection search{test.policy_, i, width};
                gate.arrive_and_wait();
                while (warmup.load(std::memory_order_relaxed))
                    step(i, search.next());
                gate.arrive_and_wait();
                observation::local_ = &samples[i];
                gate.arrive_and_wait();
                if (pinFailed)
                    return;
                if (i == n - 1)
                {
                    if (test.scenario_ == "exit")
                        return;
                    if (test.scenario_ == "pause")
                    {
                        std::this_thread::sleep_until(start + 100ms);
                        middle = clock_type::now();
                    }
                }
                while (not done.load(std::memory_order_relaxed))
                    step(i, search.next());
            });
        }

        gate.arrive_and_wait();
        std::this_thread::sleep_for(50ms);
        warmup.store(false, std::memory_order_relaxed);
        gate.arrive_and_wait();
        // All threads are between calls. Every chain has one ready stage.
        prepare();
        start = clock_type::now();
        middle = start + 100ms;
        gate.arrive_and_wait();
        if (not pinFailed)
            std::this_thread::sleep_until(start + 200ms);
        done.store(true, std::memory_order_relaxed);
        for (auto & thread : pool)
            thread.join();
        auto finish = clock_type::now();
        if (pinFailed || middle >= start + 200ms)
            throw std::runtime_error("Affinity or pause failed");

        state.draining_ = true;
        drain();
        delays measured;
        for (auto const & sample : samples)
            measured.merge(sample);
        report(test, graph, state, measured, start, middle, finish);
    }

    template <std::size_t depth>
    void signals(experiment const & test, workload const & graph, observation & state)
    {
        using set = signal_set<depth>;
        std::vector<typename set::tree_type> trees(set::required_tree_count(capacity));
        set publisher{std::span{trees}};
        auto shard = test.policy_ == "shard";
        auto n = test.cpus_.size();
        auto width = shard ? capacity / n : 0;
        std::vector<set> views;
        for (std::size_t i = 0; i < n; ++i)
        {
            auto view = std::span{trees};
            if (shard)
                view = view.subspan(i * trees.size() / n, trees.size() / n);
            views.emplace_back(view);
        }
        for (auto const & path : graph.cycles_)
            if (not publisher.set(signal_id{path.front()}))
                throw std::runtime_error("Duplicate seed");

        auto step = [&](std::size_t i, signal_id & hint)
        {
            auto selected = views[i].select(hint);
            if (not selected.valid())
                return;
            auto now = clock_type::now();
            auto id = static_cast<std::size_t>(selected) + i * width;
            auto next = graph.next_[id];
            if (state.selected(id, now, next) && not publisher.set(signal_id{next}))
                throw std::logic_error("Duplicate publication");
        };
        auto drain = [&]
        {
            signal_id hint{0};
            for (auto id = publisher.select(hint); id.valid(); id = publisher.select(hint))
                state.selected(static_cast<std::size_t>(id), {}, 0);
        };
        run(test, graph, state, shard ? 0 : capacity / n, step, [] {}, drain);
    }

    void contracts(experiment const & test, workload const & graph, observation & state)
    {
        using group_type = work_contract_group<512>;
        group_type group{group_type::configuration{.capacity_ = population}};
        std::vector<work_contract> handles(population);
        for (std::size_t id = 0; id < population; ++id)
        {
            handles[id] = group.create_contract([&, id]
            {
                auto now = clock_type::now();
                auto next = graph.next_[id];
                if (state.selected(id, now, next))
                    handles[next].schedule();
            }, [&, id] { state.selected(id, clock_type::now(), 0, true); });
            if (not handles[id].is_valid())
                throw std::runtime_error("Contract allocation failed");
        }
        for (auto const & path : graph.cycles_)
            handles[path.front()].schedule();

        auto prepare = [&]
        {
            if (test.backend_ == "release")
            {
                // Request terminal release on one pending chain in every 64.
                for (std::size_t i = 0; i < chain_count; i += 64)
                {
                    auto & item = state.chains_[i];
                    item.release_ = true;
                    item.published_ = clock_type::now();
                    if (not handles[item.ready_].release())
                        throw std::logic_error("Release request rejected");
                }
            }
        };
        auto step = [&](std::size_t, signal_id & hint) { group.execute_next_contract(hint); };
        auto drain = [&]
        {
            for (auto const & item : state.chains_)
                if (item.release_ && handles[item.ready_].is_valid() != (item.first_ == time_point{}))
                    throw std::logic_error("Release callback and handle status disagree");
            signal_id hint{0};
            while (group.execute_next_contract(hint)) {}
            for (auto const & item : state.chains_)
                if (item.release_ && handles[item.ready_].is_valid())
                    throw std::logic_error("Release did not invalidate the handle");
        };
        run(test, graph, state, group.capacity() / test.cpus_.size(), step, prepare, drain);
    }
}


int main(int argc, char ** argv)
try
{
    using namespace locality;
    if (argc < 7)
        throw std::invalid_argument("Usage: scheduling_delay BACKEND LAYOUT POLICY active|pause|exit CPU CPU ... [--progress]");
    experiment test{argv[1], argv[2], argv[3], argv[4], {}};
    if (std::string_view{argv[argc - 1]} == "--progress")
    {
        if (test.backend_ != "wc" || argc < 8)
            throw std::invalid_argument("Progress requires WC and at least two CPUs");
        test.progress_ = true;
        --argc;
    }
    for (std::int32_t i = 5; i < argc; ++i)
    {
        std::string_view text{argv[i]};
        std::size_t cpu{};
        auto end = text.data() + text.size();
        auto result = std::from_chars(text.data(), end, cpu);
        if (result.ec != std::errc{} || result.ptr != end || cpu >= CPU_SETSIZE ||
            std::find(test.cpus_.begin(), test.cpus_.end(), cpu) != test.cpus_.end())
            throw std::invalid_argument("Expected distinct CPU numbers");
        test.cpus_.push_back(cpu);
    }

    auto wc = test.backend_ == "wc" || test.backend_ == "release";
    if (not wc && test.backend_ != "st0" && test.backend_ != "st1")
        throw std::invalid_argument("Unknown backend");
    if (wc != (test.layout_ == "chain-first" || test.layout_ == "stage-first"))
        throw std::invalid_argument("Select a layout for the chosen backend");
    if ((wc ? population : capacity) / 512 % test.cpus_.size() != 0)
        throw std::invalid_argument("Ranges must contain whole trees");
    if (test.policy_ != "follow" && test.policy_ != "prefer" && test.policy_ != "scan" &&
        (wc || test.policy_ != "shard"))
        throw std::invalid_argument("Unknown or unsupported policy");
    if (test.scenario_ != "active" && test.scenario_ != "pause" && test.scenario_ != "exit")
        throw std::invalid_argument("Unknown interruption");

    workload graph{test.layout_};
    observation state{graph};
    if (wc)
        contracts(test, graph, state);
    else if (test.backend_ == "st0")
        signals<0>(test, graph, state);
    else
        signals<1>(test, graph, state);
}
catch (std::exception const & error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
