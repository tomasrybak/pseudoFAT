#include "filesystem.hpp"

#include <cstring>
#include <string>

#include "fs/directory.hpp"
#include "fs/name.hpp"

/*
 * All checks run before the first write, so a rejected mkdir changes
 * nothing. Writes go data first (FAT, new cluster, then the entry in the
 * parent): a crash leaves at worst a leaked cluster, never an entry
 * pointing to garbage. A trailing '/' ("mkdir new/") needs no check, the
 * new item is a directory anyway.
 */
Result FileSystem::mkdir(std::string_view path) {
    PathTarget target;
    const Result resolved = resolve_parent(path, target);
    if (resolved != Result::Ok) {
        return resolved;
    }

    const std::optional<std::vector<DirectoryItem>> items = read_dir(target.parent);
    if (!items) {
        return Result::IoError;
    }
    // Before the name check: "." and ".." are invalid names, but they exist.
    if (find_entry(*items, target.name)) {
        return Result::Exist;
    }
    if (!is_valid_name(target.name)) {
        return Result::InvalidName;
    }
    const std::optional<std::size_t> slot = find_free_slot(*items);
    if (!slot) {
        return Result::CannotCreateFile;   // parent directory is full
    }

    const std::optional<int32_t> cluster = allocate_cluster();
    if (!cluster) {
        return Result::CannotCreateFile;   // disk is full
    }

    DirectoryItem item{};
    std::memcpy(item.name, target.name.data(), target.name.size());
    item.start_cluster = *cluster;
    item.is_file = 0;
    if (!init_dir(*cluster, target.parent)
        || !write_dir_item(target.parent, *slot, item)) {
        // Best effort: if this fails too, the cluster is only leaked.
        set_fat_entry(*cluster, FAT_UNUSED);
        return Result::CannotCreateFile;
    }
    return Result::Ok;
}

Result FileSystem::rmdir(std::string_view path) {
    PathTarget target;

    const Result resolved = resolve_parent(path, target);
    if (resolved != Result::Ok) {
        return resolved;
    }

    if (target.name == DOT_NAME || target.name == DOTDOT_NAME) {
        return Result::InvalidArgument;
    }

    int32_t child_cluster = ROOT_CLUSTER;
    const Result child_resolved = walk(target.parent, {target.name}, child_cluster);
    if (child_resolved != Result::Ok) {
        return child_resolved;
    }

    const std::optional<std::vector<DirectoryItem>> child_items = read_dir(child_cluster);
    if (!child_items) {
        return Result::IoError;
    }

    // Empty means only "." and ".." are used.
    for (const auto& item : *child_items) {
        const std::string_view name = item_name(item);
        if (!name.empty() && name != DOT_NAME && name != DOTDOT_NAME) {
            return Result::NotEmpty;
        }
    }

    // Unlink before freeing: a crash in between only leaks the cluster.
    if (!remove_dir_item(target.parent, target.name)) {
        return Result::IoError;
    }
    if (!set_fat_entry(child_cluster, FAT_UNUSED)) {
        return Result::IoError;
    }
    if (cwd_ == child_cluster) {
        cwd_ = ROOT_CLUSTER; // so cwd_ never points to a freed cluster
        cwd_path_ = "/";
    }

    return Result::Ok;
}

Result FileSystem::ls(std::string_view path, std::vector<DirectoryItem>& items) {
    items.clear();

    int32_t cluster = ROOT_CLUSTER;
    const Result resolved = resolve_dir(path, cluster);
    if (resolved != Result::Ok) {
        return resolved;
    }

    const std::optional<std::vector<DirectoryItem>> slots = read_dir(cluster);
    if (!slots) {
        return Result::IoError;
    }

    for (const auto& item : *slots) {
        const std::string_view name = item_name(item);
        if (!name.empty() && name != DOT_NAME && name != DOTDOT_NAME) {
            items.push_back(item);
        }
    }
    return Result::Ok;
}

Result FileSystem::cd(std::string_view path) {
    int32_t cluster = ROOT_CLUSTER;

    const Result resolved = resolve_dir(path, cluster);
    if (resolved != Result::Ok) {
        return resolved;
    }

    // The target is valid; only the cached path text is left to build.
    std::string new_path = path.starts_with('/') ? "/" : cwd_path_;
    for (const auto& component : split_path(path)) {
        if (component == DOT_NAME) {
            continue;
        }
        if (component == DOTDOT_NAME) {
            const std::size_t pos = new_path.find_last_of('/');
            if (pos == 0) {
                new_path = "/";
            } else {
                new_path.erase(pos);
            }
        } else {
            if (!new_path.empty() && new_path.back() != '/') {
                new_path += '/';
            }
            new_path += component;
        }
    }

    cwd_ = cluster;
    cwd_path_ = new_path;

    return Result::Ok;
}
