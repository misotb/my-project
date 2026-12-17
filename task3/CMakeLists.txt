cmake_minimum_required(VERSION 3.16)
project(wavebench LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(ENABLE_SANITIZERS "OFF" CACHE STRING "OFF, ASAN or TSAN")
set_property(CACHE ENABLE_SANITIZERS PROPERTY STRINGS OFF ASAN TSAN)

find_package(Threads REQUIRED)

add_library(wavebench src/wavebench.cpp)
target_include_directories(wavebench PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(wavebench PUBLIC Threads::Threads)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(wavebench PUBLIC -ffp-contract=off -Wall -Wextra -Wpedantic)
endif()

if(ENABLE_SANITIZERS STREQUAL "ASAN")
  target_compile_options(wavebench PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
  target_link_options(wavebench PUBLIC -fsanitize=address,undefined)
elseif(ENABLE_SANITIZERS STREQUAL "TSAN")
  target_compile_options(wavebench PUBLIC -fsanitize=thread -fno-omit-frame-pointer)
  target_link_options(wavebench PUBLIC -fsanitize=thread)
elseif(NOT ENABLE_SANITIZERS STREQUAL "OFF")
  message(FATAL_ERROR "ENABLE_SANITIZERS must be OFF, ASAN or TSAN")
endif()

enable_testing()

add_executable(unit_tests tests/test_wavebench.cpp)
target_link_libraries(unit_tests PRIVATE wavebench)
add_test(NAME unit_tests COMMAND unit_tests)
