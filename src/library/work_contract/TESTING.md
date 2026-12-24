# Work Contract tests

Follow the [build instructions](../../../README.md#build-and-test).
`WORK_CONTRACT_BUILD_TESTS` defaults to `ON` for a top-level build.

| Test source | What it checks |
|---|---|
| [Introduction](../../test/introduction_example_test.cpp) | Three invocations and a separate release action |
| [API](../../test/api_test.cpp) | Type constraints, execution modes, capacity, exhaustion and creation failures |
| [Lifecycle](../../test/lifecycle_test.cpp) | Coalescing, release precedence, exception cleanup and nested execution |
| [Generation](../../test/generation_test.cpp) | Slot reuse and stale scheduling during 500,000 one-shot invocations |
| [Concurrent API](../../test/concurrency_api_test.cpp) | Concurrent creation, serialized callbacks, release during execution, hints and group isolation |
| [Blocking](../../test/blocking_test.cpp) | Polling, deadlines, wakeups, stop and handle invalidation |
| [Worker stress](../../test/work_contract_test.cpp) | Self-scheduling under contention, recycling and handles that outlive groups |

Repeat the concurrency-sensitive cases from the repository root.

```sh
ctest --test-dir build --repeat until-fail:20 --output-on-failure \
    -R '^(work_contract|generation|concurrency_api|blocking)_test$'
```
