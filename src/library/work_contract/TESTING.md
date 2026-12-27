# Work Contract tests

The headers [check](validation/) ID conversions, handle ownership, callable
constraints and execution modes at compile time. The
[default build](../../../README.md#build-and-test) enables runtime tests
through `WORK_CONTRACT_BUILD_TESTS`.

| Test source | What it checks |
|---|---|
| [Introduction](../../test/introduction_example_test.cpp) | Three invocations and a separate release action |
| [API](../../test/api_test.cpp) | Hashing, capacity, exhaustion and creation failures |
| [Lifecycle](../../test/lifecycle_test.cpp) | Coalescing, release precedence, exception cleanup and nested execution |
| [Generation](../../test/generation_test.cpp) | Slot ownership during a paused release handler, stale handles after reuse and 500,000 one-shot invocations |
| [Concurrent API](../../test/concurrency_api_test.cpp) | Concurrent creation, serialized callbacks, release during execution, hints and group isolation |
| [Blocking](../../test/blocking_test.cpp) | Polling, deadlines, wakeups, stop and handle invalidation |
| [Worker stress](../../test/work_contract_test.cpp) | Self-scheduling under contention, recycling and handles that outlive groups |

Repeat the concurrency-sensitive cases from the repository root.

```sh
ctest --test-dir build --repeat until-fail:20 --output-on-failure \
    -R '^(work_contract|generation|concurrency_api|blocking)_test$'
```

## Overnight run

With both test suites enabled, CTest runs one round of the
[concurrency soak test](../../test/concurrency_soak_test.cpp). Pass a
duration in seconds to repeat complete rounds in one process. For eight hours,
run the following from the repository root after building.

```sh
build/bin/concurrency_soak_test 28800 > build/soak.log 2>&1
```

Four producers and four workers check successful publications against
selections per ID at depths 0–3. They also process 100,000 messages across
1,024 inboxes in each of two modes, polling and 50 ms timed waits.
Each round checks per-inbox order and callback exclusion, holds the last
callback open during release, then refills every slot and retries stale handles.

The test logs cumulative counts and Linux resident memory after the first
round and about once a minute. A mismatch or a round lasting over 60 seconds
fails the run. Look for a final `PASS` and a zero exit status.

### December 26–27, 2026

**PASS** in 33,924 seconds (9 h 25 min 24 s) on Linux x86-64, Intel
Core i9-13900HX, with a four-CPU quota. The Release build used GCC 15.2,
library revision `99d5a9e` and the local test source (Git blob `170fdf1d20af`).
The test printed its final `PASS` and the service journal confirmed the
duration. The transient service did not retain a separate exit status.

| Check | Result |
|---|---:|
| Complete rounds | 149,447 |
| Successful publications matched by selections per ID | 33,097,782,416 |
| Messages delivered in order per inbox, both modes combined | 29,889,400,000 |
| Slots released and reused | 306,067,456 |

All 566 samples showed consistent counts. Process resident memory rose
from 4,592 to 5,000 KiB, peaked at 5,204 KiB and measured 5,000 KiB at
every sample in the last three hours. Each round created fresh groups in
the same process. Timed retries can recover from a delayed wakeup, so this
run establishes no bound on notification latency.
