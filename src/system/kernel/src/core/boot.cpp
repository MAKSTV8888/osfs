#include "../context.h"

#include <kernel/kernel.h>
#include <kernel/process.h>
#include <kernel/trace.h>
#include <kernel/log.h>

#include <fs/api.h>

#include <shared/app_format.h>

#include <cstring>
#include <mutex>

namespace kernel {

    Status boot(const char* disk_path, BootMode mode) {
        {
            std::lock_guard<std::mutex> lock(g_mutex);

            if (g_kernel.state == State::Running) {
                return Status::AlreadyRunning;
            }

            if (disk_path == nullptr) {
                return Status::InvalidArg;
            }

            g_kernel.state = State::Booting;
            g_kernel.boot_mode = mode;
        }

        log::init();

        char version_buf[128]{};
        std::snprintf(version_buf, sizeof(version_buf),
            "OSFS kernel v%u.%u.%u (%s)",
            OS_VERSION_MAJOR,
            OS_VERSION_MINOR,
            OS_VERSION_PATCH,
            OS_BUILD_NAME
        );
        log::info("kernel", version_buf);

        log::info("kernel", "boot sequence started");
        log::info("kernel", disk_path);

        log::info("fs", "opening disk image...");
        fs::fs_handle_t fs_handle = fs::open(disk_path);
        if (fs_handle == fs::INVALID_FS_HANDLE) {
            log::error("fs", "failed to open disk image");

            std::lock_guard<std::mutex> lock(g_mutex);
            g_kernel.state = State::Offline;
            return Status::DiskNotFound;
        }

        log::info("fs", "disk image opened");

        log::info("fs", "reading filesystem info...");
        fs::FSInfo fs_info{};
        if (!fs::get_info(fs_handle, fs_info)) {
            log::error("fs", "failed to read filesystem info");
            fs::close(fs_handle);

            std::lock_guard<std::mutex> lock(g_mutex);
            g_kernel.state = State::Offline;
            return Status::DiskCorrupted;
        }

        log::info("fs", "filesystem info loaded");

        memory::init();
        handle_table_init();
        process_table_init();
        trace::init();

        log::info("kernel", "creating system process...");
        pid_t sys_pid = process_create("system", ProcessLevel::System);
        process_set_current(sys_pid);
        log::info("kernel", "system process created");

        {
            std::lock_guard<std::mutex> lock(g_mutex);

            g_kernel.fs_handle = fs_handle;
            g_kernel.fs_mounted = true;

            g_kernel.boot_info = {};
            g_kernel.boot_info.state = State::Running;
            g_kernel.boot_info.fs_version = fs_info.version;
            g_kernel.boot_info.total_blocks = fs_info.total_blocks;
            g_kernel.boot_info.free_blocks = fs_info.free_blocks;
            g_kernel.boot_info.total_inodes = fs_info.total_inodes;
            g_kernel.boot_info.free_inodes = fs_info.free_inodes;

            g_kernel.boot_info.os_version_major = OS_VERSION_MAJOR;
            g_kernel.boot_info.os_version_minor = OS_VERSION_MINOR;
            g_kernel.boot_info.os_version_patch = OS_VERSION_PATCH;

            std::memcpy(
                g_kernel.boot_info.volume_label,
                fs_info.volume_label,
                sizeof(g_kernel.boot_info.volume_label)
            );
            g_kernel.boot_info.volume_label[31] = '\0';

            g_kernel.state = State::Running;
        }

        log::info("kernel", "boot sequence complete");

        // TODO: recode app init part
        {
            log::info("kernel", "checking init.app...");

            StatInfo info{};
            Status st = stat_file("/system/init.app", info);

            if (st == Status::OK && info.type == 1) {
                log::info("kernel", "init.app found");
                log::info("kernel", "launching init.app...");

                pid_t init_pid = launch_app("/system/init.app");
                if (init_pid != INVALID_PID) {
                    log::info("kernel", "init.app started");
                }
                else {
                    log::error("kernel", "failed to start init.app");

                    if (mode == BootMode::Normal) {
                        log::fatal("kernel", "init.app failed in normal mode");
                        log::fatal("kernel", "entering recovery mode...");
                        // TODO: start recovery shell
                    }
                }
            }
            else {
                if (mode == BootMode::Normal) {
                    log::fatal("kernel", "init.app not found");
                    log::fatal("kernel", "system cannot start user session");
                    log::fatal("kernel", "entering recovery mode...");
                    // TODO: start recovery shell
                }
                else {
                    log::info("kernel", "init.app not found (service mode, ok)");
                }
            }
        }

        return Status::OK;
    }

    State get_state() {
        std::lock_guard<std::mutex> lock(g_mutex);
        return g_kernel.state;
    }

    Status get_boot_info(BootInfo& info) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (g_kernel.state != State::Running) {
            return Status::NotInitialized;
        }

        info = g_kernel.boot_info;
        return Status::OK;
    }

    Status shutdown() {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (g_kernel.state != State::Running) {
            return Status::NotInitialized;
        }

        log::info("kernel", "shutdown started");
        g_kernel.state = State::Shutdown;

        // Close filesystem
        if (g_kernel.fs_mounted && g_kernel.fs_handle != fs::INVALID_FS_HANDLE) {
            fs::flush(g_kernel.fs_handle);
            fs::close(g_kernel.fs_handle);
            g_kernel.fs_handle = fs::INVALID_FS_HANDLE;
            g_kernel.fs_mounted = false;
        }

        // Clear state
        g_kernel.boot_info = {};
        g_kernel.state = State::Offline;

        log::info("kernel", "shutdown complete");
        return Status::OK;
    }

} // namespace kernel