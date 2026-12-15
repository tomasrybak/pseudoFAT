#pragma once

#include <cstddef>
#include <string>
#include <vector>

class FileSystem;

/**
 * Printed when a command gets fewer or more arguments than its table entry
 * allows, e.g. "cp a". Not defined by the assignment, which guarantees
 * the right argument count.
 */
constexpr const char* WRONG_ARGUMENT_COUNT = "WRONG ARGUMENT COUNT";

/**
 * Command arguments without the command name: "format 20MB" -> {"20MB"}.
 */
using Args = std::vector<std::string>;

/**
 * State a command handler may read or change.
 */
struct Context {
    FileSystem& fs;
    bool running = true;   // cleared by `exit` to stop the shell loop
};

/**
 * Signature of a command handler. Handlers print their own output: on
 * success some commands print data (ls, cat, pwd), others just OK.
 */
using Handler = void (*)(Context& ctx, const Args& args);

/**
 * One entry of the shell's command table.
 */
struct Command {
    Handler     handler;
    std::size_t min_args;          // the shell checks the count before calling
    std::size_t max_args;
    bool        needs_formatted;   // false only for commands usable before format
};
