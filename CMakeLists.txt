cmake_minimum_required(VERSION 3.16)
project(jilog LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ENABLE_SANITIZERS "Enable ASan/UBSan" OFF)

add_library(jilog
    src/node.cpp
    src/reader.cpp
    src/writer.cpp
)
target_include_directories(jilog PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(jilog PRIVATE -Wall -Wextra -Wpedantic)

if(ENABLE_SANITIZERS)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(jilog PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(jilog PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    endif()
endif()

include(CTest)
enable_testing()

add_executable(unit_tests
    tests/main.cpp
    tests/test_reader.cpp
    tests/test_writer.cpp
    tests/test_node.cpp
    tests/test_control.cpp
    tests/test_fuzz.cpp
    tests/test_more.cpp
)
target_link_libraries(unit_tests PRIVATE jilog)
target_compile_options(unit_tests PRIVATE -Wall -Wextra -Wpedantic)

if(ENABLE_SANITIZERS)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(unit_tests PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(unit_tests PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    endif()
endif()

add_test(NAME unit_tests COMMAND unit_tests)
