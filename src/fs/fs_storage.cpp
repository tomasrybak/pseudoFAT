#include "filesystem.hpp"

#include "fs/directory.hpp"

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
    for (int32_t cluster = 0; cluster < desc_.cluster_count; cluster++) {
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
 * Collects the clusters before linking: a request larger than the free
 * space fails before anything is written.
 */
std::optional<std::vector<int32_t>> FileSystem::allocate_chain(std::size_t count) {
    std::vector<int32_t> clusters;
    for (int32_t cluster = 0;
         cluster < desc_.cluster_count && clusters.size() < count; cluster++) {
        if (fat_[cluster] == FAT_UNUSED) {
            clusters.push_back(cluster);
        }
    }
    if (clusters.size() < count || !link_chain(clusters)) {
        return std::nullopt;
    }
    return clusters;
}

/*
 * A write error rolls back every entry up to and including the failed one,
 * since set_fat_entry may have written FAT1 before FAT2 failed.
 */
bool FileSystem::link_chain(const std::vector<int32_t>& clusters) {
    for (std::size_t i = 0; i < clusters.size(); i++) {
        const int32_t next = i + 1 < clusters.size() ? clusters[i + 1] : FAT_FILE_END;
        if (!set_fat_entry(clusters[i], next)) {
            // Best effort: what cannot be rolled back is only leaked.
            for (std::size_t j = 0; j <= i; j++) {
                set_fat_entry(clusters[j], FAT_UNUSED);
            }
            return false;
        }
    }
    return true;
}

std::optional<int32_t> FileSystem::find_free_run(std::size_t count) const {
    std::size_t run_length = 0;
    for (int32_t cluster = 0; cluster < desc_.cluster_count; cluster++) {
        if (fat_[cluster] != FAT_UNUSED) {
            run_length = 0;
            continue;
        }
        run_length++;
        if (run_length == count) {
            return cluster - static_cast<int32_t>(count) + 1;
        }
    }
    return std::nullopt;
}

/*
 * Every cluster number is range-checked before it indexes fat_, which also
 * rejects FAT_UNUSED and FAT_BAD_CLUSTER as a link. A valid chain visits
 * each cluster at most once, so more than cluster_count steps means a cycle.
 */
std::optional<std::vector<int32_t>> FileSystem::read_chain(int32_t start) const {
    std::vector<int32_t> clusters;
    if (start == NO_CLUSTER) {
        return clusters;
    }

    const std::size_t max_length = static_cast<std::size_t>(desc_.cluster_count);
    int32_t current = start;
    while (true) {
        if (current < 0 || current >= desc_.cluster_count
            || clusters.size() >= max_length) {
            return std::nullopt;
        }
        clusters.push_back(current);

        const int32_t next = fat_[current];
        if (next == FAT_FILE_END) {
            return clusters;
        }
        current = next;
    }
}

bool FileSystem::free_chain(const std::vector<int32_t>& clusters) {
    for (const int32_t cluster : clusters) {
        if (!set_fat_entry(cluster, FAT_UNUSED)) {
            return false;
        }
    }
    return true;
}

bool FileSystem::copy_clusters(const std::vector<int32_t>& from,
                               const std::vector<int32_t>& to) {
    std::vector<char> buffer(desc_.cluster_size);
    const int64_t cluster_size = static_cast<int64_t>(buffer.size());
    for (std::size_t i = 0; i < from.size(); i++) {
        if (!read_bytes(cluster_offset(from[i]), buffer.data(), cluster_size)
            || !write_bytes(cluster_offset(to[i]), buffer.data(), cluster_size)) {
            return false;
        }
    }
    return true;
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

    const DirectoryItem empty{};
    return write_dir_item(cluster, *slot, empty);
}

bool FileSystem::init_dir(int32_t cluster, int32_t parent) {
    const std::vector<char> data =
        make_dir_cluster(desc_.cluster_size, cluster, parent);
    return write_bytes(cluster_offset(cluster), data.data(),
                       static_cast<int64_t>(data.size()));
}
