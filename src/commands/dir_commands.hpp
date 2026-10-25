#pragma once

#include "commands/command.hpp"

/**
 * mkdir <path>: creates an empty directory, e.g. "mkdir /docs/new".
 */
void cmd_mkdir(Context& ctx, const Args& args);

/**
 * rmdir <path>: removes an empty directory, e.g. "rmdir /docs/old".
 */
void cmd_rmdir(Context& ctx, const Args& args);
