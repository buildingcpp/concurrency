cmake_minimum_required(VERSION 3.21)

project(concurrency VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SIGNAL_TREE_BUILD_BENCHMARK "build signal tree benchmarks" OFF)
option(CONCURRENCY_BUILD_LOCALITY "build scheduling locality experiments" OFF)
option(SIGNAL_TREE_BUILD_TESTS "build signal tree tests" ${PROJECT_IS_TOP_LEVEL})
option(WORK_CONTRACT_BUILD_BENCHMARK "build work contract throughput benchmark" OFF)
option(WORK_CONTRACT_BUILD_EXAMPLES "build work contract examples" ${PROJECT_IS_TOP_LEVEL})
option(WORK_CONTRACT_BUILD_TESTS "build work contract tests" ${PROJECT_IS_TOP_LEVEL})

if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

message("Build Type = ${CMAKE_BUILD_TYPE}")

include(FetchContent)

if (NOT TARGET include)
    FetchContent_Declare(
        include
        GIT_REPOSITORY https://github.com/buildingcpp/include.git
        GIT_TAG 37eb6ee39e8804b4facf3bf8b9731482a74a95b7
    )
    FetchContent_MakeAvailable(include)
endif()

if (SIGNAL_TREE_BUILD_TESTS OR WORK_CONTRACT_BUILD_TESTS)
    enable_testing()
endif()

if (NOT TARGET system)
    if (PROJECT_IS_TOP_LEVEL AND SIGNAL_TREE_BUILD_TESTS)
        set(SYSTEM_BUILD_TESTS ON)
    endif()
    FetchContent_Declare(
        system
        GIT_REPOSITORY https://github.com/buildingcpp/system.git
        GIT_TAG e3764a1aacbef374ab5b53a5b6605bcf669cbd5a
    )
    FetchContent_MakeAvailable(system)
endif()

if (SIGNAL_TREE_BUILD_BENCHMARK)
    set(TBB_TEST OFF CACHE BOOL "" FORCE)
    set(TBB_EXAMPLES OFF CACHE BOOL "" FORCE)
    option(TBB_STRICT "Treat oneTBB warnings as errors" OFF)

    FetchContent_Declare(
        oneTBB
        GIT_REPOSITORY https://github.com/uxlfoundation/oneTBB.git
        GIT_TAG 0c0ff192a2304e114bc9e6557582dfba101360ff # v2022.0.0
    )
    FetchContent_Declare(
        fmt
        GIT_REPOSITORY https://github.com/fmtlib/fmt.git
        GIT_TAG 6dac6cad052d6593f5fa07529d912f3bd0d6bb11
    )
    FetchContent_Declare(
        concurrentqueue
        GIT_REPOSITORY https://github.com/cameron314/concurrentqueue.git
        GIT_TAG 1e2def448e43fb3362123ab5ff039c39e1ba5cfd
    )
    FetchContent_Declare(
        lockfree
        GIT_REPOSITORY https://github.com/boostorg/lockfree.git
        GIT_TAG 9a06cd191f3226d4b77a1bc304df991ab470246f
    )

    FetchContent_MakeAvailable(oneTBB fmt concurrentqueue lockfree)
endif()

find_package(Threads REQUIRED)

set(_concurrency_dir ${CMAKE_CURRENT_SOURCE_DIR} CACHE STRING "")
set(_signal_tree_dir ${CMAKE_CURRENT_SOURCE_DIR} CACHE STRING "")
set(_work_contract_dir ${CMAKE_CURRENT_SOURCE_DIR} CACHE STRING "")

# Keep Concurrency's compiler options out of fetched dependencies.
add_compile_options(-Wall $<$<CONFIG:Release>:-g>)

add_subdirectory(src)

if (CONCURRENCY_BUILD_LOCALITY)
    add_subdirectory(research/scheduling_locality)
endif()
