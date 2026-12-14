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

    /**
     * Runs a script of commands, one per line, echoing each line. A failed
     * command does not stop the script. Prints OK at the end; FILE NOT FOUND
     * if the script is not a readable regular file (nothing runs);
     * TOO MANY NESTED LOADS beyond 8 nested scripts. After `exit` in the
     * script nothing more is printed and the program ends.
     *
     * @param path path of the script on the host
     */
    void run_script(const std::string& path);

    Context                        ctx_;
    std::map<std::string, Command> commands_;
    int                            load_depth_ = 0;   // scripts currently running
};
