# Concurrency validation, December 28–29, 2026

**A registered selector took the expected ID before the suspended
publisher resumed in all 3,600 trials.** Moving the wake after the pause
made the test fail as expected. The overnight run completed 142,635 rounds
of signal accounting, inbox delivery and slot reuse in 9 h 25 min 24 s.

[How to repeat the tests](../../README.md) · [Blocking protocol](../../../src/library/signal_tree/doc/README.md#wakeup-accounting)

## Can a paused publisher delay a wake after the root update?

The [driver](../../interleavings.cpp) pauses publisher A immediately after
the physical tree update. In one case, the registered selector must take
A's ID. In the other, a consumer first takes A's ID. A selector registers
on the empty set, B publishes another ID and returns, and the selector
must take B's ID while A remains suspended.

| ID the selector must take | Condition variable | Shared futex |
|---|---:|---:|
| A's signal | 900/900 | 900/900 |
| B's signal after a consumer took A's signal | 900/900 | 900/900 |

The test allows three seconds for selection before resuming A. The
selector's own 15-second deadline cannot supply a retry in this window.
The driver checks the exact ID and that no signal remains.

The [replay log](interleavings.log) covers 20 forced schedules × 100 rounds
in each of three Clang builds (optimized, ASan/UBSan and TSan). The twelve
blocking cases cover depths 0–2 and alternate the target ID between the
first and last of four trees. The other eight exercise tree reservations,
contract scheduling, release and reuse. All 6,000 trials passed. The three
failure messages at the end are [deliberate regressions](../../README.md#deliberate-regressions)
in temporary copies. Each produced its expected error and exit status.

The pauses use threads in one process for both wait mechanisms. A separate
[fork test](../../../src/test/signal_tree/process_shared_signal_set_test.cpp)
checks delivery across processes. The three-second test limit establishes
no upper bound on wakeup latency.

## Direct comparison with v0.1.0

A separate GCC run repeated each blocking case ten times against both
revisions. The table counts selections completed in the three-second
window before A resumed. Both revisions eventually delivered every target
ID exactly once.

| Source | Selector takes A's signal | Selector takes B's signal |
|---|---:|---:|
| [v0.1.0](v0.1.0.log) | 0/60 | 0/60 |
| [68da1d2](68da1d2.log) | 60/60 | 60/60 |

In [v0.1.0](https://github.com/buildingcpp/concurrency/blob/v0.1.0/src/library/signal_tree/doc/README.md#wakeup-accounting),
taking A's signal before A incremented the wakeup count reduced that count
to −1. B's increment then reached zero and issued no wake. In v0.2.0,
A accounts for the signal before publishing. Taking A's signal leaves
the count at zero. B wakes the registered selector before publishing.

<details>
<summary>Replay the comparison from a clone with both revisions</summary>

From the repository root, set `INCLUDE` to the absolute path of the pinned
include checkout. The [comparison patch](compare.patch) limits the driver
to the blocking cases and records each outcome instead of exiting on the
first missed window. The [historical pause points](v0.1.0-pauses.patch)
instrument v0.1.0. The newer code uses the [standard pauses](../../pauses.patch).

```sh
set -eu
out=$(mktemp -d)
results=validation/results/2026-12-29
cp validation/interleavings.cpp "$out/"
patch -d "$out" -p1 --fuzz=0 < "$results/compare.patch"
for revision in v0.1.0 68da1d2; do
    mkdir "$out/$revision"
    git archive "$revision" src/library | tar -x -C "$out/$revision"
    pause=validation/pauses.patch
    if [ "$revision" = v0.1.0 ]; then pause="$results/v0.1.0-pauses.patch"; fi
    patch -d "$out/$revision/src" -p1 --fuzz=0 < "$pause"
    g++ -std=c++20 -O2 -pthread -I"$out/$revision/src" -I"$INCLUDE/src" \
        "$out/interleavings.cpp" -o "$out/$revision/compare"
    "$out/$revision/compare" > "$out/$revision.log"
    sort "$out/$revision.log" | uniq -c
done
```

Each group of four log lines covers one depth. The first two lines
test A's ID, the next two B's ID. Each pair runs the condition variable
first and the futex second. A run of v0.1.0 can take six minutes.

</details>

## Overnight run on Linux x86-64

The [test](../../../src/test/signal_and_contract_test.cpp) checks successful
publications and selections per ID at depths 0–3. It then checks per-inbox
delivery order, callback exclusion, release and slot reuse under polling
and 50 ms timed waits. Timed retries can mask a late wake, which is why
the paused-publisher tests run separately.

| Counter | Final value |
|---|---:|
| Complete rounds | 142,635 |
| Successful publications matched by selections | 30,903,930,757 |
| Messages delivered in order within each inbox | 28,527,000,000 |
| Slots released and reused | 292,116,480 |

The [log](overnight-20261228.log) ends in `PASS`. The [run record](overnight-20261228.meta)
contains start and finish times, exit status, source revisions, binary
checksum and service limits. The [log check](soak-summary.txt) covers
566 samples. Process RSS was 4,572 KiB at the first sample and
4,988 KiB at the last, with a high-water mark of 5,328 KiB. The last
181 samples spanned three hours and ranged from 4,984 to 4,988 KiB.
Sampled resident memory alone cannot rule out leaks.

The run used GCC 15.2.0, C++20, CMake 4.2.3 and a Release build on an
Intel Core i9-13900HX with Linux 7.0.0-48-generic. The service had a 400%
CPU quota, a 1 GiB memory limit and a nice value of 10.

## Revisions and other runs

The overnight and local CTest builds used [68da1d2](https://github.com/buildingcpp/concurrency/commit/68da1d2d9b465f284741f355ce7221094f27cad9)
and [the pinned dependency](https://github.com/buildingcpp/include/commit/531370628624c8764761598eac500c549fd018af).
The forced schedules and [CI run](https://github.com/buildingcpp/concurrency/actions/runs/52455680392)
used [7bef4c7](https://github.com/buildingcpp/concurrency/commit/7bef4c760ab790898349ed1d8e98af152c9e741a).
The library and CTest source files are identical in both revisions and
v0.2.0. The [December 26–27 run](../2026-12-27/README.md) exercised the
earlier blocking protocol.

| Evidence | Scope and result |
|---|---|
| [GCC Release](release.log) | 16/16, including both optional scheduling locality tests. |
| [Repeated tests](repeat.log) | 100 passes each for blocking Signal Set, process sharing, blocking Work Contract and generation reuse. CTest counts four distinct executables. |
| [Clang ASan/UBSan](asan-ubsan.log) | 14/14. The local ASan runs disabled leak detection. |
| [Clang TSan](tsan.log) | 13/13. Excludes the test that calls `fork()`. |
| [Native ARM64](arm64.log) | [GCC Release job](https://github.com/buildingcpp/concurrency/actions/runs/52455680392/job/162272200776) on Ubuntu 24.04 ARM64 passed 14/14 and ran the separate CMake consumer. |
| [Clang CI](https://github.com/buildingcpp/concurrency/actions/runs/52455680392/job/162272200365) | Replayed the forced schedules and all three controls on Linux x86-64. |

Each CTest suite includes one round of concurrency validation. The multi-hour test and local
Clang 21.1.8 builds ran on x86-64. The local logs omit machine-specific
directory prefixes. The ARM64 file is an excerpt from the hosted job.

## Verify the evidence

Run from the repository root.

```sh
(cd validation/results/2026-12-29 && sha256sum -c SHA256SUMS)
python3 validation/check_concurrency_log.py validation/results/2026-12-29/overnight-20261228.log
ctest --test-dir build/release --no-tests=error --output-on-failure -j2 \
    --repeat until-fail:100 -R '^(generation|blocking_signal_set|process_shared_signal_set|blocking)_test$'
```

The first two commands verify the archived evidence. The last repeats the
four targeted tests with the [Release build](../../README.md).
