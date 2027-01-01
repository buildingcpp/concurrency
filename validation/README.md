# Concurrency validation

[December 28–29, 2026 results and logs](results/2026-12-29/README.md) ·
[December 26–27, 2026 results for the earlier protocol](results/2026-12-27/README.md)

Targets ending in `_test` check correctness. Targets ending in `_benchmark`
measure performance. The `overnight_` prefix marks an opt-in run of a test.
Library `validation/` headers check contracts at compile time. The scripts
in this directory check recorded results and replay thread interleavings.

| Exercise | What a pass establishes for that run |
|---|---|
| [Signal and contract test](#signal-and-contract-test) | Each round accounted for signals by ID, delivered every inbox message in order and recycled every slot. |
| [Regression tests](#regression-tests) | Two specific races completed with the expected IDs, hint and contract lifetime. |
| [Forced interleavings](#forced-interleavings) | Twenty-three orderings include a suspended publisher and a second publisher that returns while the first remains suspended. |
| [Deliberate regressions](#deliberate-regressions) | The tests must detect four deliberate defects introduced in temporary copies. |

All commands start at the repository root. Use Linux with C++20 and
CMake 3.21 or newer. See the [build instructions](../README.md#build-and-test)
for the Include and System checkouts. To replay a historical run, use the revisions
identified in its report.

```sh
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DCONCURRENCY_BUILD_LOCALITY=ON
cmake --build build/release --parallel 4
ctest --test-dir build/release --no-tests=error --output-on-failure
```

## Signal and contract test

CTest runs [one round](../src/test/signal_and_contract_test.cpp) when both
test suites are enabled. Each round creates new trees, groups and threads.
For eight hours of repeated rounds in one process, run this target explicitly.

```sh
cmake --build build/release --target overnight_signal_and_contract_test
```

1. **Signal accounting.** At each depth from 0 through 3, four producers
   make 25,000 attempts each across two trees. They alternate between eight
   hot IDs and the entire range. Four workers select concurrently. After all
   threads join, the test drains the remainder and compares successful sets
   with selections **for every ID**. Duplicate sets add no work. Out-of-range
   selections and an empty round at any depth fail the test.
2. **Inbox delivery.** Four producers enqueue 100,000 messages in total
   across 1,024 inboxes, pausing briefly every 5,000 writes per producer.
   Four workers process at most eight messages per callback and reschedule
   when more remain. Each inbox checks its own sequence numbers and rejects
   simultaneous callbacks. The test runs once with polling and once with
   50 ms timed waits.
3. **Release and reuse.** The callback that processes the last message
   waits while the test requests release of all contracts. The test checks
   one release per inbox without callback overlap, joins workers, verifies
   empty queues and refills all slots. Old handles must neither schedule nor
   release the replacements. Destroying the replacements must produce exactly
   1,024 terminal actions in each mode.

A round that takes over 60 seconds fails. The test checks elapsed time between
rounds. To choose a different duration, pass the number of seconds directly
to the executable. The recorded run used 33,924 seconds.

```sh
build/release/bin/signal_and_contract_test 33924 > build/concurrency.log 2>&1 &&
    python3 validation/check_concurrency_log.py build/concurrency.log
```

The [log checker](check_concurrency_log.py) checks the final `PASS`, progress, bounds on
successful sets and per-round totals.
The executable checks the individual IDs and messages. The log retains
cumulative counters only.

## Regression tests

- [Publication during reservation](../src/test/signal_tree/blocking_signal_set_test.cpp)
  pauses a selector after it claims the last root count. Another selector
  initially misses. The test rejects a duplicate of 128, publishes 0 and 64,
  then takes 128. The paused selector must retry with the new counters, take
  0 and leave hint 64. The next selection must take 64 and drain the tree.
- [Generation and reuse](../src/test/generation_test.cpp) fills all slots.
  A contract reschedules itself and requests release. Release takes precedence.
  While its release handler is paused, another schedule must leave no work
  for the replacement and allocation must fail. After the handler returns,
  a new contract must occupy the slot and ignore requests from the old handle.

```sh
ctest --test-dir build/release --no-tests=error --output-on-failure -j2 \
    --repeat until-fail:100 -R '^(generation|blocking_signal_set)_test$'
```

## Forced interleavings

These tests deliberately pause threads to check which operations can
proceed and what must happen when a thread resumes. They do not measure
how often such pauses occur on [dedicated cores](../README.md#polling-and-blocking)
or how long they last.

[The driver](interleavings.cpp) uses [pause points](pauses.patch) in a
temporary copy. A designated thread pauses while the test runs a competing operation. The [runner](run_interleavings.py)
builds and runs 100 rounds of all 23 schedules in each of three builds
(optimized, ASan/UBSan and TSan). The regular library and CTest binaries
contain none of these pauses.

| Cases | Where the thread stops | Required outcome |
|---|---|---|
| 1–3 | After the last root reservation and after a second publisher writes a leaf bit, at depths 1, 2 and 3 | A competing poll misses. The reservation takes the partially published 0. Completing publication makes the original 1 selectable exactly once. |
| 4 | An old `schedule()` has read the slot state | Reuse the slot with the same idle flags. The old request leaves the replacement idle. |
| 5 | An old `release()` has read the slot state | Reuse the slot with the same scheduled flags. The old release returns false and the replacement runs once. |
| 6 | A worker has selected a signal but has yet to increment the contract state | Release suppresses work and runs one release handler. A second worker finds no duplicate. |
| 7 | A worker has cleared the execute flag with a follow-up pending | Release supersedes the pending work. The worker publishes one terminal action when resumed. |
| 8 | A worker has cleared the execute flag with no follow-up pending | A new schedule runs immediately on another thread. Resuming the first worker leaves no extra signal. |
| 9–12, 13–16, 17–20 | Publisher A has updated the root at depth 0, 1 or 2 | In each group, test A's publication and then a second publisher's publication, each with a private condition variable and a shared futex. The waiter must take the expected ID before A resumes. |
| 21 | A producer has read `E` after losing its first schedule CAS. The worker finishes before the next CAS. | The producer finds the slot idle, publishes it, and the callback runs exactly once more. |
| 22 | Same pause as case 21, but the callback requests release and its slot is recycled before the producer resumes. | The replacement stays idle. |
| 23 | An external `release()` has read the slot. The callback requests its own release before the external CAS. | The external call returns false while the generation is still valid. The worker runs one release handler. |

The blocking cases alternate the target ID between the first and last of
four physical trees. A pauses immediately after `tree.set()` in both cases.

- **First publication.** A selector registers on an empty set. A publishes
  the target ID and pauses. The selector must take A's ID.
- **Second publication.** A publishes ID 0 and pauses. Another consumer
  takes ID 0. A selector registers on the now empty set. B publishes the
  target ID and returns. The selector must take B's ID. This reproduces
  the [ordering documented in v0.1.0](https://github.com/buildingcpp/concurrency/blob/v0.1.0/src/library/signal_tree/doc/README.md#wakeup-accounting).

The test gives the selector three seconds to report success, then resumes
A and checks for the exact ID and an empty set. The selector's own 15-second
deadline cannot supply a successful retry in that window. The three seconds
are a test timeout, not a bound on wakeup latency. Both wait mechanisms run
in threads in one process. The [fork test](../src/test/signal_tree/process_shared_signal_set_test.cpp)
checks parent-to-child signal delivery. The System futex test checks a single wake
reaches two children through a different mapping of the same addressable storage.

Use Python 3, GNU patch and a compiler with both sanitizer runtimes. Configuring
the project populates both pinned dependencies under `build/_deps`. For a different
build directory, pass its `_deps/include-src` and `--system <build-dir>/_deps/system-src`
to the runner. The runner also exercises the four controls below.
The Clang Release job in [CI](../.github/workflows/ci.yml) runs this command.

```sh
cmake -S . -B build
ASAN_OPTIONS=detect_leaks=0 python3 validation/run_interleavings.py
```

## Deliberate regressions

The [delayed wake control](delayed_wake.patch) moves the signal count
increment and notification after the publication pause in the instrumented
copy. The waiter must miss the test window and receive the ID when the
publisher resumes. This isolates the ordering change without reconstructing
the previous release.

The runner applies [three changes](mutations.patch) to a second copy. One
makes a failed selection change the live selector's hint state. Another
offers a slot for reuse before the release handler returns. The patch limits
the generation executable to the affected test so unrelated stress tests
never run against the broken slot lifecycle. The third makes the kernel wake
process-private. Both children waiting on a second mapping must then miss the
broadcast, and the wake-all test must fail.

**Expect four failure messages in this section of the output.** Each altered
executable must exit with status 1 and report its specific failed check.
An unexpected pass, a crash, a timeout or a different failure makes the
runner fail.

## Sanitizer builds

These commands reproduce the regular CTest configurations used for the
[recorded runs](results/2026-12-29/README.md). The sanitizer builds leave
the optional scheduling locality experiments off. As in [CI](../.github/workflows/ci.yml),
the TSan run excludes the process-sharing test that calls `fork()`.

```sh
cmake -S . -B build/asan-ubsan -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="-O1 -g -DNDEBUG -fno-omit-frame-pointer -fsanitize=address,undefined"
cmake --build build/asan-ubsan --parallel 4
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 \
    ctest --test-dir build/asan-ubsan --no-tests=error --output-on-failure

cmake -S . -B build/tsan -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="-O1 -g -DNDEBUG -fno-omit-frame-pointer -fsanitize=thread"
cmake --build build/tsan --parallel 4
TSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/tsan --no-tests=error \
    --output-on-failure -E '^process_shared_signal_set_test$'
```
