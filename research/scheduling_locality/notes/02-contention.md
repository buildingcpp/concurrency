# 2. Why eight selectors slow down

One thread handled the cross-tree cycles slightly faster than the
same-leaf cycles. With eight threads that relationship reversed. All
16,384 chains were still getting service. What were the threads doing?

We gave each thread a different starting hint and sampled where it
actually selected. Across 256 trees, the last eight observations often
pointed to just two trees.

| Eight selectors | Mean distinct trees | Pairs on the same tree | Failed root updates per 100 selections | Lost leaf claims per 100 selections |
|---|---:|---:|---:|---:|
| Same leaf | 7.89 | 0.4% | 0.025 | 0.002 |
| Cross tree | 2.11 | 61.9% | 24.16 | 20.62 |
| Shuffled | 1.98 | 67.0% | 21.95 | 23.27 |
| Cross tree, disjoint selection ranges | 8.00 | 0% | 0.66 | 0 |

A failed root compare-exchange means the word changed before a selector
could reserve a count. A lost claim means another selector already cleared
the bit. Both can happen repeatedly during one selection.

Restricting each selector to its own trees kept the same cross-tree edges.
Threads still published work for one another. Lost claims disappeared and
[throughput recovered](../results/README.md). That points to contention
among selectors. Cache line transfers could contribute. We had no hardware
counter measurements of those transfers.

## How we checked

These are earlier diagnostic runs against `0a7970a`, on the same machine
and CPUs as the [timed suite](../results/README.md). The CSVs retain the
relevant columns from the instrumented runs. The current driver runs
without those probes.

- [Positions](../results/trace.csv) are medians of four 165 ms trials.
  After 8,192 operations per thread we recorded every eighth completed
  selection, up to 120,000 observations per thread. At each microsecond in
  the overlapping recording window we compared the latest observations
  across the 28 pairs. This estimates proximity. It cannot tell us whether
  two instructions executed simultaneously.
- [Retry counts](../results/retry.csv) are medians of five separate 240 ms
  trials with per-thread counters in a temporary instrumented header.
  Counts are normalized by successful selections.

[Next — Where to start the next search](03-selection.md)
