#pragma once

#include "commands/command.hpp"

/**
 * format <size>: creates an empty filesystem, e.g. "format 600MB".
 */
void cmd_format(Context& ctx, const Args& args);

/**
 * exit: stops the shell.
 */
void cmd_exit(Context& ctx, const Args& args);
