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

/**
 * ls [path]: lists a directory, the current one without an argument.
 * Prints "FILE: name" or "DIR: name" per item; nothing for an empty one.
 */
void cmd_ls(Context& ctx, const Args& args);

/**
 * pwd: prints the absolute path of the current directory, e.g. "/a/b".
 */
void cmd_pwd(Context& ctx, const Args& args);
