#include "shell/shell.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <system_error>

#include "commands/dir_commands.hpp"
#include "commands/file_commands.hpp"
#include "commands/system_commands.hpp"
#include "fs/filesystem.hpp"
#include "fs/result.hpp"
#include "shell/tokenizer.hpp"

namespace {

/**
 * Shell-level errors. Not defined by the assignment, which guarantees valid
 * command names and argument counts; kept for robustness.
 */
constexpr const char* UNKNOWN_COMMAND = "UNKNOWN COMMAND";
constexpr const char* NOT_FORMATTED = "FILESYSTEM NOT FORMATTED";
constexpr const char* LOAD_TOO_DEEP = "TOO MANY NESTED LOADS";

/**
 * `load` is a shell builtin: it feeds lines back into the shell, which a
 * handler cannot reach, so execute() dispatches it by this name.
 */
constexpr const char* LOAD_COMMAND = "load";

/**
 * Nesting limit for `load`. Scripts may load other scripts (e.g. a test
 * suite of several files); the limit stops a script that loads itself
 * before the recursion exhausts the stack.
 */
constexpr int MAX_LOAD_DEPTH = 8;

/**
 * Marks echoed script lines, which the assignment does not require, so they
 * are not mistaken for command output.
 */
constexpr const char* SCRIPT_ECHO_PREFIX = "[load] ";

/**
 * Prints the prompt: the current path once formatted, then "> ".
 *
 * @param fs filesystem whose current path is shown
 */
void print_prompt(const FileSystem& fs) {
    if (fs.is_formatted()) {
        std::cout << fs.cwd_path();
    }
    std::cout << "> ";
}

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
          {"defrag", {cmd_defrag,  1,  1,  true}},
          // No handler: execute() runs load itself. Not needs_formatted,
          // so a script may start with format.
          {LOAD_COMMAND, {nullptr,   1,  1,  false}},
      } {}

void Shell::run(std::istream& in, bool interactive) {
    std::string line;
    while (ctx_.running) {
        if (interactive) {
            print_prompt(ctx_.fs);
            std::cout << std::flush;
        }
        if (!std::getline(in, line)) {
            break;
        }
        const std::vector<std::string> tokens = tokenize(line);
        // A script line is echoed like typed input, so the output shows
        // which command produced which result.
        if (!interactive && !tokens.empty()) {
            std::cout << SCRIPT_ECHO_PREFIX;
            print_prompt(ctx_.fs);
            for (std::size_t i = 0; i < tokens.size(); i++) {
                std::cout << (i > 0 ? " " : "") << tokens[i];
            }
            std::cout << "\n";
        }
        execute(tokens);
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
        std::cout << WRONG_ARGUMENT_COUNT << "\n";
        return;
    }
    if (command.needs_formatted && !ctx_.fs.is_formatted()) {
        std::cout << NOT_FORMATTED << "\n";
        return;
    }

    if (tokens[0] == LOAD_COMMAND) {
        run_script(args[0]);
        return;
    }
    command.handler(ctx_, args);
}

/*
 * The script runs through the same loop as the console. `exit` clears the
 * shared running flag, so it ends every nested level and the program, as
 * typed; the final OK is then skipped.
 */
void Shell::run_script(const std::string& path) {
    if (load_depth_ >= MAX_LOAD_DEPTH) {
        std::cout << LOAD_TOO_DEEP << "\n";
        return;
    }
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) {
        std::cout << to_message(Result::FileNotFound) << "\n";
        return;
    }
    std::ifstream script(path);
    if (!script) {
        std::cout << to_message(Result::FileNotFound) << "\n";
        return;
    }

    load_depth_++;
    run(script, false);
    load_depth_--;
    if (ctx_.running) {
        std::cout << to_message(Result::Ok) << "\n";
    }
}
