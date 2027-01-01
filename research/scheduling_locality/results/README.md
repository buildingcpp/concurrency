# Scheduling locality measurements · December 24, 2026

[Original 150 trials](locality.csv) · [285 additional trials](scaling.csv) · [Cycle construction](../notes/01-cycles.md) · [Diagnostic runs](../notes/02-contention.md)

Rates are millions of completed operations per second. Each throughput point is the
median of five 500 ms trials. Vertical lines and brackets show the minimum
and maximum. We measured 1, 2, 4 and 8 threads with one
range per thread. The seven-thread WC test keeps eight ranges and appears
only in the table.

[Service delay](service-delay.md) measures how long requests wait,
including work still pending when a selector pauses or exits.

## Signal Tree

One operation selects an ID and sets its successor. All runs served all
114,688 IDs in 16,384 chains.

![Same-leaf, cross-tree and shuffled throughput for 64-ID and 512-ID trees. The cross-tree rate falls as soon as a second thread joins.](layouts.svg)

| Tree size | Threads | Same leaf | Cross tree | Shuffled |
|---|---:|---:|---:|---:|
| 64 | 1 | 78.6 [76.1–79.1] | 86.7 [86.4–87.3] | 86.3 [74.6–87.9] |
| 64 | 2 | 156.6 [146.1–158.4] | 24.0 [23.0–24.9] | 24.4 [23.7–25.9] |
| 64 | 4 | 284.7 [271.5–298.2] | 23.6 [21.9–23.6] | 24.8 [23.1–25.0] |
| 64 | 8 | 100.0 [91.9–116.3] | 22.2 [20.0–23.1] | 23.3 [22.3–24.0] |
| 512 | 1 | 47.6 [45.8–48.0] | 51.8 [51.0–52.8] | 53.0 [52.5–53.3] |
| 512 | 2 | 91.2 [88.9–95.1] | 23.9 [23.7–25.3] | 29.9 [27.7–30.4] |
| 512 | 4 | 179.0 [167.2–187.3] | 19.3 [18.0–20.1] | 24.1 [22.7–24.4] |
| 512 | 8 | 320.5 [283.5–341.1] | 24.1 [23.2–25.0] | 21.5 [21.0–23.1] |

Cross-tree throughput fell at two threads for both tree sizes. The
same-leaf control also slowed down between four and eight threads with
64-ID trees. We haven't isolated the cause of that second drop.

### Selection policy

With 512 IDs per tree, we kept the successor table fixed and varied the
[selection policy](../notes/03-selection.md). The lines for preferred
ranges and sharding nearly coincide in several cases.

![Cross-tree and shuffled cycles. Preferred ranges, periodic scans and sharding all outperform ordinary traversal at eight threads.](selection.svg)

The table gives the eight-thread results.

| Policy | Cross tree | Shuffled |
|---|---:|---:|
| Follow the hint | 24.1 [23.2–25.0] | 21.5 [21.0–23.1] |
| Prefer a range | 307.2 [267.2–311.8] | 203.3 [188.7–224.2] |
| Add a periodic scan | 279.1 [267.7–284.2] | 209.6 [185.2–220.1] |
| Shard selection | 307.1 [264.3–312.1] | 212.2 [186.9–224.4] |

## Queue controls

All threads share one container and use the same cross-tree successor
table. One operation removes an ID and inserts its successor. The queues
ignore the hint.

The [MoodyCamel adapter](../../../src/executable/signal_tree_benchmark/bench_adapter.h)
constructs `ConcurrentQueue` with an initial capacity of twice the benchmark
capacity and calls `enqueue` and `try_dequeue` with implicit tokens.

![Throughput for Signal Tree, MoodyCamel, oneTBB and Boost.Lockfree. All four rates fall between one and two threads.](queues.svg)

At eight threads, the containers differed in how evenly they served chains.

| Container | Millions of pairs/s | Chains served | Median chain CV |
|---|---:|---:|---:|
| ST, 512 IDs per tree, follow | 24.1 [23.2–25.0] | 16,384 | 0.141 |
| MoodyCamel | 11.4 [10.9–12.8] | 8,200–8,285 | 1.011 |
| oneTBB | 5.0 [4.3–5.2] | 16,384 | 0.003 |
| Boost.Lockfree | 4.0 [3.9–4.9] | 16,384 | 0.004 |

ST completed more pairs here. The last two queues served chains more
evenly. Each chain has one outstanding ID, so this loop never needs to
preserve duplicate submissions or message order. We did not test sharded
queues or separate producers and consumers.

## Work Contract

Each callback schedules the next contract in its chain. The group chooses
all contract IDs. Stage-first creation creates every chain's first contract,
then every second contract, and so on. Chain-first creation finishes one
chain before starting the next. These numbers count callbacks in one
nonblocking group with no application payload.

![Work Contract throughput by creation order. Starting each search in a preferred range helps most when contracts are created stage first.](contracts.svg)

The table compares seven and eight threads using eight ranges.

| Threads | Creation order | Follow | Prefer | Periodic scan |
|---|---|---:|---:|---:|
| 8 | Stage first | 16.6 [16.2–17.8] | 164.8 [151.2–178.1] | 141.0 [136.0–165.4] |
| 8 | Chain first | 111.6 [91.5–114.1] | 206.8 [180.5–216.4] | 198.2 [180.6–222.5] |
| 7 | Chain first | 94.4 [90.6–109.7] | **175.6 [168.0–192.1]** | 170.8 [167.8–191.1] |

**The bold case missed 2,048 chains in every trial.** All other WC runs
reached every ID. We followed up by [timing each wait](service-delay.md)
and counting outstanding requests separately.

## Reproduction

The library was at `0a7970a`. We used the driver in this directory on an
Intel Core i9-13900HX, Linux x86-64, GCC 15.2, C++20, `-O3 -DNDEBUG`.
Dependency revisions were buildingcpp/include `5313706`, concurrentqueue
`1e2def4`, oneTBB `0c0ff192` and Boost.Lockfree `9a06cd1`. We used local
dependency checkouts. The coordinator slept on CPU 15. The eight selectors
ran on distinct physical cores. CPU 15 shares a core with CPU 14.

```sh
cmake -S . -B build/locality -DCMAKE_BUILD_TYPE=Release -DCONCURRENCY_BUILD_LOCALITY=ON \
  -DSIGNAL_TREE_BUILD_BENCHMARK=ON -DTBB_STRICT=OFF
cmake --build build/locality --target scheduling_locality_benchmark -j
taskset -c 15 python3 research/scheduling_locality/run.py build/locality/bin/scheduling_locality_benchmark \
  --cpus 2 4 6 8 10 12 14 0 --queues > locality.csv
taskset -c 15 python3 research/scheduling_locality/run.py build/locality/bin/scheduling_locality_benchmark \
  --cpus 2 4 6 8 10 12 14 0 --queues --intermediate > scaling.csv
```

The second pass fills in the missing points using the first one, two or
four CPUs from the same list. The original pass already includes the
one-thread ST controls. The two passes were timed separately.

Run `python3 research/scheduling_locality/results/plot.py` to regenerate the
SVGs from `locality.csv`, `scaling.csv` and `progress.csv`. It uses only the Python 3
standard library.

The benchmark runner starts a fresh process per case and varies case order each
round. Timing starts when all threads reach the barrier and ends after
they join. Each thread counts visits privately. Setup, aggregation and
checking the remaining stage of every chain are outside the timed interval.

`ns` and `total` give elapsed nanoseconds and completions. `ids` and
`chains` count distinct visits before draining. Each CV is the sample
standard deviation divided by the mean, including zero counts. Crossing
counts describe the complete successor table, including closing edges.
`depth_crossings` uses the selected ST depth. Blank columns do not apply.
