# Building C++ Concurrency

A connection receives 100 messages. Its inbox preserves all 100 in order.
The scheduler needs one piece of information — the connection has work.

**Signal Tree** records which IDs are ready. Repeated signals for a pending
ID coalesce. A worker selects an ID and services the corresponding inbox.

**Work Contract** associates an ID with a persistent callable. It uses Signal
Tree to schedule the callable and serializes invocations of the same contract.
The application owns the worker threads. Different contracts can run in parallel.

| Start here | Header | CMake target |
|---|---|---|
| [Signal Tree](src/library/signal_tree/README.md) | `<library/signal_tree.h>` | `bcpp::signal_tree` |
| [Work Contract](src/library/work_contract/INTRODUCTION.md) | `<library/work_contract.h>` | `bcpp::work_contract` |
| [How they fit together](CONCURRENCY.md) | `<library/concurrency.h>` | `bcpp::concurrency` |

## Build and test

Use Linux, a C++20 compiler and CMake 3.21 or later. CMake fetches
[buildingcpp/include](https://github.com/buildingcpp/include) on first configure.

```sh
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```

[Signal Tree tests](src/library/signal_tree/TESTING.md) ·
[Work Contract tests](src/library/work_contract/TESTING.md) ·
[Benchmarks](CONCURRENCY.md#benchmarks) ·
[Scheduling locality research](research/scheduling_locality/README.md) ·
[MIT license](LICENSE)
