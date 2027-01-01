cmake_minimum_required(VERSION 3.21)
project(consumer LANGUAGES CXX)

add_subdirectory(../../.. concurrency)
add_executable(consumer_test ../introduction_example_test.cpp)
target_link_libraries(consumer_test PRIVATE bcpp::concurrency)
