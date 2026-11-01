#include "commands/file_commands.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <system_error>

#include "fs/filesystem.hpp"

/*
 * Only a regular file is accepted: opening a directory as a stream does not
 * fail on every system, the error would show up only at the first read.
 */
void cmd_incp(Context& ctx, const Args& args) {
    const std::filesystem::path host_path = args[0];

    std::error_code error;
    if (!std::filesystem::is_regular_file(host_path, error)) {
        std::cout << to_message(Result::FileNotFound) << "\n";
        return;
    }
    const std::uintmax_t size = std::filesystem::file_size(host_path, error);
    std::ifstream source(host_path, std::ios::binary);
    if (error || !source) {
        std::cout << to_message(Result::FileNotFound) << "\n";
        return;
    }

    const Result result =
        ctx.fs.create_file(args[1], source, static_cast<int64_t>(size));
    std::cout << to_message(result) << "\n";
}
