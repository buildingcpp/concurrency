# Changelog

## Unreleased

- Blocking signal sets wake waiting selectors before publishing a signal.
  A pending operation can keep selectors yielding until it completes.
- Process-private blocking sets allocate one counter per physical tree.
  The constructor taking a span of trees can now throw on allocation failure.
- Removed the blocking set's `non_empty_tree_count()` diagnostic.
- Added [explicit initialization of shared blocking state](src/library/signal_tree/doc/README.md#initializing-shared-blocking-state)
  over consistent, inactive trees. The blocking protocol changed. Rebuild
  all participants together and construct a new shared blocking state.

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
  [delay another publisher's wakeup](src/library/signal_tree/doc/README.md#wakeup-accounting).
  Use timed calls in a loop when workers need periodic checks.
- [Stop producers and drain callbacks and releases](src/library/work_contract/doc/INTRODUCTION.md#exceptions-and-shutdown)
  before stopping a group. `stop()` invalidates handles without draining work.
  Follow the [handle lifetime rules](src/library/work_contract/doc/CONCURRENCY.md#caller-obligations)
  when scheduling, releasing or moving a handle.
