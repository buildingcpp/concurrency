# 3. Where to start the next search

Starting eight selectors in eight places worked for the first selection.
What if each selector kept a preference for the place where it started?

| Policy | Where the next search begins | Where it can finish |
|---|---|---|
| `follow` | At the hint returned by ST | Anywhere |
| `prefer` | At that hint if still in range, otherwise back at the beginning of the range | Anywhere |
| `scan` | As above, except every 64th attempt follows a separate hint | Anywhere |
| `shard` | At the returned hint within a private view | Inside the assigned range |

Sharding restricts selection. Each thread still publishes to the full set.
For the other three cases, every selection uses the full set. The
[experiment](../benchmark/selection.h) changes only the hint passed to it.

## When one range has no thread

We created all seven contracts for each chain together. Then we gave
seven threads eight ranges. One range had no thread starting there.

```text
Range              0   1   2   3   4   5   6   7
Preferred by       A   B   C   D   E   F   G   —
Chains per range                         2,048 each
```

With a strong preference, the seven threads kept finding work close to
home. They completed 175.6 million callbacks per second and missed 2,048
chains in every trial. Those chains still had work ready when we drained
the group.

Giving every 64th attempt its own hint brought coverage back to all
16,384 chains at 170.8 million callbacks per second. That sounds good
until you look at how often each chain ran. The coefficient of variation
across chains was 0.397, compared with 0.112 for ordinary traversal.
Counting each chain once can hide a large imbalance.

We picked 64 for the experiment. [Measuring the wait](../results/service-delay.md)
showed that the scan could reach every initial request and still leave
later requests waiting over 100 ms.

## What belongs in the library?

The returned hint works with one thread or many. A thread can stop
using it without handing responsibility for a range to someone else.
That's a useful test for a general improvement. Can it help across
workloads without assuming who will make the next call or leaving
ready work behind when a thread goes away?

The range preferences tested here depend on the application's scheduling
decisions. They stay in the benchmark.
