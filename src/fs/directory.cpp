#include "fs/directory.hpp"

#include <algorithm>
#include <cstring>

namespace {

/**
 * Builds a `.` or `..` entry.
 *
 * @param name    DOT_NAME or DOTDOT_NAME
 * @param cluster directory the entry points to
 * @return the directory entry
 */
DirectoryItem make_dir_link(const char* name, int32_t cluster) {
    DirectoryItem link{};
    std::strncpy(link.name, name, sizeof(link.name) - 1);
    link.start_cluster = cluster;
    return link;
}

}  // namespace

std::vector<char> make_dir_cluster(int32_t cluster_size, int32_t self,
                                   int32_t parent) {
    const DirectoryItem dot    = make_dir_link(DOT_NAME, self);
    const DirectoryItem dotdot = make_dir_link(DOTDOT_NAME, parent);

    std::vector<char> data(cluster_size, 0);
    std::memcpy(data.data(), &dot, sizeof(dot));
    std::memcpy(data.data() + sizeof(dot), &dotdot, sizeof(dotdot));
    return data;
}

std::string_view item_name(const DirectoryItem& item) {
    const char* end = std::find(item.name, item.name + sizeof(item.name), '\0');
    return std::string_view(item.name, end - item.name);
}

std::optional<std::size_t> find_entry(const std::vector<DirectoryItem>& items,
                                      std::string_view name) {
    if (name.empty()) {
        return std::nullopt;   // would match every free slot
    }
    for (std::size_t slot = 0; slot < items.size(); ++slot) {
        if (item_name(items[slot]) == name) {
            return slot;
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> find_free_slot(const std::vector<DirectoryItem>& items) {
    for (std::size_t slot = 0; slot < items.size(); ++slot) {
        if (items[slot].name[0] == '\0') {
            return slot;
        }
    }
    return std::nullopt;
}
