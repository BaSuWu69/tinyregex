cmake_minimum_required(VERSION 3.14)
project(tinyregex CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(MSVC)
  add_compile_options(/W4)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(tinyregex src/tinyregex.cpp)
target_include_directories(tinyregex PUBLIC include)

add_executable(tre src/main.cpp)
target_link_libraries(tre tinyregex)

add_executable(tre_tests tests/test_main.cpp)
target_link_libraries(tre_tests tinyregex)

add_executable(tre_bench bench/bench.cpp)
target_link_libraries(tre_bench tinyregex)

enable_testing()
add_test(NAME unit COMMAND tre_tests)
