cmake_minimum_required(VERSION 3.16)
project(lablog LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ENABLE_SANITIZERS "Enable ASan/UBSan" OFF)

add_library(lablog
    src/crc32.cpp
    src/journal.cpp
    src/logger.cpp
)
target_include_directories(lablog PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(lablog PRIVATE -Wall -Wextra -Wpedantic)

if(ENABLE_SANITIZERS)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(lablog PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(lablog PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    endif()
endif()

include(CTest)
enable_testing()

add_executable(unit_tests
    tests/main.cpp
    tests/test_crc.cpp
    tests/test_control.cpp
    tests/test_basic.cpp
    tests/test_recovery.cpp
    tests/test_summary.cpp
    tests/test_eviction.cpp
    tests/test_iterator.cpp
    tests/test_model.cpp
    tests/test_crash.cpp
)
target_link_libraries(unit_tests PRIVATE lablog)
target_compile_options(unit_tests PRIVATE -Wall -Wextra -Wpedantic)

if(ENABLE_SANITIZERS)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(unit_tests PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(unit_tests PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    endif()
endif()

add_test(NAME unit_tests COMMAND unit_tests)
