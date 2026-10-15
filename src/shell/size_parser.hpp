#pragma once

#include <cstdint>
#include <optional>
#include <string>

/**
 * Parses a disk size argument: "600MB", "512KB", "1GB" or a plain "600"
 * (= MB). Units are binary (1 MB = 1024 * 1024 B) and case-insensitive.
 * Only the syntax is checked; limits are up to the caller.
 *
 * @param text the size argument as typed
 * @return size in bytes, or nullopt if the text is not a size; values too
 *         large to represent are clamped to INT64_MAX, so the caller
 *         rejects them as out of range instead of as a syntax error
 */
std::optional<int64_t> parse_size(const std::string& text);
