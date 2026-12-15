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

    // Renaming onto the disk file would replace it under the running
    // program: later writes go to the unlinked old file and the next start
    // finds no filesystem. Compared by device and inode, so links are caught
    // too; a target that does not exist yet sets the error and is not the disk.
    std::error_code same_error;
    if (std::filesystem::equivalent(host_path, ctx.fs.disk_path(), same_error)) {
        std::cout << to_message(Result::InvalidArgument) << "\n";
        return;
    }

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

void cmd_cp(Context& ctx, const Args& args) {
    const Result result = ctx.fs.copy_file(args[0], args[1]);
    std::cout << to_message(result) << "\n";
}

void cmd_mv(Context& ctx, const Args& args) {
    const Result result = ctx.fs.move_file(args[0], args[1]);
    std::cout << to_message(result) << "\n";
}

void cmd_cat(Context& ctx, const Args& args) {
    const Result result = ctx.fs.read_file(args[0], std::cout);
    if (result == Result::Ok) {
        std::cout << "\n";
    } else {
        std::cout << to_message(result) << "\n";
    }
}

void cmd_info(Context& ctx, const Args& args) {
    DirectoryItem item{};
    std::vector<int32_t> clusters;
    const Result result = ctx.fs.info(args[0], item, clusters);
    if (result != Result::Ok) {
        std::cout << to_message(result) << "\n";
        return;
    }

    if (item.is_file) {
        std::cout << args[0] << " - file - size: " << item.size
                  << " B - clusters: ";
    } else {
        std::cout << args[0] << " - dir - cluster: ";
    }

    if (clusters.empty()) {
        std::cout << "none";
    }
    for (std::size_t i = 0; i < clusters.size(); i++) {
        if (i > 0) {
            std::cout << ',';
        }
        std::cout << clusters[i];
    }
    std::cout << "\n";
}

void cmd_rm(Context& ctx, const Args& args) {
    std::cout << to_message(ctx.fs.remove_file(args[0])) << "\n";
}

void cmd_defrag(Context& ctx, const Args& args) {
    std::cout << to_message(ctx.fs.defrag_file(args[0])) << "\n";
}
