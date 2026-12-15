# Pseudo-FAT filesystem – design documentation

> Working draft, extended with every milestone.

## 1. Overview

The program emulates a simplified FAT filesystem stored in a single file on
the host (the *disk file*). The path to the disk file is the only program
argument. Until the disk is formatted, every command except `format` is
rejected.

Usage:

```
zos_fs <disk_file>
```

## 2. Source layout

| Directory       | Responsibility                                                     |
|-----------------|--------------------------------------------------------------------|
| `src/fs/`       | Filesystem core. Never prints; reports outcomes as `Result` values. |
| `src/shell/`    | Command loop, tokenizer, command table, argument parsing.           |
| `src/commands/` | Thin command handlers; print `to_message(result)`.                   |

Keeping the core free of I/O to the console means it can be tested on its
own and all user-facing messages are defined in one place.

Build: `src/fs/` is the static library `zos_core`, linked by the shell
(`zos_fs`), so another program (e.g. a test driver) can use the core
without the shell.

Comments (always multiline blocks above declarations):

- **Headers** document every declaration once, in Doxygen style: a summary
  sentence, then `@param` / `@return`. Fields, enum values and constants
  use a short trailing `//`.
- **`@return` with several result codes** lists one code per line, each
  with its condition; a wrapped condition is indented four more spaces:
  ```
   * @return Ok;
   *         PathNotFound if the parent does not exist;
   *         CannotCreateFile for a full directory, a full disk or a
   *             failed write
  ```
  A single outcome (`false on an I/O error`) stays on one line.
- **`.cpp`, anonymous-namespace helpers** have no header, so their
  `/** */` contract lives next to the definition.
- **`.cpp`, definitions of declared functions** repeat nothing from the
  header (two copies would drift apart). A non-obvious implementation
  decision gets a `/* */` note (single `*`: a note, not API documentation).
- Short `//` comments inside function bodies explain a single step.

### 2.1 Result codes (`fs/result.hpp`)

Every core operation returns an `enum class Result`. `to_message()` maps it to
the exact string required by the assignment:

| Result             | Message              | Typical cause                               |
|--------------------|----------------------|---------------------------------------------|
| `Ok`               | `OK`                 | success                                     |
| `FileNotFound`     | `FILE NOT FOUND`     | source item does not exist                  |
| `PathNotFound`     | `PATH NOT FOUND`     | target directory does not exist             |
| `Exist`            | `EXIST`              | name already taken                          |
| `NotEmpty`         | `NOT EMPTY`          | `rmdir` on a non-empty directory            |
| `CannotCreateFile` | `CANNOT CREATE FILE` | no free cluster, full directory, bad size   |
| `IoError`          | `I/O ERROR`          | disk file cannot be read (not in the spec)  |
| `InvalidName`      | `INVALID NAME`       | name too long or with forbidden characters  |
| `InvalidArgument`  | `INVALID ARGUMENT`   | argument not allowed: `rmdir /`, `outcp` onto the disk file, `format abc` |
| `NoContiguousSpace`| `NO CONTIGUOUS SPACE`| `defrag`: no run of adjacent free clusters  |

The spec allows messages that are more detailed or more precise, as long
as they contain at least the given form. Every case the spec lists keeps
its listed message; own values are added only for cases the spec does not
cover, such as `IoError`, `InvalidName` and `InvalidArgument`.

## 3. On-disk format

### 3.1 Layout

```
offset 0        40             40 + 4n        40 + 8n
| Description | FAT1 (n x 4 B) | FAT2 (n x 4 B) | cluster 0 | ... | cluster n-1 |
```

- Cluster size: 4096 bytes.
- Number of clusters: `n = (disk_size - 40) / (4096 + 8)` — every cluster
  costs 4096 bytes of data plus one 4-byte entry in each FAT.
- Cluster 0 always holds the root directory.

### 3.2 Description (superblock, 40 bytes)

| Field                | Type      | Meaning                                  |
|----------------------|-----------|------------------------------------------|
| `signature`          | `char[9]` | author's login `trybak`, zero-padded     |
| `reserved`           | `uint8_t[3]` | explicit padding to 4-byte alignment  |
| `disk_size`          | `int32_t` | total size in bytes                      |
| `cluster_size`       | `int32_t` | 4096                                     |
| `cluster_count`      | `int32_t` | number of data clusters `n`              |
| `fat_count`          | `int32_t` | entries per FAT (equals `cluster_count`) |
| `fat1_start_address` | `int32_t` | byte offset of FAT1                      |
| `fat2_start_address` | `int32_t` | byte offset of FAT2                      |
| `data_start_address` | `int32_t` | byte offset of cluster 0                 |

All fields are derived from `disk_size` by one function
(`make_description`), used both by `format` and when loading. A disk file is
accepted as formatted only if `disk_size >= MIN_DISK_SIZE` and the stored
superblock is byte-for-byte equal to the one recomputed from its
`disk_size`.

This matters because `fat_count` decides how much memory is allocated for
the FAT. Without the check, a corrupted superblock with
`fat_count = INT32_MAX` would request about 8 GB and the program would
abort with `std::bad_alloc`. Derived from `disk_size <= INT32_MAX`, the FAT
has at most about 523 000 entries (about 2 MB). Rule: never allocate based on
a size read from disk before validating it.

### 3.3 FAT

An array of `int32_t`, one entry per cluster. Entry `i` describes what
follows cluster `i`:

| Value                         | Meaning                          |
|-------------------------------|----------------------------------|
| `>= 0`                        | index of the next cluster        |
| `FAT_FILE_END` (INT32_MAX-2)  | last cluster of a file/directory |
| `FAT_UNUSED` (INT32_MAX-1)    | free cluster                     |
| `FAT_BAD_CLUSTER` (INT32_MAX-3) | cluster must not be used       |

A file is therefore a linked list of clusters: its directory entry stores
the first cluster, the FAT stores the rest of the chain. The links live in
the table, not inside the data clusters, so the chain can be followed in
memory and a cluster holds a full 4096 bytes of data.

FAT2 is a redundant copy of FAT1. Both are written on every change; only
FAT1 is read. A damaged FAT1 could be repaired from FAT2, which is also the
basis for a consistency check.

### 3.4 DirectoryItem (24 bytes)

| Field           | Type         | Meaning                                    |
|-----------------|--------------|--------------------------------------------|
| `size`          | `int32_t`    | file size in bytes, 0 for a directory      |
| `start_cluster` | `int32_t`    | first cluster of the item, `NO_CLUSTER` (-1) for an empty file |
| `name`          | `char[13]`   | 8.3 name as typed (with the dot), `\0`-terminated |
| `is_file`       | `uint8_t`    | 1 = file, 0 = directory                    |
| `reserved`      | `uint8_t[2]` | explicit padding                           |

An empty file owns no cluster. Real FAT stores 0 for this, because its
data clusters are numbered from 2; here cluster 0 is the root, so the
explicit sentinel `NO_CLUSTER` is used. It can never be a valid index, and
it is allowed only for a file of size 0.

A directory occupies one cluster, i.e. at most 4096 / 24 = 170 entries.
A slot is free when `name[0] == '\0'`, so a zeroed cluster is an empty
directory. Every directory contains `.` and `..` entries; in the root both
point to cluster 0, so `cd ..` in the root stays in the root (as in Unix).

#### Names

Names follow the 8.3 rule (base 1–8 characters, optional extension of at
most 3, one dot at most) and are stored exactly as typed: `"a.txt\0"`,
`"."`, `".."`. 8 + 1 + 3 + `\0` = 13 bytes. Names are case-sensitive as in
Unix: `Docs` and `docs` are different entries.

`is_valid_name` (`fs/name`) checks names of items the user creates.
Allowed characters are ASCII letters, digits, `_` and `-`; `.` and `..`
are rejected because they only exist as directory links. Non-ASCII
characters such as `č` are rejected on purpose: in UTF-8 they take 2–4
bytes, so the 8 + 3 limits would count bytes rather than characters, and
the same visible name can arrive as different byte sequences (precomposed
`č` vs `c` + combining caron, which macOS produces), so lookup by byte
comparison would miss it. Real FAT has the same restriction for 8.3 names
and stores anything else in separate long-file-name entries.

Real FAT stores names differently: uppercased and padded with spaces into
fixed fields, base at bytes 0–7 and extension at 8–10, without the dot
(`"A       TXT"`). Fixed offsets suited 1980s assembly code (an extension
check is a 3-byte compare at offset 8). Here every name comes from the user
and goes back to the user in dotted form, so the padded format would only
add an encoder and decoder; the dotted form needs just a validator and
`ls` prints names directly. The field layout follows the course's 2026
reference structures.

Unlike real FAT, the root also has `.` and `..`. Every directory then looks
the same and path resolution needs no special case for the root.

#### Directories as files

A directory is stored like a file whose content is an array of
`DirectoryItem` records. It owns one cluster (its parent's entry points to
it via `start_cluster`, the FAT marks it `FAT_FILE_END`); the filesystem
interprets the bytes as records instead of raw data.

Example: root contains directory `docs`, which contains `a.txt` (5000 B):

```
cluster 0 (root)              cluster 1 (docs)              clusters 2 -> 3 (a.txt)
| .     dir  start=0 |        | .     dir  start=1 |        | 4096 B | 904 B + unused |
| ..    dir  start=0 |        | ..    dir  start=0 |
| docs  dir  start=1 | -----> | a.txt file start=2 | -----> FAT: [2]=3, [3]=FAT_FILE_END
| (free slots ...)   |        | size=5000          |
FAT: [0]=FAT_FILE_END  [1]=FAT_FILE_END
```

- `size` is 0 for a directory because it has no meaning there. For a file,
  `size` tells how many bytes of the last cluster are valid data. A directory
  always spans exactly one cluster and its items are found by scanning the
  slots (`name[0] != '\0'`), so no length is needed. Real FAT uses the same
  convention.
- Path resolution: `/docs/a.txt` starts in cluster 0, finds `docs` with
  `is_file == 0`, continues in its `start_cluster`, finds `a.txt`.
  `..` is resolved the same way, as an ordinary entry pointing to the parent.
- Limits: 170 slots minus `.` and `..` = 168 user items per directory;
  one more yields `CANNOT CREATE FILE`. `rmdir` fails with `NOT EMPTY` if any
  slot other than `.`/`..` is used; on success the directory's cluster is
  freed in the FAT and its slot in the parent is zeroed.
- Extension: larger directories could span a FAT chain like files do; lookup
  would walk the chain and a full directory would allocate another cluster.

OS perspective: a directory is a mapping from names to the location of the
item's data, like a Unix directory maps names to inode numbers.

### 3.5 Binary representation

Structures are written to the disk file as raw bytes. To make their layout
independent of the compiler:

- only fixed-width types are used (`int32_t`, `uint8_t`, `char`), never
  `int` or `bool`, whose sizes are not fixed by the C++ standard;
- padding is declared explicitly as `reserved` fields;
- `static_assert` checks the struct sizes (40 and 24 bytes) at compile time.

Values are stored in the host byte order (little-endian on x86/ARM); the
disk file is not meant to be moved between architectures.

All sizes and offsets are signed 32-bit, which limits the disk to
2^31 - 1 bytes (just under 2 GB).

## 4. Runtime model

`FileSystem` owns the open disk file and keeps the superblock and FAT1 in
memory. Every modification is written through to the disk file immediately,
so the disk is always consistent and the state survives a restart.

On start-up the superblock and FAT1 are read and validated. A missing or
invalid disk file leaves the filesystem in the *unformatted* state.

### Memory management

The code never calls `new`/`delete` or `malloc`/`free`. Heap memory is owned
by standard containers, which release it in their destructors (*RAII*), so
no early `return` can leak:

| Owner                         | Heap memory                               |
|-------------------------------|-------------------------------------------|
| `FileSystem::fat_` (`std::vector<int32_t>`) | FAT1, `fat_count` × 4 B      |
| `fat`, `root` in `format`     | new FAT and one zeroed cluster buffer     |
| `disk_path_`, `disk_`         | path string, `fstream` internal buffer    |

Small fixed-size structures (`Description`, `DirectoryItem`) live on the
stack. `format` builds the new FAT in a local vector and hands it over with
`fat_ = std::move(fat)`, which transfers the buffer without copying.

### 4.1 `format`

`FileSystem::format(int64_t size)` creates an empty filesystem:

1. Reject sizes outside `MIN_DISK_SIZE`..`MAX_DISK_SIZE`
   (`CANNOT CREATE FILE`). The disk file is left untouched.
2. Compute the layout (section 3.1) and build the superblock, the FAT
   (all clusters `FAT_UNUSED`, root `FAT_FILE_END`) and the root cluster
   with `.` and `..`.
3. Reopen the disk file with `trunc`, which creates it if it is missing.
4. Write the superblock, FAT1, FAT2 and the root cluster, then write the
   last byte of the disk to extend the file to its full size.
5. Only if every write succeeded, take over the new state in memory.

Size limits:

- `MIN_DISK_SIZE` = 40 + 2 · 4 + 4096 = 4144 bytes, the smallest disk with
  one cluster (derived from the layout, not an arbitrary value).
- `MAX_DISK_SIZE` = `INT32_MAX`, because the superblock uses `int32_t`.
  `2047MB` is accepted, `2GB` is not.

Because `n` is rounded down, up to 4103 bytes at the end of the disk belong
to no cluster. The disk file still has exactly the requested size.

Like a real *quick format*, only metadata is written. Data clusters are not
cleared; the FAT marks them free. Extending the file by its last byte
creates a *sparse file*: `ls -l` reports the full size, `du` shows only the
blocks actually written.

### 4.2 Internal layers (private helpers of `FileSystem`)

Public operations work with paths; each layer below only calls the one
directly beneath it, so every detail of the on-disk format lives in one
place:

```
public operations     format, (mkdir, ls, cd, ...)          paths -> Result
directories           read_dir, write_dir_item, init_dir    DirectoryItem slots
clusters and FAT      cluster_offset, set_fat_entry,        cluster indices
                      allocate_cluster
bytes                 read_bytes, write_bytes               offsets in the disk file
```

Helpers that touch the disk or the FAT are private members. Helpers that
only work with data already in memory need no object state, so they are
free functions, grouped by what they know about:

- the directory format (`make_dir_cluster`, `item_name`, `find_entry`,
  `find_free_slot`) in `fs/directory`,
- the name and path syntax (`is_valid_name`, `split_path`) in `fs/name`,
- the superblock layout (`make_description`) in an anonymous namespace in
  `filesystem.cpp`, its only user.

`directory.hpp` and `name.hpp` are internal to `src/fs/`; the shell and the
commands see only `filesystem.hpp`. Grouping by topic instead of one
"utils" file keeps each module cohesive: it changes for one reason only.

The class itself is implemented in several files, one per layer
(decision 2026-10-25: one class, no new classes):

| File             | Contents                                                |
|------------------|---------------------------------------------------------|
| `filesystem.cpp` | construction, loading and validating metadata, `format` |
| `fs_storage.cpp` | bytes, FAT, directory slots                             |
| `fs_paths.cpp`   | path resolution (4.3)                                   |
| `fs_dir_ops.cpp` | `mkdir`, `rmdir`, `ls`, `cd`                            |

- **Bytes.** `read_bytes` / `write_bytes` clear the stream's fail bit after
  an error, so one failed operation does not make all later ones fail.
- **FAT.** `set_fat_entry` is the only way to change the FAT. It writes the
  entry to FAT1, then FAT2, and updates the in-memory copy only after both
  writes succeeded, so memory never claims a state that is not on disk. A
  crash between the two writes leaves FAT1 new and FAT2 old; the mismatch
  is detectable by a consistency check.
- **Allocation** is first-fit: the first `FAT_UNUSED` cluster is marked
  `FAT_FILE_END` and returned, O(n) over the FAT. Alternatives are next-fit
  (continue from the last allocated cluster) or a free-cluster bitmap; both
  are faster but add state that must stay consistent with the FAT.
  First-fit keeps data at the start of the disk. The cluster is not
  cleared; its new owner writes it.
- **Chains** (for files, M3): `allocate_chain(n)` first only *counts* n
  free clusters, so a file larger than the free space fails before any
  write. Then it links them (first-fit, so a chain can be fragmented, e.g.
  1,2,3,6,7 after a deletion; `defrag` fixes that). If a FAT write fails,
  every entry up to and including the failed one is reset: `set_fat_entry`
  may have written FAT1 before FAT2 failed, and FAT1 is what gets loaded.
  `read_chain(start)` follows the links and rejects a corrupted chain
  (`I/O ERROR`): every link must be a valid cluster number (this also
  rejects `FAT_UNUSED` / `FAT_BAD_CLUSTER`), and a chain longer than
  `cluster_count` must contain a cycle. Whether the chain length matches
  the file size is checked by the caller, which knows the size.
  `free_chain` marks the clusters `FAT_UNUSED`.
- **Directories** are read as a whole cluster (one I/O, then an array
  search) but written one 24-byte slot at a time: adding an item fills a
  free slot, removing one writes a zeroed item. The slot count is
  `cluster_size / 24` = 170; the remaining 16 bytes are unused.
  `init_dir` writes an empty directory with `.` and `..`, built by the same
  `make_dir_cluster` that `format` uses for the root.
- **Names** are compared case-sensitively. `item_name` bounds the name by
  the 13-byte field, so a corrupted name without `\0` cannot be read past
  the item.

**Write order.** Operations that create an item will write the pointed-to
data before the pointer: allocate the cluster in the FAT, write its
content, then add the entry to the parent directory. A crash at any point
leaves at worst a leaked cluster (used in the FAT, referenced by nothing),
never an entry pointing to garbage. This is the idea behind *ordered
writes*; journaling file systems solve the same problem more generally.

**Error mapping.** The helpers report I/O errors as `false` / `nullopt`.
A failed read is reported as `I/O ERROR` (see 2.1). A failed write while
creating something stays `CANNOT CREATE FILE`, which the spec defines for
that case.

### 4.3 Path resolution

```
public operations     mkdir, cd, ls, ...
paths                 resolve_dir, lookup -> resolve_parent -> walk
directories           read_dir, ...
```

Every command that takes a path uses one of these functions, so no command
parses paths itself:

| Function         | Result                                         | Used by                         |
|------------------|------------------------------------------------|---------------------------------|
| `resolve_dir`    | cluster of the directory the whole path names  | `cd`, `ls`                      |
| `resolve_parent` | parent directory + last name (not looked up)   | `mkdir`, `rmdir`, `lookup`, `prepare_new_entry` |
| `lookup`         | the existing item the whole path names (file or directory) | `info`, `rm`, `mv`, `file_chain` |
| `prepare_new_entry` | parent + free slot for a new file; checks only, writes nothing | `incp` (`create_file`), `cp`, `mv` |
| `file_chain`     | an existing file + its chain, validated against the size | `outcp`, `cat` (`read_file`), `cp` |

`resolve_parent` exists because the last name of `mkdir /a/new` must not
exist yet. It does not decide whether the name must exist: `mkdir` wants it
absent, `rmdir` present. That decision belongs to the command, which keeps
the resolver reusable.

`lookup` is `resolve_parent` plus finding the last name, for commands that
need an existing item of either type. It returns `PATH NOT FOUND` both for a
missing parent and a missing name; the caller maps it (`read_file` to
`FILE NOT FOUND`) and checks the item type itself. Besides the entry it
returns where the entry lives (`Location`: parent directory cluster and
slot), so a command that changes the entry, such as `rm`, writes that slot
directly instead of searching the directory again. The slot stays valid
because nothing else changes the directory between the lookup and the
write (single-threaded shell).

The two file helpers sit on top and are shared by the commands that create
or read a file. `prepare_new_entry` runs every check of a new file (parent,
trailing `/`, `EXIST`, name, free slot) before anything is allocated.
`file_chain` finds a source file and rejects a corrupted chain or one whose
length does not match the size, before the first byte is read.

Algorithm (`walk`): start in the root for a path starting with `/`, in the
current directory otherwise; for each component read the directory, find
the entry by name and continue in its `start_cluster`. A missing component
or a file in the middle gives `PATH NOT FOUND`. `.` and `..` are ordinary
entries on disk, so they need no special case. Cost: one cluster read and
up to 170 name comparisons per component.

Rules, chosen to match Linux:

- Empty components are skipped: `a//b` = `a/b`, `docs/` = `docs`.
- A trailing `/` means the item must be a directory (`cat a.txt/` fails on
  Linux with "Not a directory"); `resolve_parent` reports it as
  `must_be_dir` and the command checks it; `lookup` checks it itself
  (a file behind a trailing `/` is not found).
- `/` has no last name and is treated as `/.`, so `mkdir /` gives `EXIST`
  as on Linux, with no special case in the command.
- `..` in the root stays in the root (the root's `..` points to itself).

A corrupted entry whose `start_cluster` lies outside the data area is
reported as `PATH NOT FOUND` instead of being followed.

**Current directory.** `cwd_` (a cluster) is a member of `FileSystem`,
starts at the root and is reset by `format`. It is not stored on disk:
after a restart the program starts in `/`, as the spec requires.

**Current path.** `cwd_path_` caches the absolute path of `cwd_` (e.g.
`/a/b`) for `pwd` and the shell prompt. It is changed together with
`cwd_`: `cd` updates it from its argument, `format` and `rmdir` of the
current directory reset it to `/`. The cache cannot go stale because no
other command changes a directory's path: `mv` and `cp` work on files
only. Alternative: rebuild the path on demand by walking `..` up to the
root and looking up each directory's name in its parent (classic Unix
`getcwd`). No duplicated state, but several directory reads per prompt and
more code; the cache was chosen for simplicity. A directory `mv` would
have to update `cwd_path_` or switch to the rebuild.

OS perspective: this is Linux's path lookup (`namei`, `link_path_walk`):
component-by-component lookup in each directory. Real kernels cache
results in the dentry cache and handle symlinks, mount points and
permissions on the way. In a real OS the current directory belongs to the
process (Linux: `task_struct->fs`), not to the filesystem; our
`FileSystem` plays both roles because there is only one process.

Extending it: a lookup cache would be a map `(dir cluster, name) ->
cluster` inside `FileSystem`, cleared by `rmdir`/`mv`; commands would not
change.

### 4.4 `mkdir`

`FileSystem::mkdir(path)`, handler `cmd_mkdir` in `commands/dir_commands`.

```
1. resolve_parent(path)               -> PATH NOT FOUND / I/O ERROR
2. read_dir(parent)                   -> I/O ERROR
3. name already in parent             -> EXIST
4. !is_valid_name(name)               -> INVALID NAME
5. no free slot in parent             -> CANNOT CREATE FILE
6. allocate_cluster()                 -> CANNOT CREATE FILE  (disk full)
7. init_dir(new, parent)              \  on failure: free the cluster,
8. write_dir_item(parent, slot, item) /  CANNOT CREATE FILE
-> OK
```

- **Checks before writes.** Steps 1-5 only read, so a rejected `mkdir`
  changes nothing and needs no undo. Only a failed write (7, 8) rolls back
  the allocation.
- **Write order** follows 4.2: FAT, then the new cluster, then the entry in
  the parent. A crash leaves at worst a leaked cluster.
- **EXIST before the name check**, so `.` and `..` (invalid as new names,
  but existing) give `EXIST`. Together with `/` resolving to `/.`, the
  command needs no special case for `mkdir /`, `mkdir .` or `mkdir a/..`,
  which all fail with `EXIST` as on Linux.
- **Invalid names** (`verylongname`, `a*b`) give `INVALID NAME`. The spec
  defines no message for this case; a separate code tells "fix your input"
  apart from "the filesystem is full", which stays `CANNOT CREATE FILE`.
- The name taken by a file also gives `EXIST`: names are unique within a
  directory regardless of type.
- A trailing `/` (`mkdir new/`) is accepted; the new item is a directory.

OS perspective: Linux `mkdir(2)` does the same steps inside the kernel:
path lookup of the parent, `EEXIST` check, inode + data block allocation,
initialisation with `.` and `..`, then linking the name into the parent.

### 4.5 `rmdir`

`FileSystem::rmdir(path)`, handler `cmd_rmdir` in `commands/dir_commands`.

```
1. resolve_parent(path)               -> PATH NOT FOUND / I/O ERROR
2. name is "." or ".."                -> INVALID ARGUMENT
3. walk(parent, {name})               -> PATH NOT FOUND / I/O ERROR
4. read_dir(child)                    -> I/O ERROR
5. used slot other than . and ..      -> NOT EMPTY
6. remove_dir_item(parent, name)      -> I/O ERROR
7. set_fat_entry(child, FAT_UNUSED)   -> I/O ERROR
8. child == cwd_: cwd_ = root, cwd_path_ = "/"
-> OK
```

- **`.` and `..` are rejected first.** They are real entries, so without
  the check `rmdir .` in an empty directory would zero its own `.` slot and
  free the current directory's cluster. `/` resolves to `/.`, so
  `rmdir /` is covered by the same check.
- **`walk` for the last component** reuses its checks: a missing name, a
  file (`rmdir a.txt`) and a start cluster outside the data area all give
  `PATH NOT FOUND`, as for every other path component.
- **Empty** means no used slot except `.` and `..`. `read_dir` returns all
  `dir_capacity()` slots, so emptiness is a scan for `name[0] != '\0'`,
  not a count of the returned items.
- **Checks before writes**, as in `mkdir`: steps 1-5 only read.
- **Write order is the reverse of `mkdir`**: first the entry in the parent
  is zeroed (the directory becomes unreachable), then its cluster is freed.
  A crash in between leaves a leaked cluster. The opposite order could
  leave an entry pointing to a free cluster that the next allocation
  overwrites. Rule: a crash may leak space, never leave a reference to
  garbage.
- **Current directory.** Removing it moves `cwd_` to the root, so `cwd_`
  never points to a freed cluster. Linux keeps the process in the deleted
  directory instead; we have no reference counting to support that. Only
  `cwd_` itself needs the check: any ancestor of `cwd_` contains the path
  to it, so it is never empty and fails with `NOT EMPTY`.

OS perspective: Linux `rmdir(2)` returns `EINVAL` for `.`, `ENOTEMPTY` for
a non-empty directory and `ENOTDIR` for a file. The inode is freed only
when no process holds it, which is why a removed working directory still
works there.

### 4.6 `ls`

`FileSystem::ls(path, items)`, handler `cmd_ls` in `commands/dir_commands`.

```
cmd_ls: no argument -> path "."
1. resolve_dir(path)                  -> PATH NOT FOUND / I/O ERROR
2. read_dir(cluster)                  -> I/O ERROR
3. keep used slots except . and ..
-> cmd_ls prints "FILE: name" / "DIR: name" per item
```

- **The core returns data, the handler prints.** `ls` fills a vector of
  `DirectoryItem`s; only `cmd_ls` knows the output format. A detailed
  listing (`ls -l`) would change only the handler: `size` and
  `start_cluster` are already in each item.
- **No argument means `"."`.** The current directory is reached through
  its own `.` entry, so the core has no special case for an empty path.
- **`.` and `..` are hidden**, as in the assignment's example and Unix
  `ls` without `-a`. Code that needs raw slots uses `read_dir`.
- **Slot order, unsorted.** A freed slot is reused by the next item, so
  after `rmdir b`, `mkdir d` the new `d` is listed where `b` was.
- **A file gives `PATH NOT FOUND`** (`resolve_dir` rejects files); Unix
  `ls file` prints the file's name instead. An empty directory prints
  nothing.

OS perspective: Unix `ls` is a user program, not a system call. It reads
entries with `opendir`/`readdir` (`getdents(2)`), which also return the
entries in on-disk order, and sorts them itself.

### 4.7 `pwd`

Handler `cmd_pwd` in `commands/dir_commands`: prints `cwd_path()`, the
cached path from §4.3, and cannot fail. The interactive shell shows the
same path in its prompt (`/a/b> `), or just `> ` before `format`.

OS perspective: Linux `getcwd(2)` builds the path from the dentry cache;
the shell's `$PWD` is a separate string cache kept by the shell, which is
the same idea as `cwd_path_`.

### 4.8 `cd`

`FileSystem::cd(path)`, handler `cmd_cd` in `commands/dir_commands`.

```
1. resolve_dir(path)                  -> PATH NOT FOUND / I/O ERROR
2. build the new path string:
   start: "/" if path starts with '/', else cwd_path_
   per component from split_path:
     "."   -> nothing
     ".."  -> cut at the last '/' ("/" if that is index 0)
     name  -> append, with '/' unless the path is "/"
3. cwd_ = cluster, cwd_path_ = new path
```

- **Check first, change state last.** Both fields are assigned only after
  `resolve_dir` succeeded, and together, so a failed `cd` leaves the
  shell exactly where it was and `cwd_path_` always names `cwd_`.
- **Two ways to the same answer.** `cwd_` follows the `..` entries on
  disk; the string follows plain path rules. They agree because
  directories never move (§4.3). Root's `..` points to root and the string
  rule keeps `/`, so `cd ..` in the root agrees too.
- **The string is built from components, not copied.** `split_path`
  drops empty components, so `/a//b/` gives `/a/b` without `//` or a
  trailing `/`. The slash position is looked up again on every `..`,
  because each appended name moves it (`cd a/..` from `/a` gives `/a`).
- **A file gives `PATH NOT FOUND`** (`resolve_dir` rejects files).

Tested cases: `..` first, in the middle and at the root; absolute paths
with `..` (`cd /..`, `cd /a/..`); `cd a/../a/./`; a missing directory;
`rmdir` of the current directory resets the prompt to `/`.

OS perspective: `chdir(2)` resolves the path in the kernel and stores a
reference to the directory's inode in the process, not a string. The
shell's `cd` builtin then updates `$PWD` itself, logically (`cd ..`
drops the last name of `$PWD`), which is the same split as `cwd_` and
`cwd_path_`.

### 4.9 `incp`

`FileSystem::create_file(path, source, size)` in `fs/fs_file_ops.cpp`,
handler `cmd_incp` in `commands/file_commands`.

```
handler:
1. host file is not a regular file / cannot be opened -> FILE NOT FOUND
2. size = file_size(host file), open as binary stream
create_file:
3. resolve_parent(path)               -> PATH NOT FOUND / I/O ERROR
4. path ends with '/'                 -> PATH NOT FOUND
5. name taken                         -> EXIST
6. invalid name                       -> INVALID NAME
7. no free slot, size > INT32_MAX     -> CANNOT CREATE FILE
8. allocate_chain(ceil(size / cluster_size))  -> CANNOT CREATE FILE
9. per cluster: read up to one cluster from the stream, zero the rest,
   write the whole cluster            -> free_chain, CANNOT CREATE FILE
10. write the directory entry (last)  -> free_chain, CANNOT CREATE FILE
```

- **`s2` is the full target path including the new name** (assignment:
  "Příkazy pracují vždy s úplnou cílovou cestou včetně názvu výsledného
  souboru"). `incp a.txt /docs` with an existing `/docs` gives `EXIST`,
  it does not copy into `/docs`.
- **The core never sees host paths.** The handler opens the host file and
  passes an `std::istream` and its size. `FILE NOT FOUND` is decided
  before the filesystem is touched, and the core can be tested with an
  `std::istringstream`. `outcp` mirrors this with an `std::ostream`.
  A host directory is rejected by `is_regular_file`, because opening a
  directory as a stream does not fail on every system.
- **Streaming, one cluster in memory.** Memory use does not depend on the
  file size. A read error midway (the file shrank after its size was
  taken) uses the same rollback as a disk write error: `free_chain`.
- **Link last.** All checks run before the first write. `allocate_chain`
  reserves the clusters in the FAT, then the data is written, then the
  entry. Until the entry exists nothing references the clusters, so a
  crash leaves at worst leaked clusters, never an entry pointing to
  unwritten data.
- **Zero-padded tail.** The last cluster is written whole. A file owns its
  whole last cluster (internal fragmentation, ~half a cluster per file on
  average), so whatever is left in the tail stays there; zeroing it keeps
  old data of deleted files out of the new file.
- **Empty file:** `size = 0` allocates nothing, `start_cluster = NO_CLUSTER`.
- **Host read error midway gives `CANNOT CREATE FILE`**, not `I/O ERROR`,
  which is reserved for the disk file.

Tested cases: 5000 B (2 clusters, zero tail), exactly 4096 B (1 cluster),
empty file, missing source, a directory as source, existing name, an
existing directory as target, missing parent, trailing '/', invalid name,
a file larger than the free space (rejected, no clusters leaked).

The end of a file is given by `size`, not by a terminator: data may
contain any byte, including 0, and the zero padding after `size` is never
part of the file. Readers (`cat`, `outcp`) must stop after `size` bytes.

OS perspective: `cp` from the host into a mounted FAT volume does the
same in the kernel: `open(O_CREAT)` creates the entry, `write` allocates
clusters as data arrives. Real FAT links the entry first and updates its
size at the end; a crash there leaves "lost clusters" or a truncated file,
which `fsck.fat` / `chkdsk` repairs.

### 4.10 `outcp`

`FileSystem::read_file(path, dest)` in `fs/fs_file_ops.cpp`, handler
`cmd_outcp` in `commands/file_commands`.

```
handler:
0. target is the disk file itself     -> INVALID ARGUMENT
1. open "<target>.tmp" for writing (binary) -> PATH NOT FOUND
read_file:
2. lookup(path)                       -> I/O ERROR passes through,
                                         anything else FILE NOT FOUND
                                         (missing parent or name, file
                                         with a trailing '/')
3. name is a directory                -> FILE NOT FOUND
4. read_chain(start_cluster)          -> I/O ERROR (invalid / cycle)
5. size < 0 or chain length != ceil(size / cluster_size) -> I/O ERROR
6. per cluster: read the whole cluster, write min(remaining, cluster)
   bytes to the stream                -> I/O ERROR
handler:
7. close the stream; a failed close   -> I/O ERROR
8. rename "<target>.tmp" -> target    -> I/O ERROR
9. any result other than OK           -> remove "<target>.tmp"
```

- **Error codes follow the assignment:** only `FILE NOT FOUND` (no
  source) and `PATH NOT FOUND` (no target path). A missing parent of the
  source is still "no source", so `read_file` maps `PATH NOT FOUND` from
  `lookup` to `FILE NOT FOUND`. `PATH NOT FOUND` belongs to the host
  target and is decided by the handler.
- **Read-only on our disk.** `outcp` allocates and writes nothing in the
  filesystem, so it cannot run out of space and needs no rollback there.
- **Corruption is caught before the first byte.** `read_chain` returns the
  whole chain up front; together with the length check against `size`, a
  broken chain fails before anything is written. A chain that is too long
  is corruption too (wrong size or a lost tail), not something to skip.
- **Write to a temp file, then rename.** The core takes an
  `std::ostream`, never a host path, so the handler must open a host file
  before the core knows whether the source exists. Writing straight to
  the target would truncate an existing file on open and lose it on any
  failure. Instead the data goes to `<target>.tmp`, which replaces the
  target by `rename` only after everything succeeded; on failure only the
  temp file is removed. `rename` is atomic within one filesystem (POSIX),
  so the target is always either the whole old file or the whole new
  one. This differs from Unix `cp`, which opens the source first and
  then overwrites the target in place (same inode, keeps hard links and
  permissions, but leaves a partial file on a midway failure). Rejected:
  a separate lookup before opening (`cp`-like, needs a second public core
  function and still loses data midway) and deleting the target on
  failure (destroys an existing file when the source is missing).
- **The disk file is never a target.** The rename would replace the disk
  file under the running program: the open stream keeps writing to the
  old, unlinked file, every later change is lost and the next start finds
  no filesystem. `std::filesystem::equivalent` compares device and inode,
  so `./disk.img`, a symlink and a hard link are refused too; a target that
  does not exist yet cannot be the disk. The check belongs to the handler,
  as the core never sees host paths; `FileSystem::disk_path()` exposes the
  path the shell was started with. `INVALID ARGUMENT` (§2.1), because the
  path exists and the spec has no message for an operation that is not
  allowed.
- **`close()` is checked.** `std::ofstream` is buffered: the last bytes
  reach the host disk only on `close()`, so a full host disk may show up
  only there.

Tested cases (manual, via the shell): 10000 B random data and an empty
file round-trip byte-identical through `incp` + `outcp`; missing source,
a directory as source and a missing source parent give `FILE NOT FOUND`,
leave an existing target unchanged and no `.tmp` behind; a missing host directory gives `PATH NOT FOUND`.

OS perspective: copying out of a mounted volume is `read` on the source
plus `write` on the target; the kernel follows the FAT chain cluster by
cluster and stops at the size stored in the directory entry, the same as
`read_file`.

### 4.11 `cat`

Handler `cmd_cat` in `commands/file_commands`; the core work is
`read_file` (§4.10) with `std::cout` as the stream.

```
1. read_file(path, std::cout)         -> FILE NOT FOUND / I/O ERROR (§4.10)
2. OK: print "\n" after the content; no "OK" line
3. otherwise: print the error message
```

- **The content is the success output.** The assignment lists only the
  content and `FILE NOT FOUND` as results, like `ls` and `pwd`, which also
  print data instead of `OK`. The trailing newline keeps the next prompt
  on its own line when the file does not end with one.
- **Streamed, not buffered.** The content goes straight to stdout in
  cluster-sized chunks, so memory stays constant regardless of file size.
  Buffering the whole file first would make the output all-or-nothing, at
  the cost of holding the file in RAM. It is not needed: `read_file`
  validates the chain and its length before the first byte, so every
  detectable corruption prints nothing but `I/O ERROR`. This is the same
  model as Unix `cat` (`read`/`write` loop with a fixed buffer).
- **Known limitation:** a host read error in the middle of the file leaves
  the content already printed, and `I/O ERROR` follows on the same line.
  Unix `cat` reports the same case on stderr; the assignment has a single
  output stream. The temp-file trick of `outcp` does not apply, because a
  terminal cannot be rolled back.

Tested cases (manual, via the shell): content without a trailing newline,
an empty file (empty line), a missing file, a directory and a path with a
trailing `/` (all `FILE NOT FOUND`).

### 4.12 `info`

`FileSystem::info(path, item, clusters)` in `fs/fs_file_ops.cpp`, handler
`cmd_info` in `commands/file_commands`.

```
info:
1. lookup(path)                       -> I/O ERROR passes through,
                                         anything else FILE NOT FOUND
2. read_chain(start_cluster)          -> I/O ERROR (invalid / cycle)
handler:
3. file: "<path> - file - size: N B - clusters: 2,3,4" ("none" if empty)
   dir:  "<path> - dir - cluster: 12"
```

- **Data in the core, text in the handler.** `info` returns the directory
  entry and the chain, like `ls` returns items; the output format lives
  only in the handler. Exposing `read_chain` instead would leak
  `start_cluster` and `NO_CLUSTER` into the shell.
- **The FAT as it is.** The assignment grades that the output "matches the
  real state of the FAT", so both files and directories go through
  `read_chain`, not just `start_cluster`. Unlike `read_file`, `info` does
  not check the chain length against the size: it is a diagnostic tool and
  shows a mismatch instead of hiding it. Only a chain that cannot be
  followed is an error, as nothing truthful can be printed.
- **The typed path is printed**, not the stored name, so `info /` shows
  `/` and not the root's `.` entry.
- **One argument, one line.** `a1/s1` in the assignment means "a1 or s1";
  the two sample lines are the two possible outcomes.

Tested cases (manual, via the shell): a multi-cluster file, a one-cluster
file, an empty file (`clusters: none`), a directory, `/`, a missing path
and a file with a trailing `/` (both `FILE NOT FOUND`).

### 4.13 `rm`

`FileSystem::remove_file(path)` in `fs/fs_file_ops.cpp`, handler `cmd_rm`
in `commands/file_commands`.

```
1. lookup(path)                       -> I/O ERROR passes through,
                                         anything else FILE NOT FOUND
2. not a file                         -> FILE NOT FOUND
3. read_chain(start_cluster)          (FAT in RAM, no disk access)
4. clear the entry (parent, slot)     -> I/O ERROR
5. chain from 3 invalid               -> I/O ERROR (clusters leak)
6. free_chain                         -> I/O ERROR
```

- **Unlink before freeing**, as in `rmdir`: a crash between the two
  writes only leaks clusters. The reverse order would leave an entry
  pointing to free clusters that the next `incp` gives a second owner.
- **A corrupt chain still removes the name.** The user asked for the name
  to go, and the entry can be cleared safely. The clusters cannot: a
  cross-linked chain may run into another file, so following it would
  free part of a healthy file. They are leaked and `I/O ERROR` reports
  the corruption. A consistency check (like FAT's lost clusters in
  `chkdsk`) could reclaim them later.
- **The slot from `lookup`** is written directly with a zeroed item, no
  second search by name.
- **An empty file** owns no cluster: `read_chain(NO_CLUSTER)` is an empty
  chain and there is nothing to free.

OS perspective: Linux `rm` calls `unlink(2)`, which removes the directory
entry; the inode and its blocks are freed when the link count drops to 0
and no process has the file open. Without inodes or hard links our entry
is the file, so the chain is freed right away.

### 4.14 `cp`

`FileSystem::copy_file(source, target)` in `fs/fs_file_ops.cpp`, handler
`cmd_cp` in `commands/file_commands`.

```
1. file_chain(source)                 -> FILE NOT FOUND / I/O ERROR
2. prepare_new_entry(target)          -> PATH NOT FOUND / EXIST /
                                         INVALID NAME / CANNOT CREATE FILE /
                                         I/O ERROR
3. allocate_chain(source chain length) -> CANNOT CREATE FILE
4. per cluster: read source, write copy -> CANNOT CREATE FILE (free_chain)
5. write the entry                    -> CANNOT CREATE FILE (free_chain)
```

- **Target = full path including the name**, as for `incp` (spec: commands
  always work with the full target path). `cp a.txt /docs` with an
  existing `/docs` gives `EXIST`; `cp a.txt a.txt` too, from the same check.
- **Source first.** A missing source wins over a bad target (the spec lists
  `FILE NOT FOUND` first), and a corrupted chain is rejected before anything
  is allocated, so corruption is never copied.
- **Checks before writes, entry last**, as in `incp`: a failure after step 3
  frees the new chain, and a crash leaves at worst leaked clusters.
- **Whole clusters are copied**, padding included: the copy gets the same
  cluster count and `size`, and readers stop at `size`. One 4 KB buffer,
  so the file size does not matter for memory.
- **A mid-copy failure is `CANNOT CREATE FILE`**, whether the read or the
  write failed: the command could not create the copy.
- **The copy owns its own clusters.** Sharing the source's chain (a
  *reflink*, copy-on-write as in Btrfs/APFS) would need a reference count
  per cluster; without one, `rm` of either file would free the other's
  data.

Rejected: `read_file` into a `std::stringstream` and `create_file` from it.
Less code, but the whole file sits in RAM.

OS perspective: Unix `cp` reads and writes through the page cache, block
by block, like the loop here; `copy_file_range(2)` lets the kernel copy
without passing the data through user space, and on Btrfs/XFS it can share
the blocks (reflink).

### 4.15 `mv`

`FileSystem::move_file(source, target)` in `fs/fs_file_ops.cpp`, handler
`cmd_mv` in `commands/file_commands`.

```
1. lookup(source), must be a file     -> FILE NOT FOUND / I/O ERROR
2. prepare_new_entry(target)          -> PATH NOT FOUND / EXIST /
                                         INVALID NAME / CANNOT CREATE FILE /
                                         I/O ERROR
3. new entry = source entry with the target name
4a. same parent: rewrite the source slot        -> CANNOT CREATE FILE
4b. other parent: write the new slot            -> CANNOT CREATE FILE
                  clear the source slot         -> I/O ERROR (new slot cleared again)
```

- **Only the entry moves.** A file's parent is the directory whose cluster
  holds its entry; there is no parent field. `size`, `start_cluster` and
  `is_file` are copied unchanged, the FAT and the data are not touched, so
  `mv` of any file size costs one or two 24-byte writes.
- **Rename in place.** Within one directory the slot is rewritten with the
  new name: one write, no intermediate state.
- **Write order between directories: new entry first.** A crash between
  the two writes leaves two entries pointing to one chain (a cross-link).
  Nothing is lost and a consistency check (like `fsck`, not implemented
  here) could find two entries with the same `start_cluster`, but `rm` of either name would free clusters the other
  still uses. The reverse order would leave no entry: the file is lost and
  its clusters leak. Keeping the user's data was preferred. A failed clear
  of the old slot removes the new entry again, so a reported failure leaves
  no cross-link.
- **Files only** (the spec moves "soubor"). Moving a directory would also
  need its `..` entry rewritten, a check that it is not moved into its own
  subtree, and an update of `cwd_path_` (§4.3).
- **The chain is not validated**: `mv` does not read the data, so a
  corrupted file can be moved (and removed with `rm`), not read.
- **Target = full path including the name**, as for `cp`; an existing name
  gives `EXIST`, also for `mv a a`.
- Known limitation: `prepare_new_entry` requires a free slot, so a rename
  inside a full directory (168 items) gives `CANNOT CREATE FILE` although
  the in-place rewrite would need none.

OS perspective: `rename(2)` within one filesystem changes only directory
entries, like here; the inode's link count makes the "new entry first"
order safe on Unix, and journaling makes the whole rename atomic. Across
filesystems `mv` falls back to copy + delete.

### 4.16 `defrag` (extra command)

`FileSystem::defrag_file(path)` in `fs/fs_file_ops.cpp`, handler
`cmd_defrag` in `commands/file_commands`. Prints `OK` or the error
message; the result is checked with `info` (spec).

```
1. file_chain(path)                   -> FILE NOT FOUND / I/O ERROR
2. chain already contiguous           -> OK, nothing written
   (also an empty or one-cluster file)
3. find_free_run(n)                   -> NO CONTIGUOUS SPACE
4. link_chain(new run)                -> I/O ERROR
5. copy_clusters(old, new)            -> I/O ERROR (free new run)
6. rewrite the entry's start_cluster  -> I/O ERROR (free new run)
7. free_chain(old)                    -> I/O ERROR (old chain leaks)
```

- **Copy-on-write.** The file is copied to a new run of `n` adjacent free
  clusters (first-fit, so the lowest such run), then the entry is switched
  to it. Readers reach the data only through the entry, and the switch is
  one 24-byte write instead of `n` FAT writes, so it is the commit point:
  before it the file is the old chain, after it the new one, never a mix.
  A crash before the switch leaks the new run, after it the old chain.
  Databases call the same idea *shadow paging*.
- **The contiguity check is required, not an optimisation.** Without it a
  contiguous file on a nearly full disk would get `NO CONTIGUOUS SPACE`
  for a no-op.
- **`NO CONTIGUOUS SPACE`** is an own result code (precedent 2026-10-25):
  enough clusters may be free in total, just not adjacent. The spec
  assumes enough space, so other files are never moved.
- **A failed write did not land.** Like `incp`, `cp` and `mv`, a failure
  before the commit point frees the new run; this assumes the failed
  entry write left the old entry intact. A torn write is outside the
  model (no journal).
- **Only the entry changes**: it is copied and only `start_cluster` is
  rewritten, so `size` and the name stay as they were.

Rejected: in-place defragmentation (swap clusters so the file ends where
it starts). It needs only one free cluster, but every swap evicts another
file's cluster and must update that file's chain, with a commit point per
step. More complex, and the spec allows assuming free space. This is the
answer to "how would you improve it".

OS perspective: ext4 defragments online with `e4defrag`, which uses the
same copy-then-switch idea (`EXT4_IOC_MOVE_EXT` copies to new blocks and
swaps the extents atomically); FAT tools such as the old Windows
`defrag` moved clusters in place, which is why they could work on almost
full disks.

### 5.1 Size argument (`shell/size_parser`)

`parse_size()` converts the argument of `format` to bytes.

| Input            | Bytes                     |
|------------------|---------------------------|
| `600MB`, `600`   | 600 · 1024²               |
| `512KB`          | 512 · 1024                |
| `1GB`            | 1 · 1024³                 |

- A number without a unit means MB (the spec always uses MB).
- Units are binary and case-insensitive (`mb` works too).
- Anything that is not `<digits>[KB|MB|GB]` is a syntax error (`nullopt`):
  empty input, a sign, spaces or an unknown unit. `cmd_format` then prints
  `INVALID ARGUMENT` without touching the disk.
- The result is `int64_t` so that sizes above the on-disk `int32_t` limit
  can be represented and rejected. Numbers too large even for `int64_t` are
  clamped to `INT64_MAX`.

The parser checks only the syntax. Whether a size is usable (minimum for one
cluster, maximum `INT32_MAX` because of the `int32_t` fields in
`Description`) is decided by `FileSystem::format()`, which knows the layout.

### 5.2 Tokenizer (`shell/tokenizer`)

`tokenize()` splits a command line into words separated by whitespace
(`std::isspace`: space, tab, `\r`, `\n`).

| Input                | Tokens                  |
|----------------------|-------------------------|
| `format 20MB`        | `format`, `20MB`        |
| `   cp  a  b   `     | `cp`, `a`, `b`          |
| empty / only spaces  | none                    |
| `format 20MB\r`      | `format`, `20MB`        |

- Single pass: a word ends at each whitespace character and is kept only if
  it is non-empty. The last word has no trailing whitespace, so it is added
  after the loop.
- Treating `\r` as whitespace makes `load` scripts with Windows line endings
  work (`std::getline` strips only `\n`).
- No quoting or escaping. The spec guarantees syntactically correct input
  and 8.3 names cannot contain spaces. A real shell lexer also handles
  quotes, escapes and globs (`*`).
- An empty token list (empty line) is ignored by the shell.

### 5.3 Shell loop and command table (`shell/shell`, `commands/command.hpp`)

`Shell::run(in, interactive)` reads lines from any `std::istream` until
`exit` or end of input. The interactive session passes `std::cin`; `load`
passes an `std::ifstream` of the script, so it reuses the same loop
(§5.5).

Each line goes through `execute()`:

```
"format 20MB" -> tokenize -> {"format", "20MB"}
  1. empty line                 -> ignored
  2. name not in table          -> UNKNOWN COMMAND
  3. argument count out of range -> WRONG ARGUMENT COUNT
  4. needs_formatted, but not   -> FILESYSTEM NOT FORMATTED
  5. handler(ctx, {"20MB"})
```

The command table is a `std::map<std::string, Command>` (*dispatch table*).
Besides the handler, each entry holds the allowed argument count and
whether the command needs a formatted filesystem. These checks are data
in the table, done once in the loop, so no handler can forget them and a
handler may index `args` without bounds checks.

Handlers get a `Context` (the `FileSystem` and the `running` flag), not the
whole `Shell`, so `commands/` does not depend on the shell. Handlers print
their own output because some commands print data on success (`ls`, `cat`).

The shell messages (`UNKNOWN COMMAND`, `WRONG ARGUMENT COUNT`,
`FILESYSTEM NOT FORMATTED`, `TOO MANY NESTED LOADS`) are not defined by the
assignment, which promises valid command names and argument counts; they
exist for robustness. They are plain strings, not `Result` values: the
command line is rejected before the filesystem is asked anything. The count
message names its cause instead of a generic "invalid arguments", so it
cannot be confused with `INVALID ARGUMENT` (§2.1), a value the command
received but must refuse.

OS perspective: the shell is a user-space program; a handler plays the role
of a program like `mkdir`, `FileSystem` the kernel's filesystem driver,
`Result` is `errno` and `to_message()` is `strerror()`.

### 5.4 How to add a command

1. **Logic** in `FileSystem` (`fs/`): a method returning `Result`, no output.
2. **Handler** in `commands/`: `void cmd_xy(Context& ctx, const Args& args)`,
   converts arguments, calls the method, prints the result. Handlers are
   grouped by topic: `system_commands` (format, exit), `dir_commands`
   (mkdir, rmdir, ls, cd, pwd), `file_commands` (incp, outcp, cp, mv, cat, info, rm).
   A new file must be added to `CMakeLists.txt`.
3. **Table** in `Shell::Shell` (`shell/shell.cpp`): one line with name,
   handler, min/max argument count and `needs_formatted`.

The shell loop itself never changes. The one exception is `load` (§5.5),
a builtin the shell runs itself.

### 5.5 `load`

`Shell::run_script(path)` in `shell/shell.cpp`; no handler in `commands/`.

```
1. nesting depth already 8            -> TOO MANY NESTED LOADS
2. not a regular file / cannot open   -> FILE NOT FOUND (nothing runs)
3. run(script, interactive = false)   each line echoed, then executed
4. still running (no exit)            -> OK
```

- **A builtin.** `load` feeds lines back into the shell, and handlers see
  only `Context`, not the `Shell` (§5.3). Like `source` in bash, which
  must run inside the shell to change its state, it is handled by the
  shell: the table entry has no handler (the shell still checks the
  argument count) and `execute` dispatches it by name.
- **Not `needs_formatted`**: a script may start with `format`.
- **Echo.** Each non-empty line is printed before it runs, in the form
  of the prompt with a `[load] ` prefix, e.g. `[load] /docs> cp a.txt
  b.txt`, followed by its result. The assignment asks only for the final
  `OK`; without the echo a long script's output cannot be matched to its
  commands, and the prefix keeps the echo apart from command output.
- **Errors do not stop the script** (spec): every line goes through the
  same `execute`, which only prints the result.
- **Nesting.** A script may `load` another, up to 8 levels
  (`load_depth_`). One limit covers both uses: composing scripts (a test
  suite of several files) works, and a script that loads itself stops
  with `TOO MANY NESTED LOADS` instead of exhausting the stack. Forbidding
  nesting is the same code with the limit 1.
- **`exit` in a script ends the program**, as when typed: one command, one
  meaning. It clears the shared `running` flag, so every nested `run`
  loop stops and no `OK` follows. bash's `source` behaves the same.
- Line endings: the tokenizer treats `\r` as whitespace, so scripts with
  Windows line endings work (§5.2).

