#include <executable/benchmark/cpu_affinity.h>
#include <library/system.h>

#include <sched.h>

#include <fstream>
#include <set>
#include <stdexcept>
#include <string>

namespace bcpp::concurrency::benchmark
{
    bool set_cpu_affinity(std::size_t cpu) noexcept
    {
        return cpu < CPU_SETSIZE && bcpp::system::set_cpu_affinity(cpu);
    }

    // Linux exports Intel hybrid PMU CPU lists as comma-separated IDs and ranges.
    static std::set<int> get_core_kind_cpus(core_selection selection)
    {
        auto path = (selection == core_selection::performance)
                ? "/sys/bus/event_source/devices/cpu_core/cpus"
                : "/sys/bus/event_source/devices/cpu_atom/cpus";
        std::ifstream list(path);
        std::set<int> cpus;
        int first;
        while (list >> first)
        {
            int last = first;
            if (list.peek() == '-')
            {
                list.get();
                if (not (list >> last))
                    break;
            }
            for (int cpu = first; cpu <= last; ++cpu)
                cpus.insert(cpu);
            if (list.peek() != ',')
                break;
            list.get();
        }
        return cpus;
    }

    std::vector<int> get_physical_cpus(core_selection selection)
    {
        cpu_set_t allowed;
        if (::sched_getaffinity(0, sizeof(allowed), &allowed) != 0)
        {
            if (selection == core_selection::all)
                return {};
            throw std::runtime_error("Cannot read the allowed CPU set");
        }

        std::set<std::string> physicalCores;
        std::vector<int> cpus;
        auto selected = (selection == core_selection::all) ? std::set<int>{} : get_core_kind_cpus(selection);
        for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu)
        {
            if (!CPU_ISSET(cpu, &allowed) || (selection != core_selection::all && !selected.contains(cpu)))
                continue;
            std::ifstream topology("/sys/devices/system/cpu/cpu" + std::to_string(cpu) + "/topology/thread_siblings_list");
            std::string siblings;
            if (!(topology >> siblings))
            {
                if (selection == core_selection::all)
                    return {};
                throw std::runtime_error("Cannot identify physical core for CPU " + std::to_string(cpu));
            }
            if (physicalCores.insert(siblings).second)
                cpus.push_back(cpu);
        }
        if (cpus.empty())
            throw std::runtime_error("No available CPUs of the requested core kind could be identified");
        return cpus;
    }
}
