#include <windows.h>

#include <iostream>
#include <string>

#include <fs/api.h>

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cout << "usage: formtool <output.osd> <total_blocks> <volume_label>\n";
        return 1;
    }

    const char* path = argv[1];
    uint32_t blocks = std::stoul(argv[2]);
    const char* label = argv[3];

    fs::fs_handle_t handle = fs::format(path, blocks, label);
    if (handle == fs::INVALID_FS_HANDLE) {
        std::cerr << "format failed\n";
        return 1;
    }

    fs::close(handle);

    std::cout << "created " << path << " (" << blocks << " blocks, label: " << label << ")\n";
    return 0;
}