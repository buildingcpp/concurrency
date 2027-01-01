#include <executable/benchmark/cpu_affinity.h>

#include <stdexcept>

namespace bcpp::concurrency::benchmark
{
    bool set_cpu_affinity(std::size_t) noexcept { return false; }

    std::vector<int> get_physical_cpus(core_selection selection)
    {
        if (selection != core_selection::all)
            throw std::runtime_error("Exact placement on the requested core kind is unavailable");
        return {};
    }
}
