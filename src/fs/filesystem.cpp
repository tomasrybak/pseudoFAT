#include "filesystem.hpp"

#include <cstring>
#include <utility>

namespace {

// Superblock of a filesystem of `disk_size` bytes. Every cluster costs its
// data plus one entry in each FAT. Shared by `format` and validation, so a
// loaded superblock must match exactly what `format` would have written.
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
    disk_.seekg(0);
    disk_.read(reinterpret_cast<char*>(&desc_), sizeof(desc_));
    if (!disk_ || !is_valid_description()) {
        disk_.clear();
        return false;
    }

    fat_.resize(desc_.fat_count);
    disk_.seekg(desc_.fat1_start_address);
    disk_.read(reinterpret_cast<char*>(fat_.data()),
               static_cast<std::streamsize>(fat_.size() * sizeof(int32_t)));
    if (!disk_) {
        disk_.clear();
        fat_.clear();
        return false;
    }
    return true;
}

// Rejects files not created by `format`. All fields are derived from
// disk_size, so a corrupted fat_count cannot cause a huge FAT allocation.
// Byte comparison is safe: Description has no implicit padding.
bool FileSystem::is_valid_description() const {
    if (desc_.disk_size < MIN_DISK_SIZE) {
        return false;
    }
    const Description expected = make_description(desc_.disk_size);
    return std::memcmp(&desc_, &expected, sizeof(Description)) == 0;
}

Result FileSystem::format(int64_t size) {
    if (size < MIN_DISK_SIZE || size > MAX_DISK_SIZE) {
        return Result::CannotCreateFile;
    }

    const int32_t disk_size = static_cast<int32_t>(size);
    const Description desc = make_description(disk_size);
    const int32_t count = desc.cluster_count;

    // Every cluster is free except the root directory.
    std::vector<int32_t> fat(count, FAT_UNUSED);
    fat[ROOT_CLUSTER] = FAT_FILE_END;

    // Root directory: zeroed cluster (all slots free) with `.` and `..`,
    // both pointing to the root itself.
    DirectoryItem dot{};
    dot.start_cluster = ROOT_CLUSTER;
    std::memcpy(dot.name, DOT_NAME, sizeof(DOT_NAME));
    DirectoryItem dotdot = dot;
    std::memcpy(dotdot.name, DOTDOT_NAME, sizeof(DOTDOT_NAME));

    std::vector<char> root(desc.cluster_size, 0);
    std::memcpy(root.data(), &dot, sizeof(dot));
    std::memcpy(root.data() + sizeof(dot), &dotdot, sizeof(dotdot));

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
    formatted_ = true;
    return Result::Ok;
}

bool FileSystem::write_bytes(int64_t offset, const void* data, int64_t size) {
    disk_.seekp(offset);
    disk_.write(static_cast<const char*>(data), size);
    return static_cast<bool>(disk_);
}
