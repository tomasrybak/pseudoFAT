#pragma once

#include "commands/command.hpp"

/**
 * mkdir <path>: creates an empty directory, e.g. "mkdir /docs/new".
 */
void cmd_mkdir(Context& ctx, const Args& args);
