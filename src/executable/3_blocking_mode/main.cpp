// demo 3 - blocking mode: idle workers park instead of spinning

#include <library/work_contract/work_contract_group.h>

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>


int main()
{
    using namespace std::chrono_literals;

    // a blocking group parks idle workers rather than spinning; scheduling work
    // wakes them.  a non-blocking group would instead return false and spin.
    bcpp::concurrency::blocking_work_contract_group<> workContractGroup({.capacity_ = 256});

    constexpr int contractCount = 8;
    std::atomic<int> completed{0};

    // Idle workers recheck the completion count when their timed wait expires.
    std::vector<std::thread> workers;
    for (auto i = 0; i < 4; ++i)
        workers.emplace_back(
                [&]
                {
                    // Each worker resumes from its own last selection.
                    bcpp::concurrency::signal_id hint{0};
                    while (completed.load(std::memory_order_relaxed) < contractCount)
                    {
                        if (workContractGroup.execute_next_contract(hint, 50ms))
                            completed.fetch_add(1, std::memory_order_relaxed);
                    }
                });

    std::this_thread::sleep_for(50ms);
    std::cout << "4 workers parked (idle, no cpu)\n";

    std::vector<bcpp::concurrency::work_contract> contracts;
    contracts.reserve(contractCount);
    for (auto i = 0; i < contractCount; ++i)
        contracts.push_back(workContractGroup.create_contract(
                [i]
                {
                    std::cout << "  contract " << i << " ran\n";
                }));
    for (auto & contract : contracts)
        contract.schedule();

    for (auto & worker : workers)
        worker.join();
    workContractGroup.stop();
    std::cout << completed.load() << " contracts completed, workers joined\n";

    return 0;
}
