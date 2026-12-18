cmake_minimum_required(VERSION 3.16)

include(FetchContent)

# No network fetch is allowed by course rules on clean machine.
# Use a local vendored doctest header if present, else provide a tiny fallback.
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/doctest.h")
    add_library(doctest INTERFACE)
    target_include_directories(doctest INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(doctest INTERFACE JILOG_USE_DOCTEST=1)
else()
    add_library(doctest INTERFACE)
    target_include_directories(doctest INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
endif()

add_executable(unit_tests
    test_main.cpp
    test_node.cpp
    test_reader.cpp
    test_writer.cpp
    test_control.cpp
    test_golden.cpp
    test_mandatory.cpp
    test_fuzz.cpp
)

target_link_libraries(unit_tests PRIVATE jilog doctest)
target_compile_features(unit_tests PRIVATE cxx_std_20)

if (MSVC)
    target_compile_options(unit_tests PRIVATE /W4)
else()
    target_compile_options(unit_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_test(NAME unit_tests COMMAND unit_tests)
