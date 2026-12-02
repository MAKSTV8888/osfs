#pragma once

#include <kernel/types.h>
#include <fs/api.h>

#include <mutex>

namespace kernel {

    // Internal kernel state, not exposed to user layer
    struct KernelContext {
        // Current lifecycle state
        State state = State::Offline;

        // Boot mode (Service or Normal)
        BootMode boot_mode = BootMode::Normal;

        // Cached boot information
        BootInfo boot_info{};

        // Mounted filesystem handle from FS driver
        fs::fs_handle_t fs_handle = fs::INVALID_FS_HANDLE;

        // Whether the filesystem is mounted
        bool fs_mounted = false;
    };

    // Global kernel context
    extern KernelContext g_kernel;

    // Global kernel mutex for state changes
    extern std::mutex g_mutex;

    // Console callbacks (set by host)
    extern void (*g_console_print)(const char*);
    extern void (*g_console_println)(const char*);
    extern int  (*g_console_read)(char*, uint32_t);
    extern void (*g_console_clear)();

} // namespace kernel