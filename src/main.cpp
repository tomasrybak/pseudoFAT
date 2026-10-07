#include <iostream>

#include "fs/filesystem.hpp"

// Entry point. Usage: zos_fs <disk_file>
// The disk file holds the whole filesystem; it may not exist yet
// (it gets created by the `format` command).
int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Usage: " << argv[0] << " <disk_file>\n";
        return 1;
    }

    FileSystem fs(argv[1]);
    std::cout << "Disk file: " << argv[1]
              << (fs.is_formatted() ? " (formatted)" : " (not formatted)") << "\n";
    return 0;
}
