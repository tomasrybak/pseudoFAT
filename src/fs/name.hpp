#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

/**
 * Longest base name and extension of an 8.3 item name.
 */
constexpr std::size_t NAME_BASE_MAX = 8;
constexpr std::size_t NAME_EXT_MAX  = 3;

/**
 * Checks whether `name` can be stored as a user-created item: a base of
 * 1-8 characters, optionally followed by a dot and an extension of 1-3
 * characters. Allowed characters are ASCII letters, digits, '_' and '-'.
 *
 * @param name a single item name, not a path
 * @return true if valid; "." and ".." are rejected, they exist only as
 *         directory self/parent links
 */
bool is_valid_name(std::string_view name);

/**
 * Splits a path into its components. Empty components are skipped, so
 * "/a//b/" gives {"a", "b"}, as on Linux. Whether the path is absolute or
 * ends with '/' is checked by the caller.
 *
 * @param path absolute or relative path
 * @return views into `path`, valid as long as `path` is
 */
std::vector<std::string_view> split_path(std::string_view path);
