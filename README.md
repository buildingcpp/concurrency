# Building C++ Concurrency

[![CI](https://github.com/buildingcpp/concurrency/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/buildingcpp/concurrency/actions/workflows/ci.yml)
[![Latest release](https://img.shields.io/github/v/release/buildingcpp/concurrency)](https://github.com/buildingcpp/concurrency/releases/latest)
[![C++20](https://img.shields.io/badge/C%2B%2B20-00599C?logo=cplusplus&logoColor=white)](#use-with-cmake)
[![Linux](https://img.shields.io/badge/Linux-333333?logo=linux&logoColor=white)](#use-with-cmake)
[![macOS 14.4+](https://img.shields.io/badge/macOS%2014.4%2B-333333?logo=apple&logoColor=white)](#use-with-cmake)

Building C++ Concurrency provides two C++20 libraries for low-latency
readiness tracking and work scheduling.

**Signal Tree** lets producers mark IDs ready and consumers select and clear
one ready ID at a time. Repeated signals for a pending ID coalesce.

**Work Contract** uses Signal Tree to schedule persistent callbacks on
application-owned threads. Invocations of a single contract never overlap.
Different contracts can run in parallel. This lets a pool of workers serve
[FIFO pipelines](src/library/work_contract/doc/INTRODUCTION.md#where-fifo-belongs)
with one producer and one consumer per queue.

| Start here | Header | CMake target |
|---|---|---|
| [Signal Tree](src/library/signal_tree/doc/README.md) | `<library/signal_tree.h>` | `bcpp::signal_tree` |
| [Work Contract](src/library/work_contract/doc/INTRODUCTION.md) | `<library/work_contract.h>` | `bcpp::work_contract` |
| [How they fit together](CONCURRENCY.md) | `<library/concurrency.h>` | `bcpp::concurrency` |

The application owns its data and synchronizes access across contracts.
Callers decide which additional safety checks justify their runtime cost.

## Polling and blocking

**Low-latency polling is the primary use case.** Workers poll continuously,
even when idle. In a typical deployment, the application pins each
latency-sensitive producer and worker to a separate physical core. Operators
disable simultaneous multithreading (SMT, including Intel Hyper-Threading)
or leave sibling hardware threads idle.

Affinity controls where a thread can run. Use
[CPU isolation](https://docs.kernel.org/admin-guide/cpu-isolation.html)
to keep unrelated work off those cores. Interrupts and kernel work can
still delay a pinned thread. Neither library requires pinning for
correctness or guarantees a maximum response time.

**Blocking mode is for general-purpose applications.** Idle workers can
sleep and share CPU time with other threads. There is no need to dedicate
cores or set thread affinity. Waking a thread adds latency.
Blocking signal sets [wake registered
selectors before publishing](src/library/signal_tree/doc/README.md#wakeup-accounting).
After publication, a selector can take the signal even if the publisher
is suspended. A pending operation can keep idle selectors yielding.

## Signal Tree beyond scheduling

In Work Contract, a ready ID identifies a contract that needs service.
In the separate [Buffer Pool](https://github.com/buildingcpp/buffer_pool)
project, it identifies a free buffer. A parent process can claim a buffer
and pass its index to a child without marking the buffer available again.
[Follow the handoff](src/library/signal_tree/doc/README.md#what-a-ready-id-means)
to see where availability tracking ends and ownership begins.

## Use with CMake

Concurrency requires a C++20 compiler, CMake 3.21 or later, and Linux or
macOS 14.4 or later. On macOS, set `CMAKE_OSX_DEPLOYMENT_TARGET` to at least
`14.4` and use an SDK that provides `<os/os_sync_wait_on_address.h>`.
The same build supports polling, in-process blocking and process-shared blocking.

Pin a release tag in your application's `CMakeLists.txt`. This example
uses `v0.3.0` and assumes that your source file is named `main.cpp`.

```cmake
cmake_minimum_required(VERSION 3.21)
project(example LANGUAGES CXX)

include(FetchContent)
FetchContent_Declare(bcpp_concurrency
    GIT_REPOSITORY https://github.com/buildingcpp/concurrency.git
    GIT_TAG refs/tags/v0.3.0
)
FetchContent_MakeAvailable(bcpp_concurrency)

add_executable(example main.cpp)
target_link_libraries(example PRIVATE bcpp::concurrency)
```

On macOS, configure the application with `-DCMAKE_OSX_DEPLOYMENT_TARGET=14.4`
or a later target.
For an existing source tree, the [consumer example](src/test/consumer/CMakeLists.txt)
uses `add_subdirectory`.

During 0.x the public API and binary layout may change. Rebuild consumers
when upgrading and use the same revision for processes sharing signal
storage. See the [v0.3.0 upgrade notes](CHANGELOG.md#upgrading-from-020)
for the new sharing type and Work Contract changes. **If upgrading from
v0.1.0, also [construct a new shared blocking state](CHANGELOG.md#upgrading-from-010).**

## Build and test

The [CI matrix](.github/workflows/ci.yml) includes Linux x86-64 (GCC and Clang),
Linux ARM64 (GCC), and macOS ARM64 (Apple Clang). It also includes Linux
sanitizer builds and a standalone CMake consumer on both operating systems.

The [v0.3.0 validation report](validation/results/2027-01-02/README.md)
records 142,910 rounds of signal accounting, message delivery and contract
reuse in eight hours. It includes the platform tests, sanitizer results
and 6,900 forced interleavings.

Applications link `bcpp::concurrency`. This revision fetches and links
[buildingcpp/include](https://github.com/buildingcpp/include) and
[buildingcpp/system](https://github.com/buildingcpp/system) automatically,
reusing targets the application already provides. To build offline,
point CMake at checkouts of the pinned revisions with
`-DFETCHCONTENT_SOURCE_DIR_INCLUDE=/path/to/include` and
`-DFETCHCONTENT_SOURCE_DIR_SYSTEM=/path/to/system`.

```sh
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```

[Signal Tree tests](src/library/signal_tree/doc/TESTING.md) ·
[Work Contract tests](src/library/work_contract/doc/TESTING.md) ·
[Concurrency validation and recorded runs](validation/README.md) ·
[Benchmarks](CONCURRENCY.md#benchmarks) ·
[Interactive charts](https://buildingcpp.github.io/concurrency/signal_tree/) ·
[Scheduling locality research](research/scheduling_locality/README.md) ·
[MIT license](LICENSE)
