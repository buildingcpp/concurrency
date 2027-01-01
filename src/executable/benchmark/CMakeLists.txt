# Work Contract throughput benchmark.

add_executable(work_contract_benchmark
    ./main.cpp
)

add_library(benchmark_options INTERFACE)
target_compile_options(benchmark_options INTERFACE -O3)
if (NOT CMAKE_CROSSCOMPILING AND NOT CMAKE_OSX_ARCHITECTURES)
    include(CheckCXXCompilerFlag)
    check_cxx_compiler_flag("-march=native" BCPP_HAS_MARCH_NATIVE)
    if (BCPP_HAS_MARCH_NATIVE)
        target_compile_options(benchmark_options INTERFACE -march=native)
    endif()
endif()

target_link_libraries(work_contract_benchmark
PRIVATE
    bcpp::work_contract
    benchmark_options
    benchmark_cpu_affinity
)


# ---------------------------------------------------------------------------
# Optional: the same benchmark built against a frozen snapshot of the
# pre-rewrite work_contract (+ its vendored signal_tree), so the two can be run
# side by side.  Guarded because it compiles a copy of the old library.
# ---------------------------------------------------------------------------
# This historical Linux snapshot is the comparison target for the recorded runs.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/baseline/main_baseline.cpp)

    add_executable(work_contract_baseline_benchmark
        ./baseline/main_baseline.cpp
        ./baseline/vendor/library/work_contract/work_contract_group.cpp
        ./baseline/vendor/library/work_contract/work_contract_this.cpp
    )

    # NB: deliberately does *not* include the new signal_tree dependency; the
    # baseline resolves <include/signal_tree.h> from its own frozen vendor tree.
    target_include_directories(work_contract_baseline_benchmark
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/baseline/vendor
        ${_include_dir}/src
    )

    target_link_libraries(work_contract_baseline_benchmark
    PRIVATE
        Threads::Threads
        benchmark_options
        benchmark_cpu_affinity
    )

endif()
