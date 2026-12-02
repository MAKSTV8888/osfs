#include "../context.h"

#include <kernel/kernel.h>
#include <kernel/log.h>

#include <mutex>

namespace kernel {

    KernelContext g_kernel{};
    std::mutex g_mutex{};

    void (*g_console_print)(const char*) = nullptr;
    void (*g_console_println)(const char*) = nullptr;
    int  (*g_console_read)(char*, uint32_t) = nullptr;
    void (*g_console_clear)() = nullptr;

    namespace {

        // Converts a raw boot mode value from the C API into a typed BootMode
        bool decode_boot_mode(uint32_t value, BootMode& out_mode) {
            switch (value) {
            case 0:
                out_mode = BootMode::Service;
                return true;

            case 1:
                out_mode = BootMode::Normal;
                return true;

            default:
                return false;
            }
        }

    } // namespace

} // namespace kernel

extern "C" {

    KERNEL_API kernel::Status kernel_boot_c(const char* disk_path, uint32_t boot_mode) {
        kernel::BootMode mode = kernel::BootMode::Normal;

        if (!kernel::decode_boot_mode(boot_mode, mode)) {
            return kernel::Status::InvalidArg;
        }

        return kernel::boot(disk_path, mode);
    }

    KERNEL_API kernel::Status kernel_shutdown_c() {
        return kernel::shutdown();
    }

    KERNEL_API void kernel_log_set_enabled_c(bool enabled) {
        kernel::log::set_enabled(enabled);
    }

    KERNEL_API void kernel_set_console_callbacks(
        void (*print)(const char*),
        void (*println)(const char*),
        int (*read)(char*, uint32_t),
        void (*clear)())
    {
        std::lock_guard<std::mutex> lock(kernel::g_mutex);

        kernel::g_console_print = print;
        kernel::g_console_println = println;
        kernel::g_console_read = read;
        kernel::g_console_clear = clear;
    }

}