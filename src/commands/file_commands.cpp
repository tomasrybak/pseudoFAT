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

/*
 * An existing host file is replaced only after a complete copy: data goes to
 * "<target>.tmp" and rename (atomic within one filesystem) swaps it in, so a
 * failed outcp never damages the old file. Unlike cp, which overwrites in place.
 */
void cmd_outcp(Context& ctx, const Args& args) {
    const std::filesystem::path host_path = args[1];
    std::filesystem::path temp_path = host_path;
    temp_path += ".tmp";

    std::ofstream target(temp_path, std::ios::binary);
    if (!target) {
        std::cout << to_message(Result::PathNotFound) << "\n";
        return;
    }

    Result result = ctx.fs.read_file(args[0], target);
    target.close();
    // ofstream is buffered: a full host disk may show up only on close().
    if (result == Result::Ok && !target) {
        result = Result::IoError;
    }

    std::error_code error;
    if (result == Result::Ok) {
        std::filesystem::rename(temp_path, host_path, error);
        if (error) {
            result = Result::IoError;
        }
    }
    if (result != Result::Ok) {
        std::filesystem::remove(temp_path, error);
    }
    std::cout << to_message(result) << "\n";
}

void cmd_cat(Context& ctx, const Args& args) {
    Result result = ctx.fs.read_file(args[0], std::cout);
    if (result == Result::Ok) {
        std::cout << "\n";
    } else {
        std::cout << to_message(result) << "\n";
    }
}
