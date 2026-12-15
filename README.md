# ZOS_SW

Simplified FAT filesystem stored in a single host file, driven by a
command shell (KIV/ZOS 2026 semester project).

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
