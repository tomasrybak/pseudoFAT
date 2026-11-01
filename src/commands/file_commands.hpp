#pragma once

#include "commands/command.hpp"

/**
 * incp <host_path> <path>: copies a file from the host into the filesystem,
 * e.g. "incp /home/user/file.txt /docs/new.txt".
 */
void cmd_incp(Context& ctx, const Args& args);
