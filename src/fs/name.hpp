#pragma once

#include <cstddef>
#include <string_view>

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
