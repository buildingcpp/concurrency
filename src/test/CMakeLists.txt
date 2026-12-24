if (WORK_CONTRACT_BUILD_TESTS)
    foreach(target IN ITEMS
        work_contract_test
        generation_test
        api_test
        lifecycle_test
        concurrency_api_test
        blocking_test
        introduction_example_test
    )
        add_executable(${target} ${target}.cpp)
        target_link_libraries(${target} PRIVATE bcpp::work_contract)
        add_test(NAME ${target} COMMAND ${target})
        set_tests_properties(${target} PROPERTIES TIMEOUT 300)
    endforeach()
endif()

if (SIGNAL_TREE_BUILD_TESTS)
    add_subdirectory(signal_tree)
endif()
