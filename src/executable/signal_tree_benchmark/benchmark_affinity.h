#pragma once

#include <executable/benchmark/cpu_affinity.h>

#include <iostream>
#include <span>

namespace benchmark_affinity
{
    inline void print_cpus(std::span<int const> cpus)
    {
        std::cout << "Benchmark Environment\n";
        if (cpus.empty())
            std::cout << "cpus: not pinned";
        else
        {
            std::cout << "pin workers to CPUs:";
            for (auto cpu : cpus)
                std::cout << ' ' << cpu;
        }
        std::cout << '\n';
    }
}
