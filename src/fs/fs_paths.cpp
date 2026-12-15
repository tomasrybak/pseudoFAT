#include "filesystem.hpp"

#include "fs/directory.hpp"
#include "fs/name.hpp"

int32_t FileSystem::start_dir(std::string_view path) const {
    return path.starts_with('/') ? ROOT_CLUSTER : cwd_;
}

/*
 * A start cluster outside the data area can only come from a corrupted
 * entry; it is reported as a missing path instead of being read.
 * is_file values other than 0 are not treated as directories.
 */
Result FileSystem::walk(int32_t start,
                        const std::vector<std::string_view>& components,
                        int32_t& cluster) {
    int32_t current = start;
    for (const std::string_view component : components) {
        const std::optional<std::vector<DirectoryItem>> items = read_dir(current);
        if (!items) {
            return Result::IoError;
        }
        const std::optional<std::size_t> slot = find_entry(*items, component);
        if (!slot) {
            return Result::PathNotFound;
        }
        const DirectoryItem& item = (*items)[*slot];
        if (item.is_file != 0
            || item.start_cluster < 0 || item.start_cluster >= desc_.cluster_count) {
            return Result::PathNotFound;
        }
        current = item.start_cluster;
    }
    cluster = current;
    return Result::Ok;
}

Result FileSystem::resolve_dir(std::string_view path, int32_t& cluster) {
    return walk(start_dir(path), split_path(path), cluster);
}

/*
 * "/" has no last component; it is treated as "/." (as on Linux), so
 * `mkdir /` fails with EXIST without a special case in the command.
 */
Result FileSystem::resolve_parent(std::string_view path, PathTarget& target) {
    std::vector<std::string_view> components = split_path(path);
    if (components.empty()) {
        components.push_back(DOT_NAME);
    }
    const std::string_view name = components.back();
    components.pop_back();

    int32_t parent = ROOT_CLUSTER;
    const Result result = walk(start_dir(path), components, parent);
    if (result != Result::Ok) {
        return result;
    }
    target.parent      = parent;
    target.name        = std::string(name);
    target.must_be_dir = path.ends_with('/');
    return Result::Ok;
}

Result FileSystem::lookup(std::string_view path, Location& location) {
    PathTarget target;
    const Result resolved = resolve_parent(path, target);
    if (resolved != Result::Ok) {
        return resolved;
    }

    const std::optional<std::vector<DirectoryItem>> items = read_dir(target.parent);
    if (!items) {
        return Result::IoError;
    }
    const std::optional<std::size_t> slot = find_entry(*items, target.name);
    if (!slot) {
        return Result::PathNotFound;
    }
    // As on Linux: "a.txt/" asks for a directory, so a file does not match.
    if (target.must_be_dir && (*items)[*slot].is_file) {
        return Result::PathNotFound;
    }
    location.parent = target.parent;
    location.slot   = *slot;
    location.item   = (*items)[*slot];
    return Result::Ok;
}
