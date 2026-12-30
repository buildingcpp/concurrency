#include <library/concurrency.h>

#include <array>
#include <atomic>
#include <barrier>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <future>
#include <iostream>
#include <latch>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>


namespace
{
    using namespace bcpp::concurrency;
    using namespace std::chrono_literals;
    using clock_type = std::chrono::steady_clock;

    constexpr unsigned producerCount = 4;
    constexpr unsigned workerCount = 4;
    constexpr unsigned itemsPerProducer = 25'000;
    constexpr unsigned inboxCount = 1'024;

    unsigned roundNumber{};
    std::atomic<const char *> phase{"starting"};


    [[noreturn]] void fail(std::string_view reason, std::optional<std::size_t> id = {})
    {
        std::cerr << "FAIL round=" << roundNumber << " phase=" << phase.load();
        if (id)
            std::cerr << " id=" << *id;
        std::cerr << " " << reason << std::endl;
        std::_Exit(EXIT_FAILURE);
    }


    // A duplicate set adds no work. Compare successful sets and selections
    // per ID only after all publishers and in-flight reservations finish.
    template <std::size_t depth>
    std::uint64_t mixed_signals()
    {
        constexpr auto capacity = 2 * signal_set<depth>::tree_type::capacity;
        signal_set<depth> signals{capacity};
        std::vector<std::atomic<unsigned>> published(capacity);
        std::vector<std::atomic<unsigned>> selected(capacity);
        std::barrier start{producerCount + workerCount};
        std::array<std::jthread, workerCount> workers;
        std::array<std::jthread, producerCount> producers;

        auto consume = [&](signal_id & hint)
        {
            auto signal = signals.select(hint);
            if (not signal.valid())
                return false;
            auto id = static_cast<std::uint64_t>(signal);
            if (id >= capacity)
                fail("out-of-range selection", id);
            selected[id].fetch_add(1, std::memory_order_relaxed);
            return true;
        };

        for (auto & worker : workers)
            worker = std::jthread([&](std::stop_token stop)
            {
                signal_id hint{};
                start.arrive_and_wait();
                while (not stop.stop_requested())
                    consume(hint);
            });

        for (unsigned p = 0; p < producerCount; ++p)
            producers[p] = std::jthread([&, p]
            {
                std::mt19937 random(roundNumber * producerCount + p);
                start.arrive_and_wait();
                for (unsigned i = 0; i < itemsPerProducer; ++i)
                {
                    auto id = random() % (i % 2 ? 8 : capacity);
                    if (signals.set(signal_id{id}))
                        published[id].fetch_add(1, std::memory_order_relaxed);
                }
            });

        for (auto & producer : producers)
            producer.join();
        for (auto & worker : workers)
            worker.request_stop();
        for (auto & worker : workers)
            worker.join();

        signal_id hint{};
        while (consume(hint))
        {
        }

        std::uint64_t total{};
        for (std::size_t id = 0; id < capacity; ++id)
        {
            if (published[id].load() != selected[id].load())
                fail("publication and selection counts differ", id);
            total += selected[id].load();
        }
        if (total == 0)
            fail("no successful publications");
        return total;
    }


    struct inbox
    {
        std::mutex mutex_;
        std::deque<unsigned> messages_;
        unsigned sent_{};
        unsigned received_{};
        std::atomic_flag active_;
        std::atomic_flag released_;
    };


    template <typename Group>
    void exercise_inboxes()
    {
        std::vector<inbox> inboxes(inboxCount);
        Group group({.capacity_ = inboxCount});
        std::atomic<unsigned> remaining{itemsPerProducer * producerCount};
        std::latch delivered{1};
        std::latch resume{1};
        std::latch released{inboxCount};
        std::vector<work_contract> handles;
        handles.reserve(inboxCount);

        for (unsigned id = 0; id < inboxCount; ++id)
        {
            auto & box = inboxes[id];
            handles.push_back(group.create_contract(
                [&, id]
                {
                    if (box.active_.test_and_set())
                        fail("overlapping callbacks", id);
                    bool more;
                    unsigned batch{};
                    {
                        std::lock_guard lock(box.mutex_);
                        while (batch < 8 && not box.messages_.empty())
                        {
                            if (box.messages_.front() != box.received_++)
                                fail("out-of-order message", id);
                            box.messages_.pop_front();
                            ++batch;
                        }
                        more = not box.messages_.empty();
                    }
                    if (more)
                        this_contract::schedule();
                    // Keep the last callback active until its release is requested.
                    if (batch != 0 && remaining.fetch_sub(batch) == batch)
                    {
                        delivered.count_down();
                        resume.wait();
                    }
                    box.active_.clear();
                },
                [&, id]
                {
                    if (box.active_.test() || box.released_.test_and_set())
                        fail("overlapping or duplicate release", id);
                    released.count_down();
                }));
            if (not handles.back().is_valid())
                fail("creation failed", id);
        }

        std::array<std::jthread, workerCount> workers;
        for (auto & worker : workers)
            worker = std::jthread([&](std::stop_token stop)
            {
                signal_id hint{};
                while (not stop.stop_requested())
                {
                    if constexpr (Group::blocking)
                        group.execute_next_contract(hint, 50ms);
                    else
                        group.execute_next_contract(hint);
                }
            });

        std::array<std::jthread, producerCount> producers;
        for (unsigned p = 0; p < producerCount; ++p)
            producers[p] = std::jthread([&, p]
            {
                std::mt19937 random(roundNumber * producerCount + p);
                for (unsigned i = 0; i < itemsPerProducer; ++i)
                {
                    if (i % 5'000 == 0)
                        std::this_thread::sleep_for(1ms);
                    auto id = random() % (i % 2 ? 8 : inboxCount);
                    auto & box = inboxes[id];
                    {
                        std::lock_guard lock(box.mutex_);
                        box.messages_.push_back(box.sent_++);
                    }
                    handles[id].schedule();
                }
            });

        for (auto & producer : producers)
            producer.join();
        phase = Group::blocking ? "blocking-drain" : "polling-drain";
        delivered.wait();
        phase = Group::blocking ? "blocking-release" : "polling-release";
        for (unsigned id = 0; id < inboxCount; ++id)
            if (not handles[id].release())
                fail("release rejected", id);
        resume.count_down();
        released.wait();
        for (auto & worker : workers)
            worker.request_stop();
        for (auto & worker : workers)
            worker.join();

        // Fill every slot again before replaying stale handles.
        std::vector<work_contract> replacements;
        replacements.reserve(inboxCount);
        for (unsigned id = 0; id < inboxCount; ++id)
        {
            auto & box = inboxes[id];
            if (box.sent_ != box.received_ || not box.messages_.empty() || handles[id].is_valid())
                fail("incomplete drain", id);
            replacements.push_back(group.create_contract([id] { fail("stale schedule", id); }));
            if (not replacements.back().is_valid())
                fail("slot unavailable after release", id);
        }

        signal_id hint{0};
        auto poll = [&]
        {
            if constexpr (Group::blocking)
                return group.try_execute_next_contract(hint);
            else
                return group.execute_next_contract(hint);
        };
        for (unsigned id = 0; id < inboxCount; ++id)
        {
            handles[id].schedule();
            if (handles[id].release())
                fail("stale release", id);
        }
        if (poll())
            fail("unexpected pending work");
        replacements.clear();
        for (unsigned i = 0; i < inboxCount; ++i)
            if (not poll())
                fail("missing terminal release", i);
        if (poll())
            fail("extra terminal release");
        group.stop();
    }


    std::uint64_t run_round()
    {
        phase = "signals-0";
        auto selected = mixed_signals<0>();
        phase = "signals-1";
        selected += mixed_signals<1>();
        phase = "signals-2";
        selected += mixed_signals<2>();
        phase = "signals-3";
        selected += mixed_signals<3>();
        phase = "polling";
        exercise_inboxes<work_contract_group<>>();
        phase = "blocking";
        exercise_inboxes<blocking_work_contract_group<>>();
        return selected;
    }


    void report(std::string_view status, clock_type::duration elapsed, std::uint64_t selected)
    {
        auto rounds = static_cast<std::uint64_t>(roundNumber);
        std::cout << status << " seconds=" << std::chrono::duration_cast<std::chrono::seconds>(elapsed).count()
                  << " rounds=" << rounds << " selected=" << selected
                  << " delivered=" << rounds * 2 * producerCount * itemsPerProducer
                  << " slots_reused=" << rounds * 2 * inboxCount;

        std::ifstream stats("/proc/self/status");
        std::string line;
        while (std::getline(stats, line))
            if (line.starts_with("VmRSS:") || line.starts_with("VmHWM:"))
                std::cout << ' ' << line;
        std::cout << std::endl;
    }
}


int main(int argc, char ** argv)
{
    unsigned seconds{};
    if (argc != 1)
    {
        std::string_view argument(argv[1]);
        auto end = argument.data() + argument.size();
        auto parsed = std::from_chars(argument.data(), end, seconds);
        if (argc != 2 || parsed.ec != std::errc{} || parsed.ptr != end || seconds == 0)
        {
            std::cerr << "Usage: concurrency_soak_test [positive-seconds]\n";
            return EXIT_FAILURE;
        }
    }

    std::uint64_t selected{};
    auto start = clock_type::now();
    auto nextReport = start + 1min;
    std::cout << "START requested_seconds=" << seconds << std::endl;
    for (;;)
    {
        ++roundNumber;
        auto round = std::async(std::launch::async, run_round);
        if (round.wait_for(60s) == std::future_status::timeout)
            fail("round exceeded 60 seconds");
        selected += round.get();

        auto now = clock_type::now();
        if (now - start >= std::chrono::seconds{seconds})
        {
            report("PASS", now - start, selected);
            return EXIT_SUCCESS;
        }
        if (roundNumber == 1 || now >= nextReport)
        {
            report("PROGRESS", now - start, selected);
            nextReport = now + 1min;
        }
    }
}
