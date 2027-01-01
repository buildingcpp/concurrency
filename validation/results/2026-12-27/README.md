# Concurrency validation, December 26–27, 2026

**The overnight run completed 149,447 rounds in 9 h 25 min 24 s.** Every
round passed the signal, inbox and slot checks. The two regression tests
passed 100 repetitions each. Both detected the faults introduced for the
negative controls.

[What each test checks and how to repeat it](../../README.md)

## Overnight run

The [original log](overnight-20261226.log) begins with
`START requested_seconds=33924` and ends in `PASS`. The
[service journal](service.log) records a start at 20:34:25 EST on December 26
and completion at 05:59:49 EST on December 27. The transient service did
not retain a separate process exit status.

| Counter | Final value | How to read it |
|---|---:|---|
| Complete rounds | 149,447 | Each includes four tree depths and both inbox modes. |
| Successful publications matched by selections | 33,097,782,416 | Measured across all depths after per-ID comparisons. Duplicate attempts are excluded. |
| Messages delivered in order within each inbox | 29,889,400,000 | 100,000 per mode per completed round. |
| Slots released and reused | 306,067,456 | 1,024 replacements per mode per completed round. |

The [log check](soak-summary.txt) covers all 566 samples, including the
final one. Process RSS rose from 4,592 to 5,000 KiB, with a high-water mark
of 5,204 KiB. All 181 samples in the last three hours read 5,000 KiB. The
journal's service memory peak covers a different scope from process RSS.
The process created fresh groups on every round.

The [launch record](overnight-20261226.meta) identifies library revision
`99d5a9e`, the pinned include revision, the executable SHA-256 and the two
test source blobs. The source and CMake file were local at launch. Their
Git blob IDs match commit `598253c`. The log and metadata are byte-for-byte
copies. The journal extract omits the hostname.

| Environment | Recorded configuration |
|---|---|
| Machine | Linux 7.0.0-48-generic, x86-64, Intel Core i9-13900HX |
| Toolchain | GCC 15.2.0, C++20, CMake 4.2.3 |
| Overnight build | Release, `-O3 -DNDEBUG -std=c++20 -Wall -g` |
| Service limits | 400% CPU quota, 1 GiB memory limit, nice 10 |

## Regression test evidence

These original runs used the test sources committed in `9c8e225`. The
production code was unchanged from the overnight run.

| Record | Result |
|---|---|
| [Release repetitions](repeat.log) | 100 passes each for `generation_test` and `blocking_signal_set_test`. CTest counts two distinct executables in its footer. |
| [AddressSanitizer and UBSan](targeted-asan.log) | Both passed. Includes the individual assertions reported by each executable. |
| [ThreadSanitizer](targeted-tsan.log) | Both passed. Includes the same checks under TSan. |

## Fresh builds and replays

The following runs were made while packaging the evidence on December 27
against `9c8e225`. They are separate from the overnight run. Each CTest
suite includes just one round of concurrency validation. Local build directory
prefixes in all CTest logs have been replaced with relative paths.

| Record | Result | Scope |
|---|---|---|
| [Release](release.log) | 16/16 passed | Includes the two optional scheduling locality tests. |
| [ASan and UBSan](asan-ubsan.log) | 14/14 passed | Includes the process-sharing test. Leak detection was disabled. |
| [TSan](tsan.log) | 13/13 passed | Excludes the process-sharing test. |
| [Forced interleavings and controls](interleavings.log) | 8 schedules × 100 rounds passed in each of three builds. Both controls detected the expected failure. | The [runner](../../run_interleavings.py) modifies only temporary copies. The two failures at the end are intentional. |

The temporary experiments originally printed to the terminal. The replay
log captures the packaged driver with the same pause points and deliberate
regressions. The [pause patch](../../pauses.patch) and
[mutation patch](../../mutations.patch) preserve the changes used in those
experiments. The instrumented runs also used `detect_leaks=0` under ASan.

## Native ARM64 CI

The [GCC Release job](https://github.com/buildingcpp/concurrency/actions/runs/52125327893/job/161179441247)
at `7127bf1` passed **14/14 tests** on GitHub's Ubuntu 24.04 ARM64 runner.
The [log excerpt](arm64.log) records the revision, `aarch64` architecture,
GCC 13.3.0, CMake 3.31.6, individual CTest results and consumer build.
CTest included one round of concurrency validation and the process-sharing test. The job
also ran the [separate CMake consumer](../../../src/test/consumer/CMakeLists.txt)
successfully.
The overnight run, sanitizer builds and instrumented replays above ran on x86-64.

## Verify the records

From the repository root, verify the archived files and check the cumulative
counts in the [original summary](soak-summary.txt).

```sh
(cd validation/results/2026-12-27 && sha256sum -c SHA256SUMS)
python3 validation/check_concurrency_log.py validation/results/2026-12-27/overnight-20261226.log
```

These runs cover selected thread orderings on Linux. The 50 ms timed retries can
recover from a delayed notification, so the inbox results establish no
upper bound on wakeup latency. Sampled RSS alone cannot rule out leaks.
