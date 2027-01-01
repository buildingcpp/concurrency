#include "./bench_adapter.h"
#include "./benchmark_affinity.h"
#include "./throughput_benchmark.h"
#include "./service_distance_benchmark.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <string_view>
#include <thread>
#include <vector>


//==============================================================================
int main(int argc, char const ** argv)
{
    using namespace bcpp::concurrency::benchmark;
    std::vector<int> cores;
    for (int arg = 1; arg < argc; ++arg)
    {
        std::string_view text{argv[arg]};
        int cpu{};
        auto end = text.data() + text.size();
        auto parsed = std::from_chars(text.data(), end, cpu);
        if (parsed.ec != std::errc{} || parsed.ptr != end || cpu < 0 ||
                std::find(cores.begin(), cores.end(), cpu) != cores.end())
        {
            std::cerr << "Usage: signal_tree_benchmark [distinct worker CPU IDs ...]\n";
            return 1;
        }
        cores.push_back(cpu);
    }
    if (cores.empty())
        cores = get_physical_cpus(core_selection::all);
    auto numThreads = cores.empty() ? std::max(1u, std::thread::hardware_concurrency()) : cores.size();
    benchmark_affinity::print_cpus(cores);
    auto testDuration = std::chrono::seconds(1);

    // -------- throughput --------
    throughput_benchmark::benchmark<algorithm::moody_camel>(numThreads, cores, testDuration);
    throughput_benchmark::benchmark<algorithm::tbb>        (numThreads, cores, testDuration);
    throughput_benchmark::benchmark<algorithm::lockfree>   (numThreads, cores, testDuration);
    throughput_benchmark::benchmark<algorithm::signal_tree>(numThreads, cores, testDuration);


    // -------- service distance --------
    service_distance_benchmark::benchmark<algorithm::moody_camel>(numThreads, cores, testDuration);
    service_distance_benchmark::benchmark<algorithm::tbb>        (numThreads, cores, testDuration);
    service_distance_benchmark::benchmark<algorithm::lockfree>   (numThreads, cores, testDuration);
    service_distance_benchmark::benchmark<algorithm::signal_tree>(numThreads, cores, testDuration);

    return 0;
}
