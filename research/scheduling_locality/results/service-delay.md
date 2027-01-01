# How long does ready work wait?

When one thread left, the longest completed wait under strict range
preference was **0.919 ms**. At the end of the same experiment, **2,048
contracts had waited over 200 ms**. They never ran during the measurement,
so they contributed nothing to the percentiles or the maximum.

[495 delay trials](delay.csv) · [15 progress trials](progress.csv) · [Selection policies](../notes/03-selection.md)

## Pause one thread

Eight threads share one Work Contract group. We create the seven
contracts of each chain together. All 16,384 chains have one request
ready when a thread pauses. The graph follows just those requests.
A chain can run a thousand more times without changing that count.

![With one thread paused, the default search serves the original requests within 3 ms. Periodic scans take up to 24 ms. A preference alone leaves 2,048 waiting until the thread returns.](progress.svg)

The right panel zooms in on the last 2,048 requests. Each point is the
median of five runs sampled at 1 ms intervals. Across the runs, the first
sample with nothing left waiting came at 2–3 ms for the default search,
18–24 ms with a separate hint every 64th attempt, and 101 ms with a
preference alone. The thread resumed after 100 ms.

## Measure every completed wait

All times below are **milliseconds**. Each percentile column gives the
median of five trial percentiles. Max is the longest completed wait across
all five trials. The last two columns count requests ready at the start
that still hadn't run at each checkpoint, including any the final drain
found. Counts are medians.

| Threads | WC search | p50 | p99 | p99.9 | Max | Waiting at 100 ms | At end |
|---|---|---:|---:|---:|---:|---:|---:|
| All active | Default | 0.009 | 2.473 | 3.043 | 3.745 | 0 | 0 |
| All active | Prefer a range | 0.009 | 0.468 | 0.556 | 1.189 | 0 | 0 |
| All active | Periodic scan | 0.015 | 0.525 | 0.580 | 1.018 | 0 | 0 |
| One pauses | Default | 0.009 | 2.574 | 3.058 | 5.171 | 0 | 0 |
| One pauses | Prefer a range | 0.009 | 0.459 | 0.592 | 102.358 | 2,048 | 0 |
| One pauses | Periodic scan | 0.012 | 0.433 | 0.692 | 37.875 | 0 | 0 |
| One exits | Default | 0.009 | 2.908 | 3.268 | 3.936 | 0 | 0 |
| One exits | Prefer a range | 0.009 | 0.442 | 0.522 | 0.919 | 2,048 | 2,048 |
| One exits | Periodic scan | 0.011 | 0.439 | 13.560 | 41.055 | 0 | 0 |

The periodic scan reached every chain in this case. Creation order mattered.
When we created the first stage of every chain before creating the second,
p99.9 with one thread gone rose from 13.560 to 83.304 ms.

## Can releases wait too?

Yes. In separate runs we requested release on 256 pending contracts, one
chain in every 64. Other chains kept running. The table shows time to the
release handler with one thread gone.

| WC search | p50 | p99 | p99.9 | Max | Still pending at end |
|---|---:|---:|---:|---:|---:|
| Default | 0.703 | 1.474 | 1.500 | 2.548 | 0 |
| Prefer a range | 0.372 | 0.644 | 0.666 | 0.890 | 32 |
| Periodic scan | 0.387 | 18.444 | 19.454 | 22.053 | 0 |

With a pause, the same 32 releases waited for the thread to return.
With an exit, only the unrestricted drain finished them. We checked
handle validity before and after draining.

## What about work published later?

In Signal Tree a chain can move into the unattended range after the
experiment starts. We measured the age of every outstanding request at
the end, including successors. These are cross-tree cycles with 512 IDs
per tree and one thread gone.

| Search | p50 | p99 | p99.9 | Max | Initial requests still waiting | All pending at least 100 ms |
|---|---:|---:|---:|---:|---:|---:|
| Default | 0.803 | 1.520 | 1.765 | 2.260 | 0 | 0 |
| Prefer a range | 0.008 | 0.266 | 1.351 | 172.650 | 951 | 13,354 |
| Periodic scan | 0.006 | 1.457 | 102.314 | 129.308 | 0 | 385 |
| Disjoint ranges | 0.007 | 0.255 | 0.625 | 1.947 | 715 | 14,336 |

With periodic scans, **every initial request ran**, yet the number of
later requests waiting at least 100 ms ranged from 0 to 2,754 across five
trials. A scan every 64 attempts gives other ranges a chance. We have
no bound on when a particular request will run. If the application assigns
ranges, it also needs a way to [cover an unattended range](../README.md#what-to-do-if-searches-collide).

## Reproduce

Use the [same machine settings and CPU order](README.md#reproduction).
The delay target needs only ST and WC. From the repository root run

```sh
cmake -S . -B build/locality -DCMAKE_BUILD_TYPE=Release -DCONCURRENCY_BUILD_LOCALITY=ON
cmake --build build/locality --target scheduling_delay_benchmark -j
bench=build/locality/bin/scheduling_delay_benchmark
"$bench" wc chain-first prefer exit 2 4 6 8 10 12 14 0
taskset -c 15 python3 research/scheduling_locality/run_delay.py "$bench" --cpus 2 4 6 8 10 12 14 0 > delay.csv
taskset -c 15 python3 research/scheduling_locality/run_delay.py "$bench" --cpus 2 4 6 8 10 12 14 0 --progress > progress.csv
```

[The runner](../run_delay.py) varies case order each round. For ST it
covers both tree sizes, all three layouts and four policies. WC runs
both creation orders with the three shared policies. Releases use
chain-first creation. The progress graph uses separate WC pause trials.
[The plotting script](plot.py) reads the recorded CSVs alongside it.

### What the clock measures

- [The driver](../benchmark/delay.cpp) warms up for 50 ms. Threads
  rendezvous between operations with one ready stage per chain. They
  retain their hints. All eight continue, or the last thread sleeps
  for 100 ms or exits. The other seven keep their original ranges.
- Time starts just before calling `set()`, `schedule()` or `release()`.
  It ends just after `select()` returns or on entry to the work or release
  callback. These intervals include API costs and any preemption.
  Requests already pending at the rendezvous retain their publication
  timestamps. The release batch is issued there.
- Each thread records completed waits privately. We merge the histograms
  and take nearest-rank percentiles rounded up to microseconds. The maximum
  retains nanosecond precision in the CSV. For 256 or fewer completed
  releases, p99.9 is the maximum within that trial.
- `window_ns` ends when the sleeping thread wakes, or at 100 ms in the
  other cases. `unserved_at_window` and `unserved_at_end` track the initial
  requests. After 200 ms we stop and join the threads. `total_ns` includes
  that join. `pending_100ms` counts outstanding requests aged at least
  100 ms then. `oldest_pending_ns` is the greatest age observed then.
- Finally we drain without preferences and verify each chain's next
  stage. Drain operations never count as timed service. Clock reads and
  per-chain records change the workload, so we run [throughput](README.md)
  separately.
