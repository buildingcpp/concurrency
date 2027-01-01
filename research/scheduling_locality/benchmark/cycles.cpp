#include "./cycles.h"

#include <library/signal_tree/densest_child_selector.h>

#include <algorithm>
#include <random>
#include <stdexcept>


namespace locality
{
    using namespace bcpp::concurrency;

    // Reproduce the original placement once, independently of the selection depth.
    static std::vector<std::size_t> place_signals()
    {
        signal_tree<signal_tree_traits<5, signal_tree_wrap_policy::wrap>> available;
        for (std::size_t id = 0; id < capacity; ++id)
            available.set(signal_id{id});

        std::vector<std::size_t> ids(population);
        for (auto & id : ids)
        {
            signal_id hint{0};
            auto selected = available.select<densest_child_selector>(hint).signal_;
            if (not selected.valid())
                throw std::runtime_error("Densest placement ran out of IDs");
            id = static_cast<signal_id::value_type>(selected);
        }
        return ids;
    }

    static bool different_tree(std::size_t a, std::size_t b)
    {
        return a / tree_capacity_v<1> != b / tree_capacity_v<1>;
    }

    // Swap within a stage, preserving both neighbours and leaving the seeds alone.
    static void shuffle_destinations(std::vector<cycle> & cycles)
    {
        std::mt19937 generator{97131};
        for (std::size_t step = 1; step < length; ++step)
        {
            auto fits = [step](cycle const & path, std::size_t id)
            {
                return different_tree(id, path[step - 1]) && different_tree(id, path[(step + 1) % length]);
            };
            for (auto i = cycles.size() - 1; i > 0; --i)
            {
                std::uniform_int_distribution<std::size_t> pick(0, i);
                auto & a = cycles[i];
                for (std::size_t attempt = 0; attempt < 64; ++attempt)
                {
                    auto & b = cycles[pick(generator)];
                    if (fits(a, b[step]) && fits(b, a[step]))
                    {
                        std::swap(a[step], b[step]);
                        break;
                    }
                }
            }
        }
    }

    workload::workload(std::string_view layout) : cycles_(chain_count), next_(capacity, capacity)
    {
        auto contracts = layout == "chain-first" || layout == "stage-first";
        auto local = layout == "same-leaf";
        if (not contracts && not local && layout != "cross-tree" && layout != "shuffled")
            throw std::invalid_argument("Unknown cycle layout");

        // WC assigns its own physical IDs. These indices identify callback handles only.
        auto ids = contracts ? std::vector<std::size_t>{} : place_signals();
        for (std::size_t c = 0; c < chain_count; ++c)
        {
            for (std::size_t step = 0; step < length; ++step)
            {
                if (contracts)
                {
                    cycles_[c][step] = layout == "chain-first" ? c * length + step : c + step * chain_count;
                    continue;
                }
                auto column = local ? c : (c + step) % chain_count;
                auto row = (column + step) % length;
                cycles_[c][step] = ids[column + row * chain_count];
            }
        }
        if (layout == "shuffled")
            shuffle_destinations(cycles_);

        for (std::size_t c = 0; c < chain_count; ++c)
        {
            auto const & path = cycles_[c];
            if (not contracts && path.front() != ids[c + (c % length) * chain_count])
                throw std::runtime_error("Initial population changed");
            for (std::size_t step = 0; step < length; ++step)
            {
                auto id = path[step];
                auto successor = path[(step + 1) % length];
                if (id >= capacity || successor >= capacity || next_[id] != capacity)
                    throw std::runtime_error("Invalid or repeated ID in cycle");
                next_[id] = successor;
                if (contracts)
                    continue;
                if (id / tree_capacity_v<0> != successor / tree_capacity_v<0>)
                    ++leafCrossings_;
                if (different_tree(id, successor))
                    ++treeCrossings_;
            }
        }
        if (contracts)
            return;
        for (auto id : ids)
            if (next_[id] == capacity)
                throw std::runtime_error("Missing placed ID");
        if (local ? leafCrossings_ != 0 : treeCrossings_ != population)
            throw std::runtime_error("Physical crossings disagree with the requested layout");
    }
}
