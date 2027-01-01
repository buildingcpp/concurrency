add_executable(scheduling_locality_benchmark benchmark/main.cpp benchmark/cycles.cpp)
target_link_libraries(scheduling_locality_benchmark PRIVATE bcpp::work_contract benchmark_cpu_affinity)

add_executable(scheduling_delay_benchmark benchmark/delay.cpp benchmark/cycles.cpp)
target_link_libraries(scheduling_delay_benchmark PRIVATE bcpp::work_contract benchmark_cpu_affinity)

if (SIGNAL_TREE_BUILD_BENCHMARK)
    target_compile_definitions(scheduling_locality_benchmark PRIVATE LOCALITY_QUEUE_CONTROLS)
    target_include_directories(scheduling_locality_benchmark PRIVATE
        ${concurrentqueue_SOURCE_DIR}
        ${lockfree_SOURCE_DIR}/include
    )
    target_link_libraries(scheduling_locality_benchmark PRIVATE tbb)
endif()

if (SIGNAL_TREE_BUILD_TESTS OR WORK_CONTRACT_BUILD_TESTS)
    add_test(NAME scheduling_locality_layouts_test COMMAND scheduling_locality_benchmark --check)
    add_executable(scheduling_delay_test benchmark/delay_test.cpp)
    target_link_libraries(scheduling_delay_test PRIVATE bcpp::signal_tree)
    add_test(NAME scheduling_delay_test COMMAND scheduling_delay_test)
endif()
