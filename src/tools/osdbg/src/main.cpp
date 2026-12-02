#include <windows.h>
#include <kernel/types.h>
#include <iostream>
#include <string>

namespace {

    using kernel_boot_fn = kernel::Status(*)(const char*, uint32_t);
    using kernel_shutdown_fn = kernel::Status(*)();
    using kernel_log_fn = void (*)(bool);

    void error(const char* msg) {
        std::cerr << "[osdbg] " << msg << "\n";
    }

    std::wstring get_exe_dir() {
        wchar_t buffer[MAX_PATH];
        GetModuleFileNameW(nullptr, buffer, MAX_PATH);
        std::wstring path = buffer;
        auto pos = path.find_last_of(L"\\/");
        return (pos != std::wstring::npos) ? path.substr(0, pos + 1) : L".";
    }

} // namespace

int main(int argc, char* argv[]) {
    const char* disk_path = "disks/system.osd";
    bool show_logs = false;

    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--logs") {
            show_logs = true;
        }
        else {
            disk_path = argv[i];
        }
    }

    auto exe_dir = get_exe_dir();
    auto system_dir = exe_dir + L"system";
    auto drivers_dir = exe_dir + L"drivers";

    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_SEARCH_USER_DIRS);
    AddDllDirectory(system_dir.c_str());
    AddDllDirectory(drivers_dir.c_str());

    HMODULE kernel_mod = LoadLibraryA("kernel.dll");
    if (!kernel_mod) {
        error("failed to load kernel.dll");
        return 1;
    }

    auto kernel_boot = (kernel_boot_fn)GetProcAddress(kernel_mod, "kernel_boot_c");
    auto kernel_shutdown = (kernel_shutdown_fn)GetProcAddress(kernel_mod, "kernel_shutdown_c");
    auto kernel_log_set = (kernel_log_fn)GetProcAddress(kernel_mod, "kernel_log_set_enabled_c");

    if (!kernel_boot || !kernel_shutdown) {
        error("failed to resolve kernel exports");
        FreeLibrary(kernel_mod);
        return 1;
    }

    if (!show_logs && kernel_log_set) {
        kernel_log_set(false);
    }

    std::cout << "[osdbg] disk: " << disk_path << "\n";

    kernel::Status status = kernel_boot(disk_path, 0); // BootMode::Service
    if (status != kernel::Status::OK) {
        error("boot failed");
        FreeLibrary(kernel_mod);
        return 1;
    }

    HMODULE cmd_mod = LoadLibraryA("cmd.dll");
    if (!cmd_mod) {
        error("failed to load cmd.dll");
    }
    else {
        using cmd_main_fn = int (*)();
        auto cmd_main = (cmd_main_fn)GetProcAddress(cmd_mod, "cmd_main");

        if (cmd_main) {
            std::cout << "\n";
            cmd_main();
        }
        else {
            error("failed to find cmd_main");
        }

        FreeLibrary(cmd_mod);
    }

    kernel_shutdown();
    FreeLibrary(kernel_mod);
    return 0;
}