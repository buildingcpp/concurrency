#include "./trial.h"

#include <library/work_contract.h>
#ifdef LOCALITY_QUEUE_CONTROLS
#include <executable/signal_tree_benchmark/bench_adapter.h>
#endif

#include <charconv>
#include <span>


namespace locality
{
    using namespace bcpp::concurrency;

    template <std::size_t depth>
    void run_signals(trial const & test, workload const & graph)
    {
        using set = signal_set<depth>;
        std::vector<typename set::tree_type> trees(set::required_tree_count(capacity));
        set publisher{std::span{trees}};
        for (auto const & path : graph.cycles_)
            if (not publisher.set(signal_id{path.front()}))
                throw std::runtime_error("Duplicate seed");

        auto partition = test.policy_ == "shard";
        auto width = capacity / test.ranges_;
        auto treesPerRange = trees.size() / test.ranges_;
        std::vector<set> views;
        for (std::size_t i = 0; i < test.cpus_.size(); ++i)
        {
            auto view = std::span{trees};
            if (partition)
                view = view.subspan(i * treesPerRange, treesPerRange);
            views.emplace_back(view);
        }

        auto step = [&](std::size_t i, signal_id & hint) -> std::size_t
        {
            auto selected = views[i].select(hint);
            if (not selected.valid())
                return capacity;
            auto id = static_cast<signal_id::value_type>(selected);
            if (partition)
                id += i * width;
            if (not publisher.set(signal_id{graph.next_[id]}))
                std::terminate();
            return id;
        };
        auto drain = [&](counts & ready)
        {
            signal_id hint{0};
            for (auto id = publisher.select(hint); id.valid(); id = publisher.select(hint))
                ++ready.at(static_cast<signal_id::value_type>(id));
        };
        // A partition has local IDs starting at zero. Publication always uses global IDs.
        measure(test, graph, partition ? 0 : width, step, drain);
    }

    void run_contracts(trial const & test, workload const & graph)
    {
        using group_type = work_contract_group<512>;
        group_type group{group_type::configuration{.capacity_ = population}};
        std::vector<work_contract> contracts(population);
        // The callback reports its handle index to the calling thread.
        static thread_local std::size_t executed;
        bool draining = false;
        for (std::size_t id = 0; id < population; ++id)
        {
            auto & next = contracts[graph.next_[id]];
            contracts[id] = group.create_contract([id, &next, &draining]
            {
                executed = id;
                if (not draining)
                    next.schedule();
            });
            if (not contracts[id].is_valid())
                throw std::runtime_error("Contract allocation failed");
        }
        for (auto const & path : graph.cycles_)
            contracts[path.front()].schedule();

        auto step = [&](std::size_t, signal_id & hint)
        {
            if (not group.execute_next_contract(hint))
                return capacity;
            return executed;
        };
        auto drain = [&](counts & ready)
        {
            draining = true;
            signal_id hint{0};
            while (group.execute_next_contract(hint))
                ++ready.at(executed);
        };
        measure(test, graph, group.capacity() / test.ranges_, step, drain);
    }

#ifdef LOCALITY_QUEUE_CONTROLS
    template <algorithm backend>
    void run_queue(trial const & test, workload const & graph)
    {
        bench_adapter<backend> queue{capacity};
        for (auto const & path : graph.cycles_)
            queue.push(path.front());

        auto step = [&](std::size_t, signal_id &)
        {
            std::uint64_t unused = 0;
            auto id = queue.pop(unused);
            queue.push(graph.next_[id]);
            return static_cast<std::size_t>(id);
        };
        auto drain = [&](counts & ready)
        {
            std::uint64_t id = 0;
            auto take = [&]
            {
                if constexpr (backend == algorithm::moody_camel)
                    return queue.queue_.try_dequeue(id);
                else if constexpr (backend == algorithm::tbb)
                    return queue.queue_.try_pop(id);
                else
                    return queue.queue_.pop(id);
            };
            while (take())
                ++ready.at(id);
        };
        measure(test, graph, 0, step, drain);
    }
#endif

    void check_layouts()
    {
        workload local{"same-leaf"};
        if (local.cycles_.front() != cycle{0, 8, 16, 24, 32, 40, 48})
            throw std::runtime_error("The original control changed");
        workload cross{"cross-tree"};
        workload shuffled{"shuffled"};
        if (cross.next_ == shuffled.next_)
            throw std::runtime_error("Shuffle did not change successors");

        for (std::size_t c = 0; c < chain_count; ++c)
            if (local.cycles_[c][0] != cross.cycles_[c][0] || local.cycles_[c][0] != shuffled.cycles_[c][0])
                throw std::runtime_error("Unmatched seeds");
        for (std::size_t id = 0; id < capacity; ++id)
            if ((local.next_[id] == capacity) != (cross.next_[id] == capacity) ||
                (local.next_[id] == capacity) != (shuffled.next_[id] == capacity))
                throw std::runtime_error("Unmatched populations");

        std::cout << "layout,leaf_crossings,tree_crossings\n";
        auto print = [](std::string_view name, workload const & graph)
        {
            std::cout << name << ',' << graph.leafCrossings_ << ',' << graph.treeCrossings_ << '\n';
        };
        print("same-leaf", local);
        print("cross-tree", cross);
        print("shuffled", shuffled);
    }

    std::size_t number(std::string_view text)
    {
        std::size_t result{};
        auto end = text.data() + text.size();
        auto parsed = std::from_chars(text.data(), end, result);
        if (parsed.ec != std::errc{} || parsed.ptr != end)
            throw std::invalid_argument("Expected a nonnegative integer");
        return result;
    }
}


int main(int argc, char ** argv)
try
{
    using namespace locality;
    if (argc == 2 && std::string_view{argv[1]} == "--check")
    {
        check_layouts();
        return 0;
    }
    if (argc < 7)
        throw std::invalid_argument("Usage: scheduling_locality_benchmark BACKEND LAYOUT POLICY MS RANGES CPU [CPU ...]");

    auto ms = number(argv[4]);
    if (ms == 0 || ms > 3'600'000)
        throw std::invalid_argument("Duration must be between 1 ms and one hour");
    trial test{argv[1], argv[2], argv[3], std::chrono::milliseconds{ms}, number(argv[5]), {}};
    for (std::int32_t i = 6; i < argc; ++i)
    {
        auto cpu = number(argv[i]);
        if (std::find(test.cpus_.begin(), test.cpus_.end(), cpu) != test.cpus_.end())
            throw std::invalid_argument("Expected distinct valid CPU numbers");
        test.cpus_.push_back(cpu);
    }
    auto wc = test.backend_ == "wc";
    auto signals = test.backend_ == "st0" || test.backend_ == "st1";
    auto slots = wc ? population : capacity;
    if (test.ranges_ < test.cpus_.size() || (slots / tree_capacity_v<1>) % test.ranges_ != 0)
        throw std::invalid_argument("Use at least one range per thread and equal ranges of whole 512-ID trees");
    if (wc != (test.layout_ == "stage-first" || test.layout_ == "chain-first"))
        throw std::invalid_argument("Use stage-first or chain-first for WC only");
    if (test.policy_ == "shard")
    {
        if (not signals || test.ranges_ != test.cpus_.size())
            throw std::invalid_argument("Sharding requires one selector per ST range");
    }
    else if (test.policy_ != "follow" &&
             ((not wc && not signals) || (test.policy_ != "prefer" && test.policy_ != "scan")))
        throw std::invalid_argument("Invalid selection policy for backend");

    workload graph{test.layout_};
    std::cout << "backend,layout,policy,threads,ranges,cpus,ns,total,millions_per_second,ids,chains,"
                 "id_cv,chain_cv,thread_cv,leaf_crossings,tree_crossings,depth_crossings\n";
    if (wc)
        run_contracts(test, graph);
    else if (test.backend_ == "st0")
        run_signals<0>(test, graph);
    else if (test.backend_ == "st1")
        run_signals<1>(test, graph);
#ifdef LOCALITY_QUEUE_CONTROLS
    else if (test.backend_ == "moodycamel")
        run_queue<algorithm::moody_camel>(test, graph);
    else if (test.backend_ == "tbb")
        run_queue<algorithm::tbb>(test, graph);
    else if (test.backend_ == "boost")
        run_queue<algorithm::lockfree>(test, graph);
#endif
    else
        throw std::invalid_argument("Unknown backend or queue controls disabled");
}
catch (std::exception const & error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
