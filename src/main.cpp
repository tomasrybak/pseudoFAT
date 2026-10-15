#include <iostream>

#include "fs/filesystem.hpp"
#include "shell/shell.hpp"

/**
 * Entry point. Usage: zos_fs <disk_file>
 * The disk file holds the whole filesystem; it may not exist yet
 * (it gets created by the `format` command).
 *
 * @param argc number of arguments, must be 2
 * @param argv argv[1] is the path of the disk file
 * @return 0 after `exit` or end of input, 1 on wrong usage
 */
int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Usage: " << argv[0] << " <disk_file>\n";
        return 1;
    }

    FileSystem fs(argv[1]);
    Shell shell(fs);
    shell.run(std::cin, true);
    return 0;
}
