#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "structures.hpp"

/**
 * Builds the content of an empty directory cluster. Shared by `format`
 * (root) and `init_dir`, so every directory starts out the same.
 *
 * @param cluster_size size of the cluster in bytes
 * @param self         cluster of the directory, target of `.`
 * @param parent       cluster of its parent, target of `..`
 * @return zeroed cluster with `.` and `..` in the first two slots
 */
std::vector<char> make_dir_cluster(int32_t cluster_size, int32_t self,
                                   int32_t parent);

/**
 * Reads the name stored in an item. Bounded by the field size, so a
 * corrupted name without '\0' cannot run past the item.
 *
 * @param item directory entry
 * @return view of the name; empty for a free slot
 */
std::string_view item_name(const DirectoryItem& item);

/**
 * Finds a used item by name (case-sensitive).
 *
 * @param items all slots of a directory
 * @param name  name to look for
 * @return slot of the item, or nullopt if there is none
 */
std::optional<std::size_t> find_entry(const std::vector<DirectoryItem>& items,
                                      std::string_view name);

/**
 * Finds the first free slot of a directory.
 *
 * @param items all slots of a directory
 * @return slot index, or nullopt if the directory is full
 */
std::optional<std::size_t> find_free_slot(const std::vector<DirectoryItem>& items);
