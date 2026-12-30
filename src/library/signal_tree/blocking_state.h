#pragma once

#include "./process_sharing.h"

#ifdef __linux__
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#include <atomic>
#include <bit>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <climits>
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <mutex>
#include <thread>
#include <vector>


namespace bcpp::concurrency::detail
{

    template <process_sharing sharing>
    class blocking_state;


    // Increment before tree.set(). Decrement on a duplicate or a successful
    // selection. A successful publisher has no work left after tree.set().
    class alignas(64) outstanding_signals
    {
    public:

        template <typename Wake>
        void increment(Wake wake) noexcept
        {
            if ((state_.fetch_add(1, std::memory_order_acq_rel) & waiting) == 0)
                return;

            // Keep the flag set through the wake. A second publisher can then
            // wake sleepers even if the first is suspended before notifying.
            // The positive count prevents new waiters from registering.
            wake();
            state_.fetch_and(~(waiting | waking), std::memory_order_release);
        }

        void decrement() noexcept
        {
            state_.fetch_sub(1, std::memory_order_release);
        }

        bool try_register_waiter() noexcept
        {
            auto expected = std::uint64_t{0};
            return state_.compare_exchange_strong(expected, waiting, std::memory_order_acq_rel)
                    || (expected == waiting);
        }

        void initialize(std::uint64_t signals) noexcept
        {
            state_.store(signals, std::memory_order_relaxed);
        }

    private:

        friend class blocking_state<process_sharing::process_shared>;

        static constexpr std::uint64_t waiting = 1ull << 63;
        static constexpr std::uint64_t waking  = 1ull << 62;
        static constexpr std::uint64_t stopped = 1ull << 61;
        std::atomic<std::uint64_t> state_{0};
    };


    struct alignas(64) process_shared_blocking_state
    {
        static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
        static_assert(sizeof(std::atomic<std::uint64_t>) == sizeof(std::uint64_t));

        outstanding_signals signals_;
    };


    template <>
    class blocking_state<process_sharing::process_private>
    {
    public:

        explicit blocking_state(std::size_t treeCount) :
            shards_(treeCount)
        {
        }

        void initialize_signal_count(std::size_t treeId, std::uint64_t signals) noexcept
        {
            shards_[treeId].initialize(signals);
        }

        void increment_signal_count(std::size_t treeId) noexcept
        {
            shards_[treeId].increment([this]
            {
                std::lock_guard lock(mutex_);
                conditionVariable_.notify_all();
            });
        }

        void decrement_signal_count(std::size_t treeId) noexcept {shards_[treeId].decrement();}

        template <typename Clock, typename Duration>
        bool wait_until(std::chrono::time_point<Clock, Duration> deadline)
        {
            std::unique_lock lock(mutex_);
            if (stopped_)
                return false;

            if (not try_register_waiter())
            {
                lock.unlock();
                std::this_thread::yield();
                return true;
            }

            // Every wake, including a spurious one, returns to the tree scan.
            // A new sleep must register again even if another selector won.
            return conditionVariable_.wait_until(lock, deadline) != std::cv_status::timeout
                    && not stopped_;
        }

        void stop() noexcept
        {
            {
                std::lock_guard lock(mutex_);
                stopped_ = true;
            }
            conditionVariable_.notify_all();
        }

    private:

        bool try_register_waiter() noexcept
        {
            // A publisher on an already registered tree must take mutex_ to wake us.
            for (auto & shard : shards_)
                if (not shard.try_register_waiter())
                    return false;
            return true;
        }

        std::vector<outstanding_signals> shards_;
        std::mutex                       mutex_;
        std::condition_variable          conditionVariable_;
        bool                             stopped_{false};
    };


#ifdef __linux__
    template <>
    class blocking_state<process_sharing::process_shared>
    {
    public:

        explicit blocking_state(process_shared_blocking_state & state) noexcept :
            signals_(&state.signals_)
        {
        }

        // All trees in a process-shared set use the same shared counter.
        void increment_signal_count(std::size_t) noexcept
        {
            signals_->increment([this]
            {
                // Invalidate the kernel wait value before waking. Keep the
                // notification obligation visible to other publishers.
                signals_->state_.fetch_or(outstanding_signals::waking, std::memory_order_release);
                wake();
            });
        }

        void decrement_signal_count(std::size_t) noexcept {signals_->decrement();}

        template <typename Clock, typename Duration>
        bool wait_until(std::chrono::time_point<Clock, Duration> deadline)
        {
            if (stopped())
                return false;

            if (not signals_->try_register_waiter())
            {
                std::this_thread::yield();
                return true;
            }

            auto now = Clock::now();
            if (now >= deadline)
                return false;

            auto remaining = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - now);
            auto seconds = std::chrono::duration_cast<std::chrono::seconds>(remaining);
            auto nanoseconds = remaining - seconds;
            ::timespec timeout
            {
                static_cast<::time_t>(seconds.count()),
                static_cast<long>(nanoseconds.count())
            };
            constexpr auto expectedWaitState = static_cast<std::uint32_t>(outstanding_signals::waiting >> 32);
            auto result = ::syscall(SYS_futex, futex_address(), FUTEX_WAIT, expectedWaitState,
                    &timeout, nullptr, 0);
            if ((result == -1) && (errno == ETIMEDOUT))
                return false;
            return not stopped();
        }

        void stop() noexcept
        {
            signals_->state_.fetch_or(outstanding_signals::stopped, std::memory_order_release);
            wake();
        }

    private:

        bool stopped() const noexcept
        {
            return (signals_->state_.load(std::memory_order_acquire) & outstanding_signals::stopped) != 0;
        }

        // Linux compares a 32-bit word. Use the half containing the flags.
        // All C++ access to the word remains through the full 64-bit atomic.
        void * futex_address() noexcept
        {
            constexpr auto offset = (std::endian::native == std::endian::little) ? sizeof(std::uint32_t) : 0;
            return reinterpret_cast<std::byte *>(&signals_->state_) + offset;
        }

        void wake() noexcept
        {
            static_cast<void>(::syscall(SYS_futex, futex_address(), FUTEX_WAKE, INT_MAX, nullptr, nullptr, 0));
        }

        outstanding_signals * signals_;
    };
#endif

} // namespace bcpp::concurrency::detail
