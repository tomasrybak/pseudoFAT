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

The enum only contains outcomes the spec has a message for; new values are
added when a command needs a distinction the user must see.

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

A disk file is accepted as formatted only if the signature, cluster size,
FAT size and FAT1 offset match the expected values.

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
| `start_cluster` | `int32_t`    | first cluster of the item                  |
| `name`          | `char[12]`   | 8.3 name stored without the dot, `\0`-terminated |
| `is_file`       | `uint8_t`    | 1 = file, 0 = directory                    |
| `reserved`      | `uint8_t[3]` | explicit padding                           |

A directory occupies one cluster, i.e. at most 4096 / 24 = 170 entries.
A slot is free when `name[0] == '\0'`, so a zeroed cluster is an empty
directory. Every directory contains `.` and `..` entries; in the root both
point to cluster 0, so `cd ..` in the root stays in the root (as in Unix).
Their names are stored like in real FAT, padded with spaces to 11
characters (`".          "`, `"..         "`).

Unlike real FAT, the root also has `.` and `..`. Every directory then looks
the same and path resolution needs no special case for the root.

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

## 5. Shell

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
  empty input, a sign, spaces or an unknown unit.
- The result is `int64_t` so that sizes above the on-disk `int32_t` limit
  can be represented and rejected. Numbers too large even for `int64_t` are
  clamped to `INT64_MAX`.

The parser checks only the syntax. Whether a size is usable (minimum for one
cluster, maximum `INT32_MAX` because of the `int32_t` fields in
`Description`) is decided by `FileSystem::format()`, which knows the layout.
