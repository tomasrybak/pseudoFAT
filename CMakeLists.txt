cmake_minimum_required(VERSION 3.20)
project(ZOS_SW CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(zos_fs
        src/main.cpp
)

# Extra compiler warnings catch many bugs early.
target_compile_options(zos_fs PRIVATE -Wall -Wextra -Wpedantic)
