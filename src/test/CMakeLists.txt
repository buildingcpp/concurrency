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

if (WORK_CONTRACT_BUILD_TESTS AND SIGNAL_TREE_BUILD_TESTS)
    add_executable(signal_and_contract_test signal_and_contract_test.cpp)
    target_link_libraries(signal_and_contract_test PRIVATE bcpp::concurrency)
    add_test(NAME signal_and_contract_test COMMAND signal_and_contract_test)
    set_tests_properties(signal_and_contract_test PROPERTIES TIMEOUT 120)

    math(EXPR overnight_seconds "8 * 60 * 60")
    add_custom_target(overnight_signal_and_contract_test
        COMMAND signal_and_contract_test ${overnight_seconds}
        USES_TERMINAL
        VERBATIM
    )
endif()
