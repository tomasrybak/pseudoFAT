#pragma once

#include <istream>
#include <map>
#include <string>

#include "commands/command.hpp"

// Reads command lines, checks them against the command table and dispatches
// them to handlers. Knows nothing about what the commands do.
class Shell {
public:
    explicit Shell(FileSystem& fs);

    // Executes commands from `in` until `exit` or end of input. Shows a
    // prompt only when `interactive` (not for `load` scripts).
    void run(std::istream& in, bool interactive);

private:
    // Runs one tokenized line. Rejects unknown commands, a wrong number of
    // arguments and commands that need a formatted filesystem.
    void execute(const std::vector<std::string>& tokens);

    Context                        ctx_;
    std::map<std::string, Command> commands_;
};
