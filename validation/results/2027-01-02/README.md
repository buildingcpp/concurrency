# Concurrency validation, January 1–2, 2027

**The eight-hour Signal Tree and Work Contract test passed 142,910 rounds
on Linux x86-64.** Each round checked signal counts per ID, message order
in each inbox, callback exclusion, release and reuse of contract slots.
The test ran both polling and blocking workers.

| Cumulative count | Result |
|---|---:|
| Signals selected | 32,408,002,838 |
| Messages delivered | 28,582,000,000 |
| Contract slots reused | 292,679,680 |

The [test](../../../src/test/signal_and_contract_test.cpp) checked each ID
and message during the run. The [log](overnight-20270101.log) records
cumulative counts. The [checker](../../check_concurrency_log.py) verified
progress, per-round totals and the final `PASS` at 28,800 seconds.

[Run details](overnight-20270101.meta) · [Summary](overnight-20270101-summary.txt) · [How to repeat the tests](../../README.md)

## Tested revisions

| Project | Commit |
|---|---|
| Concurrency | [ae58b04](https://github.com/buildingcpp/concurrency/commit/ae58b04062d6033321c364e427f91fbe5f20b35e) |
| Include | [37eb6ee](https://github.com/buildingcpp/include/commit/37eb6ee39e8804b4facf3bf8b9731482a74a95b7) |
| System | [e3764a1](https://github.com/buildingcpp/system/commit/e3764a1aacbef374ab5b53a5b6605bcf669cbd5a) |

The local [GCC Release build](release.log) passed all 18 tests with
`CONCURRENCY_BUILD_LOCALITY=ON`. Four tests then passed 100 times each
in two runs, one for [generation and Signal Set blocking](repeat.log)
and one for [Work Contract blocking and process sharing](repeat-blocking.log).

## Platform and sanitizer coverage

All six jobs in the [CI run](https://github.com/buildingcpp/concurrency/actions/runs/53178140452)
passed. The [log excerpts](ci.log) include CTest results and the forced
interleavings. The macOS job ran the shared Signal Set test a second time
to verify that CTest found it.

| Build | Tests passed |
|---|---:|
| Linux x86-64, GCC | 16/16 |
| Linux ARM64, GCC | 16/16 |
| macOS ARM64, Apple Clang | 18/18 |
| Linux x86-64, Clang | 18/18 |
| Linux x86-64, AddressSanitizer and UBSan | 16/16 |
| Linux x86-64, ThreadSanitizer | 14/14 |

Clang Release and Apple Clang included two scheduling locality tests.
ThreadSanitizer excluded the two tests that use `fork()`. Both GCC jobs
and the Apple Clang job built and ran a separate CMake consumer.

Clang also ran [23 forced interleavings](../../README.md#forced-interleavings)
100 times each in optimized, ASan/UBSan and TSan builds. All 6,900 trials
passed. Each of the four [deliberate regressions](../../README.md#deliberate-regressions)
in temporary copies failed its intended check and exited with status 1.

## Verify the recorded results

From the repository root, run

```sh
cd validation/results/2027-01-02
sha256sum --check SHA256SUMS
python3 ../../check_concurrency_log.py overnight-20270101.log
```
