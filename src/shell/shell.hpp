#pragma once

#include <istream>
#include <map>
#include <string>

#include "commands/command.hpp"

/**
 * Reads command lines, checks them against the command table and dispatches
 * them to handlers. Knows nothing about what the commands do.
 */
class Shell {
public:
    /**
     * Builds the command table.
     *
     * @param fs filesystem the commands operate on; must outlive the shell
     */
    explicit Shell(FileSystem& fs);

    /**
     * Executes commands until `exit` or end of input.
     *
     * @param in          source of command lines (console or `load` script)
     * @param interactive true to show a prompt before each line
     */
    void run(std::istream& in, bool interactive);

private:
    /**
     * Runs one tokenized line. Rejects unknown commands, a wrong number of
     * arguments and commands that need a formatted filesystem.
     *
     * @param tokens command name followed by its arguments; not empty
     */
    void execute(const std::vector<std::string>& tokens);

    Context                        ctx_;
    std::map<std::string, Command> commands_;
};
