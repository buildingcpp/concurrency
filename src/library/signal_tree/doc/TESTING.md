# Signal Tree tests

The headers [check](../validation/) IDs, layout, capacity and selection policies
at compile time. The [default build](../../../../README.md#build-and-test)
enables runtime tests through `SIGNAL_TREE_BUILD_TESTS`.

| Test source | What it checks |
|---|---|
| [Tree](../../../test/signal_tree/signal_tree_test.cpp) | Root transitions, selection order and no-wrap misses |
| [Set](../../../test/signal_tree/signal_set_test.cpp) | Sharding, shared storage, circular scans, invalid IDs and hints |
| [Selection contract](../../../test/signal_tree/selection_contract_test.cpp) | Draining stable populations across policies and hints |
| [Concurrency](../../../test/signal_tree/signal_tree_concurrency_test.cpp) | One root transition per fill or drain, duplicate publication, exclusive selection and payload visibility |
| [Blocking](../../../test/signal_tree/blocking_signal_set_test.cpp) | Explicit initialization at depths 0–2, preloaded trees, duplicate cancellation, a paused notifier, publication or stop before kernel wait entry, deadlines and forced retries during a reservation |
| [Process sharing](../../../test/signal_tree/process_shared_signal_set_test.cpp) | A child drains a preloaded signal and then receives a new signal from its parent through shared memory. The System futex test checks that one wake reaches two children using a different virtual address |

```sh
ctest --test-dir build --repeat until-fail:20 --output-on-failure -R 'signal_|selection_contract'
```

The [concurrency validation guide](../../../../validation/README.md) covers
per-ID accounting under contention and forced pauses during publication.
The [January 1–2 results](../../../../validation/results/2027-01-02/README.md)
include process-shared blocking tests on Linux and macOS.
The [December 28–29 results](../../../../validation/results/2026-12-29/README.md)
compare both blocking protocols with one and two publishers.

## Benchmarks

The [benchmark driver](../../../executable/signal_tree_benchmark/main.cpp) compares
Signal Tree and queue implementations under two workloads. In each, a
worker consumes an ID and publishes its successor. A throughput operation
counts one completed pair.

| Workload | Successor | Interpretation |
|---|---|---|
| [Static](../../../executable/signal_tree_benchmark/throughput_benchmark.h) | Same ID | Reuse at the selected location, 65,536 active IDs |
| [Service distance](../../../executable/signal_tree_benchmark/service_distance_benchmark.h) | Other member of a shuffled pair | Selections between publication and service divided by active population |

The service-distance benchmark tracks 32,768 IDs in 16,384 pairs.
An ID counts toward coverage once it has a measured interval. A seeded ID
selected only once has no sample because its initial publication has no
timestamp. Full coverage alone cannot establish equal service across pairs.

[Build options](../../../../CONCURRENCY.md#benchmarks) ·
[Interactive charts](https://buildingcpp.github.io/concurrency/signal_tree/) ·
[Chart sources](benchmarks/index.html) ·
[Scheduling locality study](../../../../research/scheduling_locality/README.md)
