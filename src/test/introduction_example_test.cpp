#include <library/work_contract.h>


int main()
{
    using namespace bcpp::concurrency;
    work_contract_group group;
    signal_id hint{0};
    int count = 0;

    auto heartbeat = group.create_contract([&]
    {
        if (++count < 3)
            this_contract::schedule();
        else
            this_contract::release();
    }, work_contract::initial_state::scheduled);

    for (auto expected = 1; expected <= 3; ++expected)
        if (not group.execute_next_contract(hint) || count != expected || not heartbeat.is_valid())
            return 1;

    if (not group.execute_next_contract(hint) || count != 3 || heartbeat.is_valid())
        return 1;

    return group.execute_next_contract(hint) ? 1 : 0;
}
