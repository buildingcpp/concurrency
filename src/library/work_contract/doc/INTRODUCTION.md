# Work Contract

A contract runs a persistent callable on whichever thread selects it.
Different contracts can run in parallel. Invocations of one contract
never overlap. The application supplies the worker threads, manages the
lifetime of referenced objects and synchronizes data shared across contracts.

```cpp
#include <library/work_contract.h>
#include <iostream>

int main()
{
    using namespace bcpp::concurrency;
    work_contract_group group;
    signal_id hint{0};
    int count = 0;

    auto heartbeat = group.create_contract([&]
    {
        std::cout << ++count << '\n';
        if (count < 3)
            this_contract::schedule();
        else
            this_contract::release();
    }, work_contract::initial_state::scheduled);

    while (group.execute_next_contract(hint))
    {
    }
}
```

The first three calls print 1, 2 and 3. The fourth finalizes the contract.
The fifth returns false. [Example test](../../../test/introduction_example_test.cpp)

When updating an older polling loop, drop the `!= ~0ull` comparison.
`execute_next_contract(hint)` now returns `bool`, so that comparison stays true even on an empty poll.

## Scheduling

By default, `create_contract()` installs an idle contract. Check the returned
handle before calling `schedule()`. Repeated requests for pending work coalesce.
Requests during execution produce one follow-up invocation unless release wins.

## Where FIFO belongs

Work Contract deliberately provides no FIFO ordering across `schedule()`
calls. Each call requests service for a contract. The application chooses
which streams need FIFO ordering, from a single [inbox](../../../../CONCURRENCY.md)
to a pipeline of stages.

Consider three contracts connected by two single-producer, single-consumer
(SPSC) queues.

```text
Receive ──▶ [ingress FIFO] ──▶ Process ──▶ [egress FIFO] ──▶ Send
```

`Process` is the only consumer of the ingress queue and the only producer
of the egress queue. Its [invocations never overlap](CONCURRENCY.md#why-invocations-cannot-overlap),
so both roles stay exclusive even when the next invocation runs on another
worker. Choose a queue that permits this handoff. The three stages can run
in parallel, and a worker pool can serve many such pipelines without
dedicating a thread to each stage.

Enqueue before scheduling the consumer. Suppose `Receive` pushes messages
1, 2 and 3 and calls `process.schedule()` after each push. If `Process` has
yet to run, the three requests coalesce into one pending invocation. The
ingress queue still holds all three messages in order. If `Process` handles
two per invocation, it calls `this_contract::schedule()` before returning.
The next invocation starts with message 3.

The application chooses the queue, its capacity and what to do when it
fills. This lets each stage use a bounded SPSC queue with wait-free push
and pop attempts. The guarantee covers the queue operations alone.
[Scheduling a contract](CONCURRENCY.md#when-a-publisher-pauses) can depend
on another thread completing publication.

If two independent contracts push to the same queue, it has two producers.
Give each its own queue or choose a queue that supports multiple producers.

## Execution

For [low-latency polling](../../../../README.md#polling-and-blocking), pin
each worker to its own physical core and loop on `execute_next_contract(hint)`
even after it returns false. Keep callbacks short and avoid blocking I/O.
A worker that stalls inside a callback delays the next invocation of that
contract even when other workers are free.

| Group | Call | When idle |
|---|---|---|
| `work_contract_group<>` | `execute_next_contract(hint)` | Returns false |
| `blocking_work_contract_group<>` | `execute_next_contract(hint)` | Waits for work or stop |
| Blocking | `try_execute_next_contract(hint)` | Returns false |
| Blocking | `execute_next_contract(hint, timeout)` | Waits up to the timeout. A nonpositive duration polls. |

Keep one [selection hint](../../signal_tree/doc/README.md#selection-order) of type
`signal_id` per worker per group and pass it by reference on each call.
When a worker polls two groups, give it two hints. In this example each thread
that calls `run` keeps its own place in both groups, even when one is empty.

```cpp
auto run = [&](std::stop_token stop)
{
    signal_id networkHint{0}, timerHint{0};
    while (!stop.stop_requested())
    {
        networkGroup.execute_next_contract(networkHint);
        timerGroup.execute_next_contract(timerHint);
    }
};
```

The [polling example](../../../executable/1_demo/main.cpp) drains two groups on one
thread. The [blocking example](../../../executable/3_blocking_mode/main.cpp) runs
four workers on one group.

The deprecated overloads that omit the hint use a relaxed atomic hint shared by
workers of that group. Concurrent selections can overwrite each other’s hints.

The timeout covers selection. The caller runs the selected callback to completion.

Use `blocking_work_contract_group<>` when workers share CPUs and can
trade wakeup latency for lower idle CPU use.
The signal set [wakes waiting workers before publishing](../../signal_tree/doc/README.md#wakeup-accounting).
If an outstanding publication or selection leaves no selectable work,
workers yield and retry. A descheduled participant can therefore increase
CPU use. The no-timeout overload repeats 24-hour waits. Use a timed call
to recheck application state as in the [blocking example](../../../executable/3_blocking_mode/main.cpp).

## Creation and lifetime

Use `balanced` (the default) for general use. Try `low_latency` for short,
frequently scheduled callbacks. With 512 slots, eight workers can select
from eight smaller trees with `low_latency`. The same profiles work with
`blocking_work_contract_group`.

```cpp
work_contract_group group; // balanced
work_contract_group<work_contract_profile::low_latency> lowLatencyGroup;
```

- `capacity_` sets the exact number of contract slots. With `.capacity_ = 513`,
  `capacity()` returns 513 and every contract ID is in `[0, 513)`. A zero-capacity
  group always returns an empty handle from `create_contract()`. The default is 512 slots.
  Both profiles use whole signal trees internally. Only configured slots are available.
- Creation stores copy-constructible callables in `std::function` and may
  allocate. An exhausted group returns an empty handle. With concurrent
  workers, an initially scheduled contract can finish and release before
  the creator checks the handle. Create idle, check, then schedule if
  you need to distinguish exhaustion from early completion.
- The handle is move-only. Keep it alive while producers use it. Destruction
  and overwriting a live handle request release. `release()` returns true
  only for the first release request. It returns false for a pending release
  or an empty or stale handle. The handle can remain valid while release is pending.
- Release takes precedence over pending work. Running work finishes first.
  A worker invokes the optional release handler, destroys the stored
  callables and returns the slot for reuse. Keep referenced data alive
  through cleanup.
- Inside the work function, `this_contract::schedule()`, `release()` and
  `get_id()` refer to the current invocation. IDs are local to a group
  and can be reused.

## Exceptions and shutdown

`create_contract(work, on_release, on_exception)` accepts a per-contract
exception handler taking `std::exception_ptr`. Work and release exceptions
propagate to the worker by default. Cleanup runs even if the handler throws.

Stop producers first. Drain work and requested releases, including callbacks
in flight. An empty poll alone cannot establish this. Signal the worker loops
to exit. Join polling workers before stopping the group. For idle blocking
workers, call `group.stop()` to wake them and then join. Stop invalidates
outstanding handles. It neither drains work nor runs release handlers.

[Concurrency contract](CONCURRENCY.md) · [Tests](TESTING.md)
