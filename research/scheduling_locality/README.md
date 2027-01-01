# Scheduling locality

What happens when many threads search the same set and each callback
wakes up a different callback?

We tried to make that expensive. The first benchmark moved a signal 16,384
positions in allocation order. When we looked at the actual IDs, the whole
cycle fit in a single 64-bit word.

```text
Allocation order     0   16384   32768   49152   65536   81920   98304
Physical ID          0       8      16      24      32      40      48
Leaf                 0       0       0       0       0       0       0
```

We kept that case. It gives us a way to change just one thing — which
ID becomes ready next. The starting IDs, placement and amount of work
stay the same.

## What we found

Each step selects one ready ID and sets the next. By default, each thread
starts its next search at the hint returned by Signal Tree. Even threads
that start far apart can end up searching the same tree.

[![Signal Tree with 512 IDs per tree. When the next ID is in another tree, eight threads complete 24.1 million select/set pairs per second by default and 307.2 million with preferred search ranges.](results/overview.svg)](results/README.md)

Giving each thread a range to search first helped keep the threads apart.
The dashed line uses a separate hint every 64th search, giving work
outside the preferred range another chance to run.

These are [medians on one machine](results/README.md). All four cases
reached every chain. In a separate Work Contract test, one thread left
and the remaining threads kept finding work in their preferred ranges.
[2,048 of 16,384 chains waited for the entire run](results/service-delay.md).

## What to do if searches collide

For a group of sockets, for example, give each socket a contract that
drains its inbound queue. Start with one thread servicing the group.
If independent sockets need more processing time than one thread can
provide, try a second thread or split the sockets between groups.
Measure how long packets wait as well as how many you process.

If many threads must share a group, giving each a different range to
search first can reduce contention. Make sure someone still checks every
range when a thread blocks or exits. In our tests, even a separate search
every 64th attempt left some later requests waiting over 100 ms.

The ordinary hint carries the next search position forward without
knowing how many threads will call again. The application knows which
threads will service which ranges. The range policies below are benchmark
experiments only.

## How we tested it

- [Where the next signal lands](notes/01-cycles.md) shows how to make
  every step cross a tree boundary, including the last step back to the start.
- [Why eight selectors slow down](notes/02-contention.md) follows their
  positions and counts the retries when two reach the same work.
- [Where to start the next search](notes/03-selection.md) compares ways
  to keep selectors apart and checks what happens when a thread is missing.
- [How long ready work waits](results/service-delay.md) follows pending
  callbacks and releases when a thread pauses or exits.
- [Measurements](results/README.md) include the machine, individual trials,
  queue comparisons and coverage.

## Run it

From the repository root on Linux, choose CPUs available to your process.
The examples below use one logical CPU on each of eight physical cores.

```sh
cmake -S . -B build/locality -DCMAKE_BUILD_TYPE=Release -DCONCURRENCY_BUILD_LOCALITY=ON
cmake --build build/locality --target scheduling_locality_benchmark -j
bench=build/locality/bin/scheduling_locality_benchmark
"$bench" --check
"$bench" st1 cross-tree follow 500 8 2 4 6 8 10 12 14 0
```

`--check` verifies the layouts without timing them. A single trial takes
`BACKEND LAYOUT POLICY MILLISECONDS RANGES CPU [CPU ...]`. Each CPU gets
one thread. The run fails if a thread cannot bind to its CPU.

| Backend | Layout | Policy |
|---|---|---|
| `st0`, `st1` | `same-leaf`, `cross-tree`, `shuffled` | `follow`, `prefer`, `scan`, `shard` |
| `wc` | `stage-first`, `chain-first` | `follow`, `prefer`, `scan` |
| `moodycamel`, `tbb`, `boost` | Same cycles as ST | `follow` (queue order) |

Use at least one range per thread. Each range must contain the same number
of whole 512-ID trees. With seven CPUs and eight ranges the last range has
no dedicated selector. Hard sharding requires one thread per range.

Run the full suite with Python 3. The script varies the order of the cases
on each pass and writes one CSV row per trial.

```sh
python3 research/scheduling_locality/run.py "$bench" --cpus 2 4 6 8 10 12 14 0 > locality.csv
```

To include the queue controls, configure the same build with
`-DSIGNAL_TREE_BUILD_BENCHMARK=ON`, rebuild the target and pass `--queues`
to the script. The ST and WC experiments alone need no queue dependencies.
[Reproduce the line graphs](results/README.md#reproduction) with a second
pass for the intermediate thread counts.
