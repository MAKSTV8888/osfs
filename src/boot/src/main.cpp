#include <kernel/kernel.h>
#include <kernel/log.h>

#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    const char* disk_path = "disks/system.osd";

    if (argc > 1) {
        disk_path = argv[1];
    }

    std::cout << "OSFS Boot\n";
    std::cout << "Disk: " << disk_path << "\n\n";

    kernel::Status status = kernel::boot(disk_path, kernel::BootMode::Normal);

    if (status != kernel::Status::OK) {
        std::cout << "boot failed (code " << static_cast<uint32_t>(status) << ")\n";
        return 1;
    }

    // TODO: wait for user session / shell
    // For now just run built-in shell
    // ... existing shell code ...

    return 0;
}