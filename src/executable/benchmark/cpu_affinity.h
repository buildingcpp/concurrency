#pragma once

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace bcpp::concurrency::benchmark
{
    enum class core_selection { all, performance, efficiency };

    // Empty if exact placement is unavailable. A requested core kind must be identifiable.
    std::vector<int> get_physical_cpus(core_selection);
    bool set_cpu_affinity(std::size_t cpu) noexcept;

    inline void require_cpu_affinity(std::size_t cpu)
    {
        if (not set_cpu_affinity(cpu))
        {
            std::fprintf(stderr, "Could not pin the benchmark thread to CPU %zu\n", cpu);
            std::exit(EXIT_FAILURE);
        }
    }
}
