#include <library/work_contract.h>


namespace bcpp::concurrency
{

    thread_local this_contract * this_contract::tlsThisContract_ = nullptr;

} // namespace bcpp::concurrency
