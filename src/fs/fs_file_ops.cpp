#include "filesystem.hpp"

#include <algorithm>
#include <cstring>
#include <utility>

#include "fs/directory.hpp"
#include "fs/name.hpp"

Result FileSystem::prepare_new_entry(std::string_view path, PathTarget& target,
                                     std::size_t& slot) {
    const Result resolved = resolve_parent(path, target);
    if (resolved != Result::Ok) {
        return resolved;
    }
    // A trailing '/' asks for a directory; a file cannot satisfy it.
    if (target.must_be_dir) {
        return Result::PathNotFound;
    }

    const std::optional<std::vector<DirectoryItem>> items = read_dir(target.parent);
    if (!items) {
        return Result::IoError;
    }
    if (find_entry(*items, target.name)) {
        return Result::Exist;
    }
    if (!is_valid_name(target.name)) {
        return Result::InvalidName;
    }
    const std::optional<std::size_t> free_slot = find_free_slot(*items);
    if (!free_slot) {
        return Result::CannotCreateFile;
    }
    slot = *free_slot;
    return Result::Ok;
}

Result FileSystem::file_chain(std::string_view path, Location& location,
                              std::vector<int32_t>& clusters) {
    const Result found = lookup(path, location);
    if (found == Result::IoError) {
        return Result::IoError;
    }
    // The assignment has only FILE NOT FOUND for the source, so a missing
    // parent or a trailing '/' (asks for a directory) count as no source.
    if (found != Result::Ok || !location.item.is_file) {
        return Result::FileNotFound;
    }

    std::optional<std::vector<int32_t>> chain = read_chain(location.item.start_cluster);
    if (!chain || location.item.size < 0) {
        return Result::IoError;
    }
    // A chain longer than the size needs is corruption too, not just a short one.
    const int64_t needed =
        (int64_t{location.item.size} + desc_.cluster_size - 1) / desc_.cluster_size;
    if (static_cast<int64_t>(chain->size()) != needed) {
        return Result::IoError;
    }
    clusters = std::move(*chain);
    return Result::Ok;
}

/*
 * All checks run before the first write, so a rejected call changes
 * nothing. Writes go clusters (FAT) -> data -> entry: until the entry is
 * written nothing references the clusters, so a crash leaves at worst
 * leaked clusters, never an entry pointing to unwritten data.
 */
Result FileSystem::create_file(std::string_view path, std::istream& source,
                               int64_t size) {
    PathTarget target;
    std::size_t slot = 0;
    const Result prepared = prepare_new_entry(path, target, slot);
    if (prepared != Result::Ok) {
        return prepared;
    }
    // DirectoryItem::size is int32_t.
    if (size < 0 || size > INT32_MAX) {
        return Result::CannotCreateFile;
    }

    const std::size_t count =
        static_cast<std::size_t>((size + desc_.cluster_size - 1) / desc_.cluster_size);
    const std::optional<std::vector<int32_t>> clusters = allocate_chain(count);
    if (!clusters) {
        return Result::CannotCreateFile;
    }

    std::vector<char> buffer(desc_.cluster_size);
    int64_t remaining = size;
    for (const int32_t cluster : *clusters) {
        const int64_t chunk = std::min<int64_t>(remaining, desc_.cluster_size);
        // The buffer is reused: without this the tail of the last cluster
        // would hold bytes of the previous one.
        std::fill(buffer.begin() + chunk, buffer.end(), 0);
        source.read(buffer.data(), chunk);
        // A short read (the host file shrank) is handled like a write error.
        if (!source
            || !write_bytes(cluster_offset(cluster), buffer.data(),
                            static_cast<int64_t>(buffer.size()))) {
            free_chain(*clusters);
            return Result::CannotCreateFile;
        }
        remaining -= chunk;
    }

    DirectoryItem item{};
    std::memcpy(item.name, target.name.data(), target.name.size());
    item.size = static_cast<int32_t>(size);
    item.start_cluster = clusters->empty() ? NO_CLUSTER : clusters->front();
    item.is_file = 1;
    if (!write_dir_item(target.parent, slot, item)) {
        free_chain(*clusters);
        return Result::CannotCreateFile;
    }
    return Result::Ok;
}

/*
 * Read-only on the disk, so nothing needs undoing on failure. The chain is
 * validated before the first byte goes out; one cluster in memory, so the
 * file size does not matter.
 */
Result FileSystem::read_file(std::string_view path, std::ostream& dest) {
    Location location;
    std::vector<int32_t> clusters;
    const Result opened = file_chain(path, location, clusters);
    if (opened != Result::Ok) {
        return opened;
    }

    std::vector<char> buffer(desc_.cluster_size);
    int64_t remaining = location.item.size;
    for (const int32_t cluster : clusters) {
        const int64_t chunk = std::min<int64_t>(remaining, desc_.cluster_size);
        // The tail of the last cluster after `size` is padding, not content.
        if (!read_bytes(cluster_offset(cluster), buffer.data(),
                        static_cast<int64_t>(buffer.size()))
            || !dest.write(buffer.data(), chunk)) {
            return Result::IoError;
        }
        remaining -= chunk;
    }
    return Result::Ok;
}

/*
 * The source is validated first, so a corrupted chain is never copied and
 * a missing source wins over a bad target. All checks run before the first
 * write; the order then mirrors create_file (clusters -> data -> entry), so
 * a crash leaves at worst leaked clusters. Whole clusters are copied: the
 * tail after `size` is padding that readers never return.
 */
Result FileSystem::copy_file(std::string_view source_path,
                             std::string_view target_path) {
    Location source;
    std::vector<int32_t> source_clusters;
    const Result opened = file_chain(source_path, source, source_clusters);
    if (opened != Result::Ok) {
        return opened;
    }

    PathTarget target;
    std::size_t slot = 0;
    const Result prepared = prepare_new_entry(target_path, target, slot);
    if (prepared != Result::Ok) {
        return prepared;
    }

    const std::optional<std::vector<int32_t>> clusters =
        allocate_chain(source_clusters.size());
    if (!clusters) {
        return Result::CannotCreateFile;
    }

    if (!copy_clusters(source_clusters, *clusters)) {
        free_chain(*clusters);
        return Result::CannotCreateFile;
    }

    DirectoryItem item{};
    std::memcpy(item.name, target.name.data(), target.name.size());
    item.size = source.item.size;
    item.start_cluster = clusters->empty() ? NO_CLUSTER : clusters->front();
    item.is_file = 1;
    if (!write_dir_item(target.parent, slot, item)) {
        free_chain(*clusters);
        return Result::CannotCreateFile;
    }
    return Result::Ok;
}

/*
 * Only the directory entry moves; the chain and the data stay where they
 * are. Within one directory the slot is renamed in place, a single write.
 * Between directories the new entry is written before the old one is
 * cleared: a crash in between leaves two names for one chain (a cross-link
 * a consistency check can find) but never loses the file. The reverse
 * order would lose it. The chain is not read, so it is not validated.
 */
Result FileSystem::move_file(std::string_view source_path,
                             std::string_view target_path) {
    Location source;
    const Result found = lookup(source_path, source);
    if (found == Result::IoError) {
        return Result::IoError;
    }
    // Same mapping as read_file: the assignment has only FILE NOT FOUND for
    // the source.
    if (found != Result::Ok || !source.item.is_file) {
        return Result::FileNotFound;
    }

    PathTarget target;
    std::size_t slot = 0;
    const Result prepared = prepare_new_entry(target_path, target, slot);
    if (prepared != Result::Ok) {
        return prepared;
    }

    DirectoryItem item = source.item;
    std::memset(item.name, 0, sizeof(item.name));
    std::memcpy(item.name, target.name.data(), target.name.size());

    if (target.parent == source.parent) {
        if (!write_dir_item(source.parent, source.slot, item)) {
            return Result::CannotCreateFile;
        }
        return Result::Ok;
    }

    if (!write_dir_item(target.parent, slot, item)) {
        return Result::CannotCreateFile;
    }
    if (!write_dir_item(source.parent, source.slot, DirectoryItem{})) {
        // Undo the new entry, so a failed mv does not leave a cross-link.
        write_dir_item(target.parent, slot, DirectoryItem{});
        return Result::IoError;
    }
    return Result::Ok;
}

/*
 * A diagnostic, so it shows the FAT as it is: unlike read_file it does not
 * check the chain length against the size. Only a chain that cannot be
 * followed (invalid cluster, cycle) is an error.
 */
Result FileSystem::info(std::string_view path, DirectoryItem& item,
                        std::vector<int32_t>& clusters) {
    clusters.clear();

    Location location;
    const Result found = lookup(path, location);
    if (found == Result::IoError) {
        return Result::IoError;
    }
    if (found != Result::Ok) {
        return Result::FileNotFound;
    }
    item = location.item;

    std::optional<std::vector<int32_t>> chain = read_chain(item.start_cluster);
    if (!chain) {
        return Result::IoError;
    }
    clusters = std::move(*chain);
    return Result::Ok;
}

/*
 * Clears the entry before freeing the chain: a crash in between only leaks
 * clusters, while the reverse order leaves an entry pointing to free
 * clusters that the next file would take. A corrupt chain is not followed
 * (it may run into another file's clusters), so its clusters leak, but the
 * entry is still removed.
 */
Result FileSystem::remove_file(std::string_view path) {
    Location location;
    const Result found = lookup(path, location);
    if (found == Result::IoError) {
        return Result::IoError;
    }
    if (found != Result::Ok || !location.item.is_file) {
        return Result::FileNotFound;
    }

    const std::optional<std::vector<int32_t>> clusters =
        read_chain(location.item.start_cluster);

    if (!write_dir_item(location.parent, location.slot, DirectoryItem{})) {
        return Result::IoError;
    }
    if (!clusters) {
        return Result::IoError;
    }
    if (!free_chain(*clusters)) {
        return Result::IoError;
    }
    return Result::Ok;
}

/*
 * Copy-on-write: the new run is linked and filled first, then the entry is
 * switched to it in one write (the commit point), then the old chain is
 * freed. A crash before the switch leaks the new run, after it the old
 * chain; the entry always points to a complete chain. The contiguity check
 * is not only a shortcut: without it a contiguous file on a nearly full
 * disk would get NO CONTIGUOUS SPACE. The entry is copied, not rebuilt, so
 * only start_cluster changes.
 */
Result FileSystem::defrag_file(std::string_view path) {
    Location location;
    std::vector<int32_t> old_clusters;
    const Result opened = file_chain(path, location, old_clusters);
    if (opened != Result::Ok) {
        return opened;
    }

    bool contiguous = true;
    for (std::size_t i = 1; i < old_clusters.size(); i++) {
        if (old_clusters[i] != old_clusters[0] + static_cast<int32_t>(i)) {
            contiguous = false;
            break;
        }
    }
    if (contiguous) {
        return Result::Ok;
    }

    const std::optional<int32_t> start = find_free_run(old_clusters.size());
    if (!start) {
        return Result::NoContiguousSpace;
    }
    std::vector<int32_t> new_clusters(old_clusters.size());
    for (std::size_t i = 0; i < new_clusters.size(); i++) {
        new_clusters[i] = *start + static_cast<int32_t>(i);
    }
    if (!link_chain(new_clusters)) {
        return Result::IoError;
    }

    if (!copy_clusters(old_clusters, new_clusters)) {
        free_chain(new_clusters);
        return Result::IoError;
    }

    DirectoryItem item = location.item;
    item.start_cluster = *start;
    if (!write_dir_item(location.parent, location.slot, item)) {
        free_chain(new_clusters);
        return Result::IoError;
    }

    if (!free_chain(old_clusters)) {
        return Result::IoError;
    }
    return Result::Ok;
}
