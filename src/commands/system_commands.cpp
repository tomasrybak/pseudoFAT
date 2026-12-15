#include "commands/system_commands.hpp"

#include <iostream>
#include <optional>

#include "fs/filesystem.hpp"
#include "shell/size_parser.hpp"

void cmd_format(Context& ctx, const Args& args) {
    const std::optional<int64_t> size = parse_size(args[0]);
    if (!size) {
        std::cout << to_message(Result::InvalidArgument) << "\n";
        return;
    }
    std::cout << to_message(ctx.fs.format(*size)) << "\n";
}

void cmd_exit(Context& ctx, const Args& /*args*/) {
    ctx.running = false;
}
