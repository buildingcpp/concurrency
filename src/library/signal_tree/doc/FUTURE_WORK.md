# Signal Tree design questions

These are experiments to consider if an application needs them.

| Question | Cost or risk | Deciding measurement |
|---|---|---|
| Can fewer workers retry during a [delayed publication or selection](README.md#wakeup-accounting)? | The sole retrying worker can itself be descheduled while its peers sleep. | Pause that worker and the first publisher separately. Check that another worker can still select newly published work. Measure idle CPU and the cost of publication into an occupied tree. |
| Would a directory of nonempty trees speed up sparse selection? | Clearing the last entry can race a new publication. A stale clear could hide ready work. | Force that race first. Compare misses, sparse hits and update costs against shallow and deep trees at equal capacity. |
| Should deeper trees support strict forward traversal? | Backtracking requires restoring reservations. The current selector can also move backward before reserving. | Compare ordering, service distance and throughput against the current selector and circular depth-zero scan. |
| Would 32-bit nodes help on a target platform? | Smaller words reduce fanout and can add levels. Cache-line alignment can erase storage savings. | Compare bytes per ID and contention at the same capacity on that hardware. |

[Current behavior](README.md#selection-order) · [Benchmark workloads](TESTING.md#benchmarks)
