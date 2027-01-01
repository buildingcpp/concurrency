#include "./test_support.h"

#include <library/signal_tree.h>

#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>


namespace
{

    using namespace std::chrono_literals;

    using signal_set_type = bcpp::concurrency::shared_signal_set<
            0, bcpp::synchronization_mode::blocking>;
    using tree_type = typename signal_set_type::tree_type;


    struct shared_storage
    {
        signal_set_type::shared_state_type blockingState_;
        std::array<tree_type, 2>            trees_;
    };


    //==========================================================================
    void child_selects_signal_from_parent()
    {
        auto * mapping = ::mmap(nullptr, sizeof(shared_storage), PROT_READ | PROT_WRITE,
                MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        test_support::require((mapping != MAP_FAILED), "shared test storage must map");

        auto * storage = std::construct_at(static_cast<shared_storage *>(mapping));
        storage->trees_[0].set(bcpp::concurrency::signal_id{3});
        signal_set_type::initialize_shared_state(storage->trees_, storage->blockingState_);

        int readyPipe[2];
        auto pipeResult = ::pipe(readyPipe);
        test_support::require((pipeResult == 0), "process readiness pipe must open");

        auto child = ::fork();
        test_support::require((child >= 0), "test process must fork");

        if (child == 0)
        {
            static_cast<void>(::close(readyPipe[0]));

            signal_set_type signals
            {
                std::span<tree_type>{storage->trees_},
                storage->blockingState_
            };
            auto hint = bcpp::concurrency::signal_id{0};
            auto preloaded = signals.select(hint);
            if (preloaded != bcpp::concurrency::signal_id{3})
                ::_exit(3);

            std::uint8_t ready = 1;
            if (::write(readyPipe[1], &ready, sizeof(ready)) != sizeof(ready))
                ::_exit(2);

            auto selected = signals.select(hint, 5s);
            auto expected = bcpp::concurrency::signal_id{tree_type::capacity + 7};
            ::_exit((selected == expected) ? 0 : 1);
        }

        static_cast<void>(::close(readyPipe[1]));

        std::uint8_t ready = 0;
        auto bytesRead = ::read(readyPipe[0], &ready, sizeof(ready));
        static_cast<void>(::close(readyPipe[0]));

        signal_set_type signals
        {
            std::span<tree_type>{storage->trees_},
            storage->blockingState_
        };

        auto signal = bcpp::concurrency::signal_id{tree_type::capacity + 7};
        auto wasSet = ((bytesRead == sizeof(ready)) && (ready == 1))
                ? signals.set(signal)
                : false;
        int childStatus = 0;
        auto waitedFor = ::waitpid(child, &childStatus, 0);

        std::destroy_at(storage);
        auto unmapResult = ::munmap(mapping, sizeof(shared_storage));

        test_support::require((bytesRead == sizeof(ready)), "child must drain the preloaded signal and report readiness");
        test_support::require((ready == 1), "child process readiness must be valid");
        test_support::require((wasSet), "parent process must publish the signal");
        test_support::require((waitedFor == child), "parent process must reap the child");
        test_support::require((WIFEXITED(childStatus)), "child process must exit normally");
        test_support::require((WEXITSTATUS(childStatus) == 0),
                "the child must receive the signal before its deadline");
        test_support::require((unmapResult == 0), "shared test storage must unmap");
    }

} // namespace


int main()
{
    return test_support::run_suite([]
    {
        test_support::run("process-shared signal delivery", child_selects_signal_from_parent);
    });
}
