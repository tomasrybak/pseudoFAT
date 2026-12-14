#include "shell/shell.hpp"

#include <iostream>

#include "commands/dir_commands.hpp"
#include "commands/file_commands.hpp"
#include "commands/system_commands.hpp"
#include "fs/filesystem.hpp"
#include "shell/tokenizer.hpp"

namespace {

/**
 * Shell-level errors. Not defined by the assignment, which guarantees valid
 * command names and argument counts; kept for robustness.
 */
constexpr const char* UNKNOWN_COMMAND = "UNKNOWN COMMAND";
constexpr const char* NOT_FORMATTED = "FILESYSTEM NOT FORMATTED";

}  // namespace

Shell::Shell(FileSystem& fs)
    : ctx_{fs},
      commands_{
          // name       handler       min max needs_formatted
          {"format", {cmd_format,  1,  1,  false}},
          {"exit",   {cmd_exit,    0,  0,  false}},
          {"mkdir",  {cmd_mkdir,   1,  1,  true}},
          {"rmdir",  {cmd_rmdir,   1,  1,  true}},
          {"ls",     {cmd_ls,      0,  1,  true}},
          {"cd",     {cmd_cd,      1,  1,  true}},
          {"pwd",    {cmd_pwd,     0,  0,  true}},
          {"incp",   {cmd_incp,    2,  2,  true}},
          {"outcp",  {cmd_outcp,   2,  2,  true}},
          {"cp",     {cmd_cp,      2,  2,  true}},
          {"mv",     {cmd_mv,      2,  2,  true}},
          {"cat",    {cmd_cat,     1,  1,  true}},
          {"info",   {cmd_info,    1,  1,  true}},
          {"rm",     {cmd_rm,      1,  1,  true}},
      } {}

void Shell::run(std::istream& in, bool interactive) {
    std::string line;
    while (ctx_.running) {
        if (interactive) {
            if (ctx_.fs.is_formatted()) {
                std::cout << ctx_.fs.cwd_path();
            }
            std::cout << "> " << std::flush;
        }
        if (!std::getline(in, line)) {
            break;
        }
        execute(tokenize(line));
    }
}

void Shell::execute(const std::vector<std::string>& tokens) {
    if (tokens.empty()) {
        return;
    }

    const auto it = commands_.find(tokens[0]);
    if (it == commands_.end()) {
        std::cout << UNKNOWN_COMMAND << "\n";
        return;
    }
    const Command& command = it->second;

    const Args args(tokens.begin() + 1, tokens.end());
    if (args.size() < command.min_args || args.size() > command.max_args) {
        std::cout << INVALID_ARGUMENTS << "\n";
        return;
    }
    if (command.needs_formatted && !ctx_.fs.is_formatted()) {
        std::cout << NOT_FORMATTED << "\n";
        return;
    }

    command.handler(ctx_, args);
}
