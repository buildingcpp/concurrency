# Building C++ Concurrency

[![CI](https://github.com/buildingcpp/concurrency/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/buildingcpp/concurrency/actions/workflows/ci.yml)

A connection receives 100 messages. Its inbox preserves all 100 in order.
The scheduler needs one piece of information — the connection has work.

**Signal Tree** records which IDs are ready. Repeated signals for a pending
ID coalesce. A worker selects an ID and services the corresponding inbox.

**Work Contract** associates an ID with a persistent callable. It uses Signal
Tree to schedule the callable and serializes invocations of the same contract.
The application owns the worker threads. Different contracts can run in parallel.

| Start here | Header | CMake target |
|---|---|---|
| [Signal Tree](src/library/signal_tree/doc/README.md) | `<library/signal_tree.h>` | `bcpp::signal_tree` |
| [Work Contract](src/library/work_contract/doc/INTRODUCTION.md) | `<library/work_contract.h>` | `bcpp::work_contract` |
| [How they fit together](CONCURRENCY.md) | `<library/concurrency.h>` | `bcpp::concurrency` |

## Use with CMake

The libraries target Linux with C++20 and CMake 3.21 or later.
[CI](.github/workflows/ci.yml) tests GCC and Clang on x86-64 and GCC on
native ARM64. The [validation report](validation/results/2026-12-27/README.md)
lists the runs and their limits.

Pin a release tag in your application's `CMakeLists.txt`. This example uses
the `v0.1.0` tag and assumes that your source file is named `main.cpp`.

```cmake
cmake_minimum_required(VERSION 3.21)
project(example LANGUAGES CXX)

include(FetchContent)
FetchContent_Declare(bcpp_concurrency
    GIT_REPOSITORY https://github.com/buildingcpp/concurrency.git
    GIT_TAG refs/tags/v0.1.0
)
FetchContent_MakeAvailable(bcpp_concurrency)

add_executable(example main.cpp)
target_link_libraries(example PRIVATE bcpp::concurrency)
```

To try a local checkout before tagging, configure the application with
`-DFETCHCONTENT_SOURCE_DIR_BCPP_CONCURRENCY=/path/to/concurrency`.
For an existing source tree, the [consumer example](src/test/consumer/CMakeLists.txt)
uses `add_subdirectory`.

During 0.x the public API and binary layout may change. Rebuild consumers
when upgrading and use the same revision for processes sharing signal
storage. Review the [changelog](CHANGELOG.md) before changing the pin.

## Build and test

CMake fetches a pinned
revision of [buildingcpp/include](https://github.com/buildingcpp/include) on first configure.

```sh
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```

For an offline build, download the [pinned include sources](https://github.com/buildingcpp/include/archive/531370628624c8764761598eac500c549fd018af.zip)
in advance. Add `-DFETCHCONTENT_SOURCE_DIR_INCLUDE=/path/to/unpacked/include`
to the first command, pointing at the directory containing `CMakeLists.txt`.

[Signal Tree tests](src/library/signal_tree/doc/TESTING.md) ·
[Work Contract tests](src/library/work_contract/doc/TESTING.md) ·
[Concurrency validation and recorded runs](validation/README.md) ·
[Benchmarks](CONCURRENCY.md#benchmarks) ·
[Interactive charts](https://buildingcpp.github.io/concurrency/signal_tree/) ·
[Scheduling locality research](research/scheduling_locality/README.md) ·
[MIT license](LICENSE)
