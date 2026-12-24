# Signal Tree test guide

The Signal Tree suite is enabled by default when this repository is the
top-level project:

```bash
cmake -S . -B build -DSIGNAL_TREE_BUILD_TESTS=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## Active suites

| Suite | Primary coverage |
|---|---|
| `signal_tree_test` | Tree layout, traits, selection, setting, and compile-time structure. |
| `signal_set_test` | Sharding, hint traversal, capacity, wraparound, and invalid signals. |
| `blocking_signal_set_test` | Preloaded trees, blocking selection, try selection, timeouts, stop, and concurrent wakeups. |
| `selection_contract_test` | The complete tree/set selection contract across selectors, hints, and shards. |
| `signal_tree_concurrency_test` | Concurrent set/select behavior and publication under repeated contention. |

The concurrency tests use bounded waits so a broken synchronization path reports
a normal test failure instead of hanging indefinitely.

## Useful stress runs

```bash
ctest --test-dir build \
    --repeat until-fail:20 \
    --output-on-failure
```

Use separate ThreadSanitizer and AddressSanitizer/UndefinedBehaviorSanitizer
builds, with benchmarks disabled.

## Benchmarks

The [benchmark driver](../../executable/signal_tree_benchmark/main.cpp) compares
Signal Tree and queue implementations under two workloads. In each, a
worker consumes an ID and publishes its successor. A throughput operation
counts one completed pair.

| Workload | Successor | Interpretation |
|---|---|---|
| [Static](../../executable/signal_tree_benchmark/throughput_benchmark.h) | Same ID | Reuse at the selected location, 65,536 active IDs |
| [Service distance](../../executable/signal_tree_benchmark/service_distance_benchmark.h) | Other member of a shuffled pair | Selections between publication and service divided by active population |

The service-distance benchmark tracks 32,768 IDs in 16,384 pairs.
An ID counts toward coverage once it has a measured interval. A seeded ID
selected only once has no sample because its initial publication has no
timestamp. Full coverage alone cannot establish equal service across pairs.

[Build options](../../../CONCURRENCY.md#benchmarks) ·
[Recorded charts](../../../docs/signal_tree/index.html) ·
[Scheduling locality study](../../../research/scheduling_locality/README.md)
