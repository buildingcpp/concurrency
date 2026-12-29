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

# Let the build configuration choose the optimization level, including for sanitizers.
add_compile_options(-Wall $<$<CONFIG:Release>:-g>)

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

message("Build Type = ${CMAKE_BUILD_TYPE}")

include(FetchContent)

if (NOT TARGET include)
    FetchContent_Declare(
        include
        GIT_REPOSITORY https://github.com/buildingcpp/include.git
        GIT_TAG 531370628624c8764761598eac500c549fd018af
    )
    FetchContent_MakeAvailable(include)
endif()

if (SIGNAL_TREE_BUILD_BENCHMARK)
    set(TBB_TEST OFF CACHE BOOL "" FORCE)
    set(TBB_EXAMPLES OFF CACHE BOOL "" FORCE)
    option(TBB_STRICT "Treat oneTBB warnings as errors" OFF)

    # buildingcpp/system loads its dependency helper from this directory.
    FetchContent_Declare(
        scripts
        GIT_REPOSITORY https://github.com/buildingcpp/scripts.git
        GIT_TAG 7a6f864cf51debb31a151483d7c5167e84de8663
        SOURCE_DIR "${CMAKE_BINARY_DIR}/scripts-src"
    )
    FetchContent_Declare(
        system
        GIT_REPOSITORY https://github.com/buildingcpp/system.git
        GIT_TAG bb35a78529c744fc4b1d1890a12d7a51b445be2c
    )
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

    FetchContent_MakeAvailable(system oneTBB fmt concurrentqueue lockfree)
endif()

find_package(Threads REQUIRED)

set(_concurrency_dir ${CMAKE_CURRENT_SOURCE_DIR} CACHE STRING "")
set(_signal_tree_dir ${CMAKE_CURRENT_SOURCE_DIR} CACHE STRING "")
set(_work_contract_dir ${CMAKE_CURRENT_SOURCE_DIR} CACHE STRING "")

if (SIGNAL_TREE_BUILD_TESTS OR WORK_CONTRACT_BUILD_TESTS)
    enable_testing()
endif()

add_subdirectory(src)

if (CONCURRENCY_BUILD_LOCALITY)
    add_subdirectory(research/scheduling_locality)
endif()
