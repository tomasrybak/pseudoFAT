#pragma once

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include "result.hpp"
#include "structures.hpp"

// The whole pseudo-FAT filesystem, stored in one disk file on the host.
// Owns the open file and keeps the superblock and FAT in memory; every
// change is written straight through to the disk file.
class FileSystem {
public:
    // Opens an existing disk file. A missing file leaves the filesystem
    // unformatted until `format` creates it.
    explicit FileSystem(const std::string& disk_path);

    bool is_formatted() const { return formatted_; }

    // Creates an empty filesystem of `size` bytes, overwriting the disk file
    // (or creating it). Fails with CannotCreateFile if the size is out of
    // range or the file cannot be written; the disk is then unformatted.
    Result format(int64_t size);

private:
    // Reads the superblock and FAT1 from disk. Returns false if the file
    // does not contain a valid filesystem.
    bool load_metadata();
    bool is_valid_description() const;

    // Writes `size` bytes at byte `offset` of the disk file.
    bool write_bytes(int64_t offset, const void* data, int64_t size);

    std::string          disk_path_;   // path of the disk file on the host
    std::fstream         disk_;        // open disk file (binary, read + write)
    Description          desc_{};      // superblock, copy of the on-disk one
    std::vector<int32_t> fat_;         // FAT1 in memory, one entry per cluster
    bool                 formatted_ = false;
};
