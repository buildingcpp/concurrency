add_executable(scheduling_locality benchmark/main.cpp benchmark/cycles.cpp)
target_link_libraries(scheduling_locality PRIVATE bcpp::work_contract)

add_executable(scheduling_delay benchmark/delay.cpp benchmark/cycles.cpp)
target_link_libraries(scheduling_delay PRIVATE bcpp::work_contract)

if (SIGNAL_TREE_BUILD_BENCHMARK)
    target_compile_definitions(scheduling_locality PRIVATE LOCALITY_QUEUE_CONTROLS)
    target_include_directories(scheduling_locality PRIVATE
        ${concurrentqueue_SOURCE_DIR}
        ${lockfree_SOURCE_DIR}/include
    )
    target_link_libraries(scheduling_locality PRIVATE tbb)
endif()

if (SIGNAL_TREE_BUILD_TESTS OR WORK_CONTRACT_BUILD_TESTS)
    add_test(NAME scheduling_locality_layouts COMMAND scheduling_locality --check)
    add_executable(scheduling_delay_test benchmark/delay_test.cpp)
    target_link_libraries(scheduling_delay_test PRIVATE bcpp::signal_tree)
    add_test(NAME scheduling_delay_test COMMAND scheduling_delay_test)
endif()
