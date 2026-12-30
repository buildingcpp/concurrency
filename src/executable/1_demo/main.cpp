// demo 1 - one worker polling two groups

#include <library/work_contract/work_contract_group.h>

#include <iostream>


int main()
{
    using namespace bcpp::concurrency;
    work_contract_group recurrentGroup, onDemandGroup;
    auto counter = 0ull;

    // a contract which reschedules itself from within its own work function
    auto recurrentContract = recurrentGroup.create_contract(
            [&]()
            {
                std::cout << "recurrent contract, invocation " << ++counter << "\n";
                if (counter < 3)
                    this_contract::schedule();
            },
            work_contract::initial_state::scheduled);

    // a plain contract, scheduled on demand
    auto contract = onDemandGroup.create_contract(
            [&]()
            {
                std::cout << "second contract\n";
            });
    contract.schedule();

    // This worker keeps its place in each group across polls.
    signal_id recurrentHint{0}, onDemandHint{0};
    for (;;)
    {
        auto ranRecurrent = recurrentGroup.execute_next_contract(recurrentHint);
        auto ranOnDemand = onDemandGroup.execute_next_contract(onDemandHint);
        if ((not ranRecurrent) && (not ranOnDemand))
            break;
    }

    std::cout << "contract valid = " << std::boolalpha << (bool)contract << "\n";
    contract.release();
    while (onDemandGroup.execute_next_contract(onDemandHint))
        ;
    std::cout << "contract valid after release = " << std::boolalpha << (bool)contract << "\n";

    return 0;
}
