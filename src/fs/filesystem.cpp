#include "filesystem.hpp"

#include <algorithm>
#include <cstring>
#include <string_view>
#include <utility>

#include "fs/name.hpp"

namespace {

/**
 * Computes the superblock of a filesystem. Every cluster costs its data
 * plus one entry in each FAT. Shared by `format` and validation, so a
 * loaded superblock must match exactly what `format` would have written.
 *
 * @param disk_size total size of the disk in bytes, at least MIN_DISK_SIZE
 * @return the superblock describing the layout
 */
Description make_description(int32_t disk_size) {
    constexpr int32_t header = static_cast<int32_t>(sizeof(Description));
    constexpr int32_t entry  = static_cast<int32_t>(sizeof(int32_t));
    const int32_t count = (disk_size - header) / (CLUSTER_SIZE + 2 * entry);

    Description desc{};
    std::memcpy(desc.signature, SIGNATURE, sizeof(SIGNATURE));
    desc.disk_size          = disk_size;
    desc.cluster_size       = CLUSTER_SIZE;
    desc.cluster_count      = count;
    desc.fat_count          = count;
    desc.fat1_start_address = header;
    desc.fat2_start_address = header + count * entry;
    desc.data_start_address = header + 2 * count * entry;
    return desc;
}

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
                                   int32_t parent) {
    const DirectoryItem dot    = make_dir_link(DOT_NAME, self);
    const DirectoryItem dotdot = make_dir_link(DOTDOT_NAME, parent);

    std::vector<char> data(cluster_size, 0);
    std::memcpy(data.data(), &dot, sizeof(dot));
    std::memcpy(data.data() + sizeof(dot), &dotdot, sizeof(dotdot));
    return data;
}

/**
 * Reads the name stored in an item. Bounded by the field size, so a
 * corrupted name without '\0' cannot run past the item.
 *
 * @param item directory entry
 * @return view of the name; empty for a free slot
 */
std::string_view item_name(const DirectoryItem& item) {
    const char* end = std::find(item.name, item.name + sizeof(item.name), '\0');
    return std::string_view(item.name, end - item.name);
}

/**
 * Finds a used item by name (case-sensitive).
 *
 * @param items all slots of a directory
 * @param name  name to look for
 * @return slot of the item, or nullopt if there is none
 */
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

/**
 * Finds the first free slot of a directory.
 *
 * @param items all slots of a directory
 * @return slot index, or nullopt if the directory is full
 */
std::optional<std::size_t> find_free_slot(const std::vector<DirectoryItem>& items) {
    for (std::size_t slot = 0; slot < items.size(); ++slot) {
        if (items[slot].name[0] == '\0') {
            return slot;
        }
    }
    return std::nullopt;
}

/**
 * Splits a path into its components. Empty components are skipped, so
 * "/a//b/" gives {"a", "b"}, as on Linux. Whether the path is absolute or
 * ends with '/' is checked by the caller.
 *
 * @param path absolute or relative path
 * @return views into `path`, valid as long as `path` is
 */
std::vector<std::string_view> split_path(std::string_view path) {
    std::vector<std::string_view> components;
    std::size_t begin = 0;
    while (begin <= path.size()) {
        std::size_t end = path.find('/', begin);
        if (end == std::string_view::npos) {
            end = path.size();
        }
        if (end > begin) {
            components.push_back(path.substr(begin, end - begin));
        }
        begin = end + 1;
    }
    return components;
}

}  // namespace

FileSystem::FileSystem(const std::string& disk_path)
    : disk_path_(disk_path) {
    // A missing disk file means the filesystem has not been formatted yet.
    disk_.open(disk_path_, std::ios::in | std::ios::out | std::ios::binary);
    if (!disk_.is_open()) {
        return;
    }

    formatted_ = load_metadata();
}

bool FileSystem::load_metadata() {
    if (!read_bytes(0, &desc_, sizeof(desc_)) || !is_valid_description()) {
        return false;
    }

    fat_.resize(desc_.fat_count);
    const int64_t fat_bytes = static_cast<int64_t>(fat_.size() * sizeof(int32_t));
    if (!read_bytes(desc_.fat1_start_address, fat_.data(), fat_bytes)) {
        fat_.clear();
        return false;
    }
    return true;
}

/*
 * Rejects files not created by `format`. All fields are derived from
 * disk_size, so a corrupted fat_count cannot cause a huge FAT allocation.
 * Byte comparison is safe: Description has no implicit padding.
 */
bool FileSystem::is_valid_description() const {
    if (desc_.disk_size < MIN_DISK_SIZE) {
        return false;
    }
    const Description expected = make_description(desc_.disk_size);
    return std::memcmp(&desc_, &expected, sizeof(Description)) == 0;
}

/*
 * Everything is prepared in memory first, so invalid input never touches
 * the old disk file.
 */
Result FileSystem::format(int64_t size) {
    if (size < MIN_DISK_SIZE || size > MAX_DISK_SIZE) {
        return Result::CannotCreateFile;
    }

    const int32_t disk_size = static_cast<int32_t>(size);
    const Description desc = make_description(disk_size);

    // Every cluster is free except the root directory.
    std::vector<int32_t> fat(desc.cluster_count, FAT_UNUSED);
    fat[ROOT_CLUSTER] = FAT_FILE_END;

    // In the root both `.` and `..` point to the root itself.
    const std::vector<char> root =
        make_dir_cluster(desc.cluster_size, ROOT_CLUSTER, ROOT_CLUSTER);

    // From here on the old content is gone.
    formatted_ = false;
    fat_.clear();
    disk_.close();
    disk_.open(disk_path_, std::ios::in | std::ios::out | std::ios::binary
                           | std::ios::trunc);
    if (!disk_.is_open()) {
        return Result::CannotCreateFile;
    }

    const int64_t fat_bytes = static_cast<int64_t>(fat.size() * sizeof(int32_t));
    const char last_byte = 0;
    const bool written =
        write_bytes(0, &desc, sizeof(desc))
        && write_bytes(desc.fat1_start_address, fat.data(), fat_bytes)
        && write_bytes(desc.fat2_start_address, fat.data(), fat_bytes)
        && write_bytes(desc.data_start_address, root.data(), desc.cluster_size)
        && write_bytes(disk_size - 1, &last_byte, 1)   // extend to full size
        && disk_.flush();
    if (!written) {
        disk_.clear();
        return Result::CannotCreateFile;
    }

    desc_ = desc;
    fat_ = std::move(fat);
    cwd_ = ROOT_CLUSTER;
    cwd_path_ = "/";
    formatted_ = true;
    return Result::Ok;
}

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

    // Empty means only "." and ".." are used.
    const std::optional<std::vector<DirectoryItem>> child_items = read_dir(child_cluster);
    if (!child_items) {
        return Result::IoError;
    }

    for (const auto& item : *child_items) {
        std::string_view name = item_name(item);
        if (!name.empty() && name != DOT_NAME && name != DOTDOT_NAME) {
            return Result::NotEmpty;
        }
    }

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

    std::string new_path = path.starts_with('/') ? "/" : cwd_path_;

    for (const auto& item: split_path(path)) {
        if (item == DOT_NAME) continue;
        if (item == DOTDOT_NAME) {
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
            new_path += item;
        }
    }

    cwd_ = cluster;
    cwd_path_ = new_path;

    return Result::Ok;
}

/*
 * A failed stream operation sets the fail bit, which would make every later
 * operation fail too. Clear it, so one error does not poison the stream.
 */
bool FileSystem::read_bytes(int64_t offset, void* data, int64_t size) {
    disk_.seekg(offset);
    disk_.read(static_cast<char*>(data), size);
    if (!disk_) {
        disk_.clear();
        return false;
    }
    return true;
}

bool FileSystem::write_bytes(int64_t offset, const void* data, int64_t size) {
    disk_.seekp(offset);
    disk_.write(static_cast<const char*>(data), size);
    if (!disk_) {
        disk_.clear();
        return false;
    }
    return true;
}

int64_t FileSystem::cluster_offset(int32_t cluster) const {
    return desc_.data_start_address
         + static_cast<int64_t>(cluster) * desc_.cluster_size;
}

/*
 * FAT1 is written first: after a crash between the two writes FAT1 holds
 * the new value and the copies differ, which a consistency check can detect.
 */
bool FileSystem::set_fat_entry(int32_t cluster, int32_t value) {
    const int64_t entry_offset = static_cast<int64_t>(cluster) * sizeof(int32_t);
    if (!write_bytes(desc_.fat1_start_address + entry_offset, &value, sizeof(value))
        || !write_bytes(desc_.fat2_start_address + entry_offset, &value, sizeof(value))) {
        return false;
    }
    fat_[cluster] = value;
    return true;
}

std::optional<int32_t> FileSystem::allocate_cluster() {
    for (int32_t cluster = 0; cluster < desc_.cluster_count; ++cluster) {
        if (fat_[cluster] == FAT_UNUSED) {
            if (!set_fat_entry(cluster, FAT_FILE_END)) {
                return std::nullopt;
            }
            return cluster;
        }
    }
    return std::nullopt;
}

/*
 * The remainder of the cluster (4096 % 24 = 16 bytes) is never used.
 */
std::size_t FileSystem::dir_capacity() const {
    return desc_.cluster_size / sizeof(DirectoryItem);
}

std::optional<std::vector<DirectoryItem>> FileSystem::read_dir(int32_t cluster) {
    std::vector<DirectoryItem> items(dir_capacity());
    const int64_t size = static_cast<int64_t>(items.size() * sizeof(DirectoryItem));
    if (!read_bytes(cluster_offset(cluster), items.data(), size)) {
        return std::nullopt;
    }
    return items;
}

bool FileSystem::write_dir_item(int32_t cluster, std::size_t slot,
                                const DirectoryItem& item) {
    const int64_t offset = cluster_offset(cluster)
                         + static_cast<int64_t>(slot * sizeof(DirectoryItem));
    return write_bytes(offset, &item, sizeof(item));
}

bool FileSystem::remove_dir_item(int32_t cluster, std::string_view name) {
    const std::optional<std::vector<DirectoryItem>> items = read_dir(cluster);

    if (!items) {
        return false;
    }

    const std::optional<std::size_t> slot = find_entry(*items, name);

    if (!slot) {
        return false;
    }

    DirectoryItem empty{};
    return write_dir_item(cluster, *slot, empty);
}

bool FileSystem::init_dir(int32_t cluster, int32_t parent) {
    const std::vector<char> data =
        make_dir_cluster(desc_.cluster_size, cluster, parent);
    return write_bytes(cluster_offset(cluster), data.data(),
                       static_cast<int64_t>(data.size()));
}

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
    for (std::string_view component : components) {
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
