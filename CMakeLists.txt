cmake_minimum_required(VERSION 3.20)
project(ZOS_SW CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(zos_fs
        src/main.cpp
        src/fs/filesystem.cpp
        src/fs/fs_storage.cpp
        src/fs/fs_paths.cpp
        src/fs/fs_dir_ops.cpp
        src/fs/directory.cpp
        src/fs/name.cpp
        src/shell/size_parser.cpp
        src/shell/tokenizer.cpp
        src/shell/shell.cpp
        src/commands/system_commands.cpp
        src/commands/dir_commands.cpp
)

# Includes are relative to src/, e.g. "fs/filesystem.hpp".
target_include_directories(zos_fs PRIVATE src)

target_compile_options(zos_fs PRIVATE -Wall -Wextra -Wpedantic)
