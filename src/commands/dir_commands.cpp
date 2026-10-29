#include "commands/dir_commands.hpp"

#include <iostream>

#include "fs/filesystem.hpp"

void cmd_mkdir(Context& ctx, const Args& args) {
    std::cout << to_message(ctx.fs.mkdir(args[0])) << "\n";
}

void cmd_rmdir(Context& ctx, const Args& args) {
    std::cout << to_message(ctx.fs.rmdir(args[0])) << "\n";
}

void cmd_ls(Context& ctx, const Args& args) {
    // "." reaches the current directory through its own entry.
    const std::string path = args.empty() ? "." : args[0];

    std::vector<DirectoryItem> items;
    const Result result = ctx.fs.ls(path, items);
    if (result != Result::Ok) {
        std::cout << to_message(result) << "\n";
        return;
    }

    for (const auto& item : items) {
        // name is NUL-terminated: an 8.3 name has at most 12 characters.
        std::cout << (item.is_file ? "FILE: " : "DIR: ") << item.name << "\n";
    }
}

void cmd_cd(Context& ctx, const Args& args) {
    std::cout << to_message(ctx.fs.cd(args[0])) << "\n";
}

void cmd_pwd(Context& ctx, const Args& /*args*/) {
    std::cout << ctx.fs.cwd_path() << "\n";
}
