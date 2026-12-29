cmake_minimum_required(VERSION 3.21)
project(consumer LANGUAGES CXX)

add_subdirectory(../../.. concurrency)
add_executable(consumer ../introduction_example_test.cpp)
target_compile_definitions(consumer PRIVATE BCPP_CONCURRENCY_POLLING_ONLY)
target_link_libraries(consumer PRIVATE bcpp::concurrency)
