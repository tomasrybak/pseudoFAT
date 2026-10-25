#include "commands/dir_commands.hpp"

#include <iostream>

#include "fs/filesystem.hpp"

void cmd_mkdir(Context& ctx, const Args& args) {
    std::cout << to_message(ctx.fs.mkdir(args[0])) << "\n";
}

void cmd_rmdir(Context& ctx, const Args& args) {
    std::cout << to_message(ctx.fs.rmdir(args[0])) << "\n";
}
