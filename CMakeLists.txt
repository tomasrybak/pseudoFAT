cmake_minimum_required(VERSION 3.20)
project(ZOS_SW CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Filesystem core, linked by the shell.
add_library(zos_core STATIC
        src/fs/filesystem.cpp
        src/fs/fs_storage.cpp
        src/fs/fs_paths.cpp
        src/fs/fs_dir_ops.cpp
        src/fs/fs_file_ops.cpp
        src/fs/directory.cpp
        src/fs/name.cpp
)
# Includes are relative to src/, e.g. "fs/filesystem.hpp".
target_include_directories(zos_core PUBLIC src)
target_compile_options(zos_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(zos_fs
        src/main.cpp
        src/shell/size_parser.cpp
        src/shell/tokenizer.cpp
        src/shell/shell.cpp
        src/commands/system_commands.cpp
        src/commands/dir_commands.cpp
        src/commands/file_commands.cpp
)
target_link_libraries(zos_fs PRIVATE zos_core)
target_compile_options(zos_fs PRIVATE -Wall -Wextra -Wpedantic)
