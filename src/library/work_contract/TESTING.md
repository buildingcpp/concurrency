# Work Contract tests

The headers [check](validation/) ID conversions, handle ownership, callable
constraints and execution modes at compile time. The
[default build](../../../README.md#build-and-test) enables runtime tests
through `WORK_CONTRACT_BUILD_TESTS`.

| Test source | What it checks |
|---|---|
| [Introduction](../../test/introduction_example_test.cpp) | Three invocations and a separate release action |
| [API](../../test/api_test.cpp) | Hashing, capacity, exhaustion and creation failures |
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
