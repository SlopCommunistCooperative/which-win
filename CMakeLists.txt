cmake_minimum_required(VERSION 3.16)

project(which
    VERSION 1.0.0
    DESCRIPTION "A Windows 'which' command to locate executables on the PATH"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Place the built binary in a predictable location.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

include(FetchContent)

# Command-line argument parser (header-only, MIT licensed).
FetchContent_Declare(
    argparse
    GIT_REPOSITORY https://github.com/p-ranav/argparse.git
    GIT_TAG        v3.1
)
FetchContent_MakeAvailable(argparse)

add_executable(which src/main.cpp)
target_link_libraries(which PRIVATE argparse)

if(MSVC)
    target_compile_options(which PRIVATE /W4 /utf-8)
else()
    target_compile_options(which PRIVATE -Wall -Wextra -Wpedantic)
endif()
