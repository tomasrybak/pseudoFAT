#pragma once

#include "commands/command.hpp"

/**
 * incp <host_path> <path>: copies a file from the host into the filesystem,
 * e.g. "incp /home/user/file.txt /docs/new.txt".
 */
void cmd_incp(Context& ctx, const Args& args);

/**
 * outcp <path> <host_path>: copies a file from the filesystem to the host,
 * e.g. "outcp /docs/new.txt /home/user/file.txt".
 */
void cmd_outcp(Context& ctx, const Args& args);

/**
 * cp <source> <target>: copies a file; the target is the full path of the
 * new file including its name, e.g. "cp /docs/new.txt /docs/new2.txt".
 */
void cmd_cp(Context& ctx, const Args& args);

/**
 * mv <source> <target>: moves a file; the target is the full path of the
 * new file including its name, e.g. "mv /docs/new.txt /docs/new2.txt".
 */
void cmd_mv(Context& ctx, const Args& args);

/**
 * cat <path>: prints the contents of a file, e.g. "cat /docs/new.txt".
 */
void cmd_cat(Context& ctx, const Args& args);

/**
 * info <path>: prints the type, size and clusters of a file or directory,
 * e.g. "info /docs/new.txt".
 */
void cmd_info(Context& ctx, const Args& args);

/**
 * rm <path>: removes a file (not a directory, see rmdir),
 * e.g. "rm /docs/new.txt".
 */
void cmd_rm(Context& ctx, const Args& args);

/**
 * defrag <path>: stores a file's data in adjacent clusters; a file that
 * already is contiguous is left as it is, e.g. "defrag /docs/new.txt".
 */
void cmd_defrag(Context& ctx, const Args& args);
