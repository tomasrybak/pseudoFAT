#pragma once

#include <cstdint>

// ---------------------------------------------------------------------------
// On-disk data structures of the pseudo-FAT filesystem.
//
// Disk layout:
// | Description | FAT1 | FAT2 | cluster 0 (root dir) | cluster 1 | ... |
//
// Structs are written to disk as raw bytes; their layout is fixed and
// padding-free (checked by the static_asserts below).
// ---------------------------------------------------------------------------

// Author's login, stored in Description::signature to identify the format.
constexpr char SIGNATURE[] = "trybak";

// Size of one data cluster in bytes.
constexpr int32_t CLUSTER_SIZE = 4096;

// Special values stored in the FAT. Any other value (>= 0) is the index of
// the next cluster in the chain.
constexpr int32_t FAT_UNUSED      = INT32_MAX - 1;   // cluster is free
constexpr int32_t FAT_FILE_END    = INT32_MAX - 2;   // last cluster of a chain
constexpr int32_t FAT_BAD_CLUSTER = INT32_MAX - 3;   // cluster must not be used

// Cluster holding the root directory.
constexpr int32_t ROOT_CLUSTER = 0;

// Names of the self and parent entries, stored like in real FAT: the dots
// padded with spaces to the full 8 + 3 characters.
constexpr char DOT_NAME[]    = ".          ";
constexpr char DOTDOT_NAME[] = "..         ";

// Superblock: stored at the very beginning of the disk file and describes
// where everything else is.
struct Description {
    char    signature[9];          // SIGNATURE, zero-padded
    uint8_t reserved[3];           // padding to 4-byte alignment
    int32_t disk_size;             // total size of the filesystem in bytes
    int32_t cluster_size;          // size of one cluster in bytes
    int32_t cluster_count;         // number of data clusters
    int32_t fat_count;             // number of entries in each FAT
    int32_t fat1_start_address;    // byte offset of FAT1
    int32_t fat2_start_address;    // byte offset of FAT2
    int32_t data_start_address;    // byte offset of cluster 0 (root directory)
};

// One entry in a directory. A directory is a cluster filled with these.
struct DirectoryItem {
    int32_t size;                  // file size in bytes, 0 for a directory
    int32_t start_cluster;         // first cluster of the item
    char    name[12];              // 8.3 name without the dot: "ABC     TXT\0"
    uint8_t is_file;               // 1 = file, 0 = directory
    uint8_t reserved[3];           // explicit padding
};

static_assert(sizeof(Description) == 40, "Description must be 40 bytes");
static_assert(sizeof(DirectoryItem) == 24, "DirectoryItem must be 24 bytes");
static_assert(sizeof(SIGNATURE) <= sizeof(Description::signature),
              "SIGNATURE does not fit into Description::signature");
static_assert(sizeof(DOT_NAME) == sizeof(DirectoryItem::name)
              && sizeof(DOTDOT_NAME) == sizeof(DirectoryItem::name),
              "dot names must fill DirectoryItem::name exactly");

// Smallest disk with one cluster: superblock + one entry in each FAT + the
// cluster itself. The largest is limited by the int32_t fields above.
constexpr int64_t MIN_DISK_SIZE =
    sizeof(Description) + 2 * sizeof(int32_t) + CLUSTER_SIZE;
constexpr int64_t MAX_DISK_SIZE = INT32_MAX;
