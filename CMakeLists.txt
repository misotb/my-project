cmake_minimum_required(VERSION 3.16)
project(jilog LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ENABLE_SANITIZERS "Enable ASan+UBSan (and TSan off by default)" OFF)
option(ENABLE_TSAN "Enable TSan (separate build)" OFF)

add_library(jilog
    src/node.cpp
    src/reader.cpp
    src/writer.cpp
)
target_include_directories(jilog PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(jilog PUBLIC cxx_std_20)

if (MSVC)
    target_compile_options(jilog PRIVATE /W4)
else()
    target_compile_options(jilog PRIVATE -Wall -Wextra -Wpedantic)
endif()

if (ENABLE_SANITIZERS)
    if (MSVC)
        message(WARNING "Sanitizers option is configured for GCC/Clang")
    else()
        target_compile_options(jilog PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(jilog PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    endif()
endif()

if (ENABLE_TSAN)
    if (NOT MSVC)
        target_compile_options(jilog PUBLIC -fsanitize=thread -fno-omit-frame-pointer)
        target_link_options(jilog PUBLIC -fsanitize=thread -fno-omit-frame-pointer)
    endif()
endif()

include(CTest)
if (BUILD_TESTING)
    add_subdirectory(tests)
endif()
