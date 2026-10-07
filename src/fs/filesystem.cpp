#include "filesystem.hpp"

#include <cstring>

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

// Sanity check of the superblock, rejects files not created by `format`.
bool FileSystem::is_valid_description() const {
    return std::strncmp(desc_.signature, SIGNATURE, sizeof(desc_.signature)) == 0
        && desc_.cluster_size == CLUSTER_SIZE
        && desc_.cluster_count > 0
        && desc_.fat_count == desc_.cluster_count
        && desc_.fat1_start_address == static_cast<int32_t>(sizeof(Description));
}
