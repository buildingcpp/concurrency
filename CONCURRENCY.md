# From a message to a worker

Consider a server with an inbox per connection. The inbox owns message order
and lifetime. Consumers can choose which connection to service next without
reordering messages within a connection.

| Operation | Responsibility |
|---|---|
| Enqueue a message, then schedule the connection | Application |
| Record a pending invocation, even if the callback is running | [Work Contract](src/library/work_contract/doc/INTRODUCTION.md) |
| Choose a ready ID on a worker's request | [Signal Tree](src/library/signal_tree/doc/README.md#publication-and-reservation) |
| Run the callback without overlap on that contract | [Work Contract state transitions](src/library/work_contract/doc/CONCURRENCY.md) |
| Drain the inbox or reschedule after a bounded batch | Application |

A bare Signal Tree is sufficient when the application already controls
execution. Clearing a bit allows another producer to raise it immediately.
Work Contract adds the rule that a request arriving during execution becomes
eligible only after the current invocation finishes.

The application can also connect contracts with [SPSC queues](src/library/work_contract/doc/INTRODUCTION.md#where-fifo-belongs).
Each queue preserves FIFO order for its own stream while workers remain
free to service unrelated streams in any order.

## Benchmarks

Enable the relevant option when configuring the [build](README.md#build-and-test).
All options default to `OFF`. Executables go in `build/bin/`.

| CMake option | Targets | Measurement |
|---|---|---|
| `SIGNAL_TREE_BUILD_BENCHMARK` | [`signal_tree_benchmark`](src/executable/signal_tree_benchmark/main.cpp) | Select/set throughput, service distance and coverage |
| `WORK_CONTRACT_BUILD_BENCHMARK` | [`work_contract_benchmark`](src/executable/benchmark/main.cpp), [`work_contract_baseline_benchmark`](src/executable/benchmark/baseline/main_baseline.cpp) (frozen Linux comparison) | Current and earlier WC implementations across task sizes and worker counts |

The separate [scheduling locality study](research/scheduling_locality/README.md)
compares workloads where the next ready ID stays in one leaf or moves to
another tree. Enable `CONCURRENCY_BUILD_LOCALITY` to build it.

The Signal Tree benchmark fetches the pinned queue libraries and needs
Boost development headers on the build machine.

On Linux the default sweep uses one allowed logical CPU per physical core.
To specify the Signal Tree workers explicitly, pass their CPU IDs, for example
`build/bin/signal_tree_benchmark 2 4 6 8`. Work Contract's `--pcores` and
`--ecores` require identified CPUs of the requested kind. On macOS the default
benchmarks run unpinned. A run requesting exact placement must be able to pin
every worker. The [workloads](src/library/signal_tree/doc/TESTING.md#benchmarks)
determine which locality and fairness conclusions the measurements support.

## Talks

- [Signal Trees, C++Now 2026](https://youtu.be/ZRd_XN3LGxo) · [Slides](src/library/signal_tree/doc/slides/Signal%20Trees_%20A%20Deep%20Dive%20into%20a%20High-Performance%20Alternative%20to%20Queue-Based%20Task%20Scheduling.pdf)
- [Work Contracts in Action, CppCon 2025](https://youtu.be/5ghAa7B5bF0)
- [Work Contracts, CppCon 2024](https://youtu.be/oj-_vpZNMVw)
