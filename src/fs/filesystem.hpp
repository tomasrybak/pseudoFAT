#pragma once

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <istream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "result.hpp"
#include "structures.hpp"

/**
 * The whole pseudo-FAT filesystem, stored in one disk file on the host.
 *
 * Owns the open disk file and keeps the superblock and the FAT in memory.
 * Every change is written straight through to the disk file, so the disk
 * is always up to date and nothing has to be saved on exit.
 *
 * The class is layered: public operations work with paths, private helpers
 * with directories, clusters and raw bytes. Only the lowest layer touches
 * the disk file.
 */
class FileSystem {
public:
    /**
     * Opens an existing disk file and loads its metadata.
     *
     * @param disk_path path of the disk file on the host; a missing or
     *                  invalid file leaves the filesystem unformatted
     *                  until `format` creates it
     */
    explicit FileSystem(const std::string& disk_path);

    /**
     * Checks whether the disk file holds a valid filesystem.
     *
     * @return true if formatted
     */
    bool is_formatted() const { return formatted_; }

    /**
     * Path of the disk file as given at start-up. Handlers use it to keep
     * host-side operations away from the disk file itself.
     *
     * @return path of the disk file on the host
     */
    const std::string& disk_path() const { return disk_path_; }

    /**
     * Creates an empty filesystem, overwriting the disk file or creating it.
     * The result has only the root directory with `.` and `..`.
     *
     * @param size total size of the disk file in bytes
     * @return Ok;
     *         CannotCreateFile if `size` is out of range or the file cannot
     *             be written; the disk is then unformatted
     */
    Result format(int64_t size);

    /**
     * Creates an empty directory with `.` and `..`.
     *
     * @param path absolute or relative path of the new directory
     * @return Ok;
     *         PathNotFound if the parent does not exist;
     *         Exist if the name is taken (also for "/", "." and "..");
     *         InvalidName for an invalid name;
     *         CannotCreateFile for a full directory, a full disk or a
     *             failed write;
     *         IoError if the parent cannot be read
     */
    Result mkdir(std::string_view path);

    /**
     * Removes an empty directory.
     *
     * @param path absolute or relative path of the directory to remove
     * @return Ok;
     *         PathNotFound if the directory does not exist;
     *         NotEmpty if the directory is not empty;
     *         IoError if the directory cannot be read or the parent cannot
     *             be written;
     *         InvalidArgument if the path is "/" or "." or ".."
     */
    Result rmdir(std::string_view path);

    /**
     * Lists the items of a directory, without `.` and `..`, in slot order.
     *
     * @param path  absolute or relative path of the directory
     * @param items receives the used items; cleared first
     * @return Ok;
     *         PathNotFound if the directory does not exist or is a file;
     *         IoError if a directory cannot be read
     */
    Result ls(std::string_view path, std::vector<DirectoryItem>& items);

    /**
     * Changes the current working directory.
     *
     * @param path absolute or relative path of the new current directory
     * @return Ok;
     *         PathNotFound if the directory does not exist or is a file;
     *         IoError if a directory cannot be read
     */
    Result cd(std::string_view path);

    /**
     * Creates a file and fills it with `size` bytes read from `source`.
     * On any failure nothing is created: allocated clusters are freed again.
     *
     * @param path   absolute or relative path of the new file, including
     *               its name
     * @param source stream that delivers at least `size` bytes
     * @param size   file size in bytes
     * @return Ok;
     *         PathNotFound if the parent does not exist or the path ends
     *             with '/';
     *         Exist if the name is taken (also for "." and "..");
     *         InvalidName for an invalid name;
     *         CannotCreateFile for a full directory, a full disk, a size
     *             over INT32_MAX, a short read from `source` or a failed
     *             write;
     *         IoError if the parent cannot be read
     */
    Result create_file(std::string_view path, std::istream& source, int64_t size);

    /**
     * Writes the content of a file to `dest`.
     *
     * @param path absolute or relative path of the file
     * @param dest stream that receives exactly `size` bytes of the file
     * @return Ok;
     *         FileNotFound if the file or its parent does not exist, or the
     *             path names a directory;
     *         IoError if the chain is corrupted or does not match the size,
     *             a cluster cannot be read, or writing to `dest` fails
     */
    Result read_file(std::string_view path, std::ostream& dest);

    /**
     * Gets the directory entry of a file or directory and its cluster chain
     * as recorded in the FAT.
     *
     * @param path     absolute or relative path of the file or directory
     * @param item     receives the directory entry; set only on Ok
     * @param clusters receives the chain in order; empty for an empty file
     *                 and on failure
     * @return Ok;
     *         FileNotFound if the item or its parent does not exist;
     *         IoError if a directory cannot be read or the chain is
     *             corrupted
     */
    Result info(std::string_view path, DirectoryItem& item,
                std::vector<int32_t>& clusters);

    /**
     * Removes a file from the filesystem.
     *
     * @param path absolute or relative path of the file to remove
     * @return Ok;
     *         FileNotFound if the file or its parent does not exist, or the
     *             path names a directory;
     *         IoError if a directory cannot be read, the entry cannot be
     *             cleared or the FAT cannot be written; also if the chain
     *             is corrupted, but then the entry is already removed and
     *             only its clusters leak
     */
    Result remove_file(std::string_view path);

    /**
     * Copies a file to a new file. On any failure nothing is created:
     * allocated clusters are freed again.
     *
     * @param source_path absolute or relative path of the file to copy
     * @param target_path absolute or relative path of the new file,
     *                    including its name
     * @return Ok;
     *         FileNotFound if the source or its parent does not exist, or
     *             the source is a directory;
     *         PathNotFound if the target's parent does not exist or the
     *             target ends with '/';
     *         Exist if the target name is taken (also for "." and "..");
     *         InvalidName for an invalid target name;
     *         CannotCreateFile for a full directory, a full disk or a
     *             failed read or write while copying;
     *         IoError if a directory cannot be read, or the source chain is
     *             corrupted or does not match its size
     */
    Result copy_file(std::string_view source_path, std::string_view target_path);

    /**
     * Moves or renames a file. Only the directory entry moves; the clusters
     * are neither copied nor changed. The old entry is cleared only after
     * the new one is written, so a failed write does not lose the file.
     *
     * @param source_path absolute or relative path of the file to move
     * @param target_path absolute or relative path of the new file,
     *                    including its name
     * @return Ok;
     *         FileNotFound if the source or its parent does not exist, or
     *             the source is a directory;
     *         PathNotFound if the target's parent does not exist or the
     *             target ends with '/';
     *         Exist if the target name is taken (also for "." and "..");
     *         InvalidName for an invalid target name;
     *         CannotCreateFile if the target directory is full (also for a
     *             rename within a full directory) or the new entry cannot
     *             be written;
     *         IoError if a directory cannot be read or the old entry cannot
     *             be cleared; the new entry is then removed again
     */
    Result move_file(std::string_view source_path, std::string_view target_path);

    /**
     * Moves a file's data into adjacent clusters in ascending order. A file
     * that already is contiguous (also an empty or one-cluster file) is left
     * as it is. Any failure before the entry is updated leaves the file
     * unchanged.
     *
     * @param path absolute or relative path of the file to defragment
     * @return Ok;
     *         FileNotFound if the file or its parent does not exist, or the
     *             path names a directory;
     *         NoContiguousSpace if no run of adjacent free clusters is long
     *             enough for the file, even when enough are free in total;
     *         IoError if a directory cannot be read, the chain is corrupted
     *             or does not match the size, or a write fails; if only
     *             freeing the old chain fails, the file is already moved
     *             and the old clusters are leaked
     */
    Result defrag_file(std::string_view path);

    /**
     * @return absolute path of the current directory, e.g. "/a/b"; "/" for
     *         the root
     */
    const std::string& cwd_path() const { return cwd_path_; }

private:
    // --- metadata --------------------------------------------------------

    /**
     * Reads the superblock and FAT1 from the disk file.
     *
     * @return false if the file does not contain a valid filesystem
     */
    bool load_metadata();

    /**
     * Checks the loaded superblock against the layout `format` would write.
     *
     * @return true if `desc_` matches what `format` writes for its size
     */
    bool is_valid_description() const;

    // --- bytes -----------------------------------------------------------

    /**
     * Reads raw bytes from the disk file.
     *
     * @param offset byte offset in the disk file
     * @param data   buffer of at least `size` bytes
     * @param size   number of bytes to read
     * @return false on an I/O error or if the file is too short
     */
    bool read_bytes(int64_t offset, void* data, int64_t size);

    /**
     * Writes raw bytes to the disk file.
     *
     * @param offset byte offset in the disk file
     * @param data   bytes to write
     * @param size   number of bytes to write
     * @return false on an I/O error
     */
    bool write_bytes(int64_t offset, const void* data, int64_t size);

    // --- clusters and FAT ------------------------------------------------

    /**
     * @param cluster index of a data cluster
     * @return byte offset of the cluster in the disk file
     */
    int64_t cluster_offset(int32_t cluster) const;

    /**
     * Sets one FAT entry in memory, FAT1 and FAT2. The only way to change
     * the FAT, so both copies always stay in sync.
     *
     * @param cluster index of the entry, must be a valid cluster
     * @param value   next cluster of the chain or one of the FAT_* marks
     * @return false on an I/O error; memory is then left unchanged
     */
    bool set_fat_entry(int32_t cluster, int32_t value);

    /**
     * Finds the first free cluster (first-fit) and marks it FAT_FILE_END.
     * The cluster's content is not cleared.
     *
     * @return the allocated cluster, or nullopt if the disk is full or the
     *         FAT cannot be written
     */
    std::optional<int32_t> allocate_cluster();

    /**
     * Allocates `count` free clusters (first-fit, not necessarily
     * contiguous) and links them into one chain ending with FAT_FILE_END.
     *
     * @param count number of clusters; 0 gives an empty chain
     * @return the clusters in chain order, or nullopt if fewer than `count`
     *         are free or the FAT cannot be written
     */
    std::optional<std::vector<int32_t>> allocate_chain(std::size_t count);

    /**
     * Links free clusters into one chain: each points to the next, the
     * last one is FAT_FILE_END.
     *
     * @param clusters free clusters in chain order
     * @return false on a write error; the clusters linked so far are freed
     *         again, any whose rollback also fails is leaked
     */
    bool link_chain(const std::vector<int32_t>& clusters);

    /**
     * Finds a run of free clusters (first-fit, contiguous) of at least
     * `count` clusters. The run is not marked in the FAT.
     *
     * @param count number of clusters, at least 1
     * @return first cluster of the run, or nullopt if no `count` adjacent
     *         clusters are free, even when enough are free in total
     */
    std::optional<int32_t> find_free_run(std::size_t count) const;

    /**
     * Follows a chain through the FAT.
     *
     * @param start first cluster of the item, or NO_CLUSTER
     * @return the clusters in chain order (empty for NO_CLUSTER), or nullopt
     *         if the chain is corrupted: an invalid cluster number or a cycle
     */
    std::optional<std::vector<int32_t>> read_chain(int32_t start) const;

    /**
     * Marks every cluster of a chain as FAT_UNUSED.
     *
     * @param clusters chain from read_chain or allocate_chain
     * @return false on a write error; the clusters not freed yet are leaked
     */
    bool free_chain(const std::vector<int32_t>& clusters);

    /**
     * Copies whole clusters from one chain to another. The FAT is not
     * touched.
     *
     * @param from source chain
     * @param to   destination chain, at least as long as `from`
     * @return false on a read or write error; the destination is then
     *         partially written and may be corrupted
     */
    bool copy_clusters(const std::vector<int32_t>& from,
                       const std::vector<int32_t>& to);

    // --- directories -----------------------------------------------------

    /**
     * Computes how many items fit into one directory.
     *
     * @return number of DirectoryItem slots in one cluster
     */
    std::size_t dir_capacity() const;

    /**
     * Reads all slots of a directory, used and free.
     *
     * @param cluster cluster of the directory
     * @return dir_capacity() items, or nullopt on an I/O error
     */
    std::optional<std::vector<DirectoryItem>> read_dir(int32_t cluster);

    /**
     * Writes one slot of a directory; used to add (fill a free slot) and
     * remove (write a zeroed item) entries.
     *
     * @param cluster cluster of the directory
     * @param slot    index of the slot, less than dir_capacity()
     * @param item    new content of the slot
     * @return false on an I/O error
     */
    bool write_dir_item(int32_t cluster, std::size_t slot,
                        const DirectoryItem& item);

    /**
     * Removes an item from a directory by writing a zeroed slot.
     *
     * @param cluster cluster of the directory
     * @param name    name of the item to remove
     * @return false if the item is missing or on an I/O error
     */
    bool remove_dir_item(int32_t cluster, std::string_view name);

    /**
     * Writes an empty directory: all slots free except `.` and `..`.
     *
     * @param cluster cluster of the new directory
     * @param parent  cluster of its parent directory
     * @return false on an I/O error
     */
    bool init_dir(int32_t cluster, int32_t parent);

    // --- paths -----------------------------------------------------------

    /**
     * Where a path points to when its last component is not looked up yet.
     */
    struct PathTarget {
        int32_t     parent = ROOT_CLUSTER;   // directory holding the item
        std::string name;                    // last component; "." for "/"
        bool        must_be_dir = false;     // path ended with '/'
    };

    /**
     * Where lookup() found an existing item, so a caller can rewrite its
     * slot directly.
     */
    struct Location {
        int32_t       parent = ROOT_CLUSTER; // directory holding the item
        std::size_t   slot   = 0;            // index of the item in the directory
        DirectoryItem item{};                // item's directory entry
    };

    /**
     * @param path absolute or relative path
     * @return root for an absolute path, the current directory otherwise
     */
    int32_t start_dir(std::string_view path) const;

    /**
     * Follows directory names from `start`. `.` and `..` are ordinary
     * entries, so they need no special handling.
     *
     * @param start      directory to start in
     * @param components names to follow
     * @param cluster    receives the directory reached
     * @return Ok;
     *         PathNotFound if a component is missing or is a file;
     *         IoError if a directory cannot be read
     */
    Result walk(int32_t start, const std::vector<std::string_view>& components,
                int32_t& cluster);

    /**
     * Resolves a path that must name a directory, e.g. for `cd` or `ls`.
     *
     * @param path    absolute or relative path
     * @param cluster receives the directory's cluster
     * @return Ok, PathNotFound or IoError, see walk()
     */
    Result resolve_dir(std::string_view path, int32_t& cluster);

    /**
     * Resolves all components but the last one, e.g. for `mkdir`, which
     * needs a name that does not exist yet. The caller decides whether the
     * last name must exist.
     *
     * @param path   absolute or relative path
     * @param target receives the parent directory and the last name
     * @return Ok, PathNotFound or IoError, see walk()
     */
    Result resolve_parent(std::string_view path, PathTarget& target);

    /**
     * Finds the existing item a path names, file or directory. The caller
     * decides which type it accepts and how to report a missing item.
     *
     * @param path absolute or relative path of the item
     * @param location receives the parent directory, slot and entry; set
     *                 only on Ok
     * @return Ok;
     *         PathNotFound if the parent or the item does not exist, or the
     *             path ends with '/' and names a file;
     *         IoError if a directory cannot be read
     */
    Result lookup(std::string_view path, Location& location);

    // --- files -----------------------------------------------------------

    /**
     * Checks that a new file can be created at a path and finds a free slot
     * for its entry. Writes nothing, so callers can run it before any
     * allocation.
     *
     * @param path   absolute or relative path of the new file, including
     *               its name
     * @param target receives the parent directory and the new name; valid
     *               only on Ok
     * @param slot   receives a free slot in the parent; set only on Ok
     * @return Ok;
     *         PathNotFound if the parent does not exist or the path ends
     *             with '/';
     *         Exist if the name is taken (also for "." and "..");
     *         InvalidName for an invalid name;
     *         CannotCreateFile if the parent has no free slot;
     *         IoError if a directory cannot be read
     */
    Result prepare_new_entry(std::string_view path, PathTarget& target,
                             std::size_t& slot);

    /**
     * Finds an existing file and validates its cluster chain against the
     * size in its entry.
     *
     * @param path     absolute or relative path of the file
     * @param location receives the file's parent, slot and entry; valid
     *                 only on Ok
     * @param clusters receives the chain in order, empty for an empty file;
     *                 set only on Ok
     * @return Ok;
     *         FileNotFound if the file or its parent does not exist, or the
     *             path names a directory;
     *         IoError if a directory cannot be read, the chain is corrupted
     *             or its length does not match the size
     */
    Result file_chain(std::string_view path, Location& location,
                      std::vector<int32_t>& clusters);

    std::string          disk_path_;   // path of the disk file on the host
    std::fstream         disk_;        // open disk file (binary, read + write)
    Description          desc_{};      // superblock, copy of the on-disk one
    std::vector<int32_t> fat_;         // FAT1 in memory, one entry per cluster
    int32_t              cwd_ = ROOT_CLUSTER;   // current directory, not persisted
    // Cached path of cwd_, changed together with it. Only cd and rmdir can
    // change it: mv and cp move files, never directories.
    std::string          cwd_path_ = "/";
    bool                 formatted_ = false;
};
