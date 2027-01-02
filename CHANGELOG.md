# Changelog

## 0.3.0

Signal Tree and Work Contract now support **Linux and macOS 14.4+**.
On both platforms, processes can share a Signal Set and block until
another process publishes a signal.
[CMake](README.md#use-with-cmake) fetches pinned revisions of Include
and System and links the full System library through `bcpp::signal_tree`.

Work Contract adds [`balanced` and `low_latency` profiles](src/library/work_contract/doc/INTRODUCTION.md#creation-and-lifetime).
Contract creation rotates the first tree it searches for a free slot.
Under contention, [`schedule()`](src/library/work_contract/doc/CONCURRENCY.md#state-transitions)
uses at most three compare-and-exchange attempts to update the slot.

### Upgrading from 0.2.0

- Rebuild all consumers together. Remove `BCPP_CONCURRENCY_POLLING_ONLY`.
  Polling and blocking now use the same headers and platform requirements.
- Replace `bcpp::concurrency::process_sharing` with `bcpp::interprocess_mode`
  from `<include/interprocess_mode.h>`. The enumerators remain `process_private`
  and `process_shared`.
- Use `signal_tree_wrap_policy::no_wrap` only with depth-zero trees.
  Multilevel trees now reject it at compile time.
- Keep one [`signal_id` per worker per group](src/library/work_contract/doc/INTRODUCTION.md#execution)
  and pass it by reference. Execution overloads without a hint are deprecated.
- Work Contract groups now admit exactly the configured number of live
  contracts. Request any extra slots previously supplied by rounding up
  to a whole tree. Zero capacity admits no contracts.
- `work_contract::release()` returns true only for the first release request.
  A second request returns false even while the first is pending.

### Validation

The [eight-hour Linux x86-64 run](validation/results/2027-01-02/README.md)
passed 142,910 rounds. Linux and macOS ARM64 both passed the process-shared
blocking tests. All 6,900 forced interleavings passed across optimized,
ASan/UBSan and TSan builds. The tests detected all four deliberate regressions.

## 0.2.0

A blocking selector can take a published signal even if the publisher
stops running immediately after updating the root. Blocking signal sets
now [wake registered selectors before publication](src/library/signal_tree/doc/README.md#wakeup-accounting).
Polling skips the wakeup accounting.

### Upgrading from 0.1.0

- Rebuild all participants together. For process-shared blocking sets,
  construct a new shared blocking state.
  For preloaded trees, call [`initialize_shared_state`](src/library/signal_tree/doc/README.md#initializing-shared-blocking-state)
  once with exclusive access to consistent, inactive trees. It rebuilds the
  blocking count and clears the flags. It cannot repair interrupted tree updates.
- Private blocking sets allocate one counter per physical tree. The constructor
  taking a span of trees can now throw on allocation failure.
- The blocking set's `non_empty_tree_count()` diagnostic has been removed.
- Polling-only translation units can define `BCPP_CONCURRENCY_POLLING_ONLY`
  before including the library to omit the blocking implementation.

### Progress and validation

A pending operation can keep idle selectors yielding until it completes.
Wakeup latency still depends on the operating system. For low latency,
use [polling on dedicated cores](README.md#polling-and-blocking).

The [validation report](validation/results/2026-12-29/README.md) covers the
new protocol on Linux. Selectors took the expected ID before the paused
publisher resumed in all 3,600 trials across private condition variables
and shared futexes. Half the trials replayed the case where a second publisher
returns while the first remains suspended. The x86-64 overnight run
passed 142,635 rounds in 9 h 25 min 24 s. Native ARM64 CI passed all
14 tests and ran the separate CMake consumer.

## 0.1.0

First source release of Building C++ Concurrency for Linux and C++20.

### Libraries

- [Signal Tree](src/library/signal_tree/doc/README.md) tracks readiness by ID.
  Repeated publications of a pending ID coalesce. Signal sets support polling,
  timed waits and process-shared storage.
- [Work Contract](src/library/work_contract/doc/INTRODUCTION.md) serializes
  callbacks per contract on application-owned threads. It supports cooperative
  rescheduling, terminal release and generation checks for recycled slots.
- [CMake integration](README.md#use-with-cmake) exposes `bcpp::signal_tree`,
  `bcpp::work_contract` and `bcpp::concurrency`. Pin a version and rebuild
  consumers when upgrading. API and ABI stability are not guaranteed during 0.x.

### Validation

The [recorded runs](validation/results/2026-12-27/README.md) cover Linux
x86-64 and ARM64. The x86-64 overnight test completed 149,447 rounds in
9 h 25 min 24 s. Native ARM64 CI passed all 14 tests and ran a separate
CMake consumer. The [validation guide](validation/README.md) explains how
to replay the forced interleavings and verify the logs.

### Operating limits

- A [missed poll](src/library/signal_tree/doc/README.md#publication-and-reservation)
  does not establish that all work has finished. For low latency, use polling.
- Blocking mode reduces idle CPU use. A paused publisher can
  [delay another publisher's wakeup](https://github.com/buildingcpp/concurrency/blob/v0.1.0/src/library/signal_tree/doc/README.md#wakeup-accounting).
  Use timed calls in a loop when workers need periodic checks.
- [Stop producers and drain callbacks and releases](src/library/work_contract/doc/INTRODUCTION.md#exceptions-and-shutdown)
  before stopping a group. `stop()` invalidates handles without draining work.
  Follow the [handle lifetime rules](src/library/work_contract/doc/CONCURRENCY.md#caller-obligations)
  when scheduling, releasing or moving a handle.
