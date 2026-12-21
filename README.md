# pseudoFAT

A simplified FAT filesystem stored in a single host file, driven by a
Unix-like command shell. Written in C++20 as a semester project for the
Operating Systems Fundamentals course (KIV/ZOS) at the University of
West Bohemia (ZČU), 2026.

```
> format 20MB
OK
/> mkdir docs
OK
/> incp big.txt /docs/big.txt
OK
/> info /docs/big.txt
/docs/big.txt - file - size: 10150 B - clusters: 2,3,4
/> cd docs
OK
/docs> ls
FILE: big.txt
```

## Highlights

- **Crash-safe write ordering.** Every command writes in an order chosen
  so that an interrupted run never leaves a directory entry pointing to
  free or foreign clusters. Clusters are allocated in the FAT first and
  data written next; the directory entry, the only pointer readers follow,
  is written last. The worst outcome of a crash is leaked clusters (or,
  for `mv`, a file reachable under two names), never lost or mixed-up data.
- **Defragmentation with a single commit point.** `defrag` copies a file
  to the first run of free adjacent clusters, then switches the directory
  entry from the old chain to the new one in one write, and only then
  frees the old chain (copy-on-write).
- **The disk image is untrusted input.** FAT chains are checked for
  out-of-range cluster numbers and cycles before they are used, so a
  damaged image produces `I/O ERROR` instead of a crash.
- **No half-made files.** Commands that fail midway free the clusters
  they allocated; `outcp` writes to a temporary host file and renames it
  only on success.

## Assignment

Summarised in my own words:

- The whole filesystem lives in one file on the host. Its contents must
  survive exiting and restarting the program, which takes the file name
  as its only argument.
- The layout is a simplified FAT: a description block (superblock), two
  FAT tables and data clusters. Directory entries use 8.3 names.
- Until `format` has been run, every other command is refused.
- A shell accepts these commands, with absolute and relative paths
  (including `.` and `..`):
  `format`, `mkdir`, `rmdir`, `ls`, `cd`, `pwd`, `incp` (host file into
  the FS), `outcp` (FS file out to the host), `cat`, `info` (which
  clusters a file or directory occupies), `cp`, `mv`, `rm`, `load` (run
  commands from a host script, one per line, continuing past errors) and
  `exit`.
- Semantic errors (missing source or path, an existing target, a file
  where a directory is expected and vice versa) must be detected and
  reported with fixed result messages.
- One extra command depends on the student's login. Mine is `defrag s1`:
  it rearranges a file's clusters so they lie next to each other, which
  `info` then shows.

## Design

On-disk layout, with 4 KB clusters:

```
| description | FAT1 | FAT2 | cluster 0 (root dir) | cluster 1 | ... |
```

- **FAT** in RAM with write-through: every change goes to disk at once.
  FAT2 is a mirror copy that is written but not read.
- **Allocation** is first-fit. An empty file owns no cluster.
- **Directories** take one cluster each and hold 24-byte entries,
  including `.` and `..`. Names are case-sensitive.

| Path            | Responsibility                                        |
|-----------------|-------------------------------------------------------|
| `src/main.cpp`  | opens the disk file, starts the shell                 |
| `src/shell/`    | read loop, tokenizer, command table, `load`           |
| `src/commands/` | command handlers: argument checks, output formatting  |
| `src/fs/`       | the filesystem core (static library `zos_core`)       |

Command handlers only call the public `FileSystem` API. The core never
sees host paths: `incp` and `outcp` hand it an open stream.

## Build

Requires CMake 3.20+ and a C++20 compiler (tested with GCC 13 and
Apple Clang).

```
cmake -S . -B build
cmake --build build
```

## Run

```
./build/zos_fs <disk-file>
```

The disk file is created by the `format` command, e.g. `format 20MB`.
Sample files and `load` scripts, including a defragmentation demo, are
in `demo/` (see `demo/README.md`).

## Documentation

Full documentation in Czech: [`docs/dokumentace.pdf`](docs/dokumentace.pdf).

## License

[MIT](LICENSE)
