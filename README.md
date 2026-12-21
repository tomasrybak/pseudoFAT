# ZOS_SW

Simplified FAT filesystem stored in a single host file, driven by a
command shell (KIV/ZOS 2026 semester project).

## Assignment

Semester project for the Operating Systems Fundamentals course (KIV/ZOS)
at the University of West Bohemia (ZČU), 2026. Summarised in my own words:

- The whole filesystem lives in one file on the host. Its contents must
  survive exiting and restarting the program, which takes the file name
  as its only argument.
- The layout is a simplified FAT: a superblock, two FAT tables and data
  clusters. Directory entries use 8.3 names.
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

## Build

Requires CMake 3.20+ and a C++20 compiler (GCC or Clang).

```
cmake -S . -B build
cmake --build build
```

## Run

```
./build/zos_fs <disk-file>
```

The disk file is created by the `format` command, e.g. `format 20MB`.
Sample files and scripts: `demo/` (see `demo/README.md`).
Documentation (Czech): `docs/dokumentace.pdf`.
