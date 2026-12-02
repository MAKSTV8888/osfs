#pragma once

#include <kernel/types.h>
#include <kernel/handle.h>
#include <kernel/memory.h>

#include <cstdint>

namespace kernel {

    // ==================== FILESYSTEM STRUCTURES ====================

    // Information about a single directory entry
    struct DirEntryInfo {
        // Entry name (null-terminated)
        char name[256];

        // Entry type: 1 = file, 2 = directory
        uint32_t type;

        // Size in bytes (0 for directories)
        uint32_t size;
    };

    // Detailed information about a file or directory
    struct StatInfo {
        // Inode number on disk
        uint32_t inode_id;

        // Entry type: 1 = file, 2 = directory
        uint32_t type;

        // Size in bytes
        uint32_t size;

        // Number of blocks used
        uint32_t blocks;

        // Creation timestamp
        uint64_t created_at;

        // Last modification timestamp
        uint64_t modified_at;
    };

    // ==================== BOOT / SHUTDOWN ====================

    // Initializes the kernel and all subsystems
    // Loads the disk image and mounts the filesystem
    KERNEL_API Status boot(const char* disk_path, BootMode mode);

    // Shuts down the kernel and releases all resources
    KERNEL_API Status shutdown();

    // Returns the current kernel lifecycle state
    KERNEL_API State get_state();

    // Retrieves boot information (filesystem stats, volume label)
    KERNEL_API Status get_boot_info(BootInfo& info);

    // ==================== HANDLE-BASED FILE OPERATIONS ====================

    // Opens a file and returns a handle
    // Returns INVALID_HANDLE on failure
    KERNEL_API handle_t open_file(
        const char* path,
        AccessLevel level,
        AccessFlags flags
    );

    // Opens a directory and returns a handle
    // Returns INVALID_HANDLE on failure
    KERNEL_API handle_t open_dir(
        const char* path,
        AccessLevel level
    );

    // Closes an open handle
    KERNEL_API Status close_handle(
        handle_t handle,
        AccessLevel caller_level,
        pid_t caller_pid
    );

    // Reads data from a file handle at the current cursor position
    // Advances the cursor by the number of bytes read
    KERNEL_API Status read_handle(
        handle_t handle,
        AccessLevel caller_level,
        pid_t caller_pid,
        void* buffer,
        uint32_t buffer_size,
        uint32_t* bytes_read
    );

    // Writes data to a file handle at the current cursor position
    // Advances the cursor by the number of bytes written
    KERNEL_API Status write_handle(
        handle_t handle,
        AccessLevel caller_level,
        pid_t caller_pid,
        const void* data,
        uint32_t size
    );

    // Moves the cursor position of a file handle
    KERNEL_API Status seek_handle(
        handle_t handle,
        AccessLevel caller_level,
        pid_t caller_pid,
        uint32_t position
    );

    // ==================== FILESYSTEM MANAGEMENT ====================

    // Creates a new empty file at the given path
    KERNEL_API Status create_file(const char* path);

    // Creates a new directory at the given path
    KERNEL_API Status create_dir(const char* path);

    // Removes a file or empty directory
    KERNEL_API Status remove(const char* path);

    // Renames or moves a file or directory
    KERNEL_API Status rename(const char* old_path, const char* new_path);

    // Lists entries in a directory
    KERNEL_API Status list_dir(
        const char* path,
        DirEntryInfo* entries,
        uint32_t max_entries,
        uint32_t* count
    );

    // Retrieves detailed information about a file or directory
    KERNEL_API Status stat_file(const char* path, StatInfo& info);

    // ==================== HOST OPERATIONS ====================

    // Imports a file from the host filesystem into the virtual disk
    KERNEL_API Status import_file(const char* host_path, const char* image_path);

    // Exports a file from the virtual disk to the host filesystem
    KERNEL_API Status export_file(const char* image_path, const char* host_path);

    // ==================== CONSOLE ====================

    // Writes a string to the console output
    KERNEL_API Status console_write(const char* text);

    // Writes a string followed by a newline to the console output
    KERNEL_API Status console_writeln(const char* text);

    // Reads a line of input from the console
    // Returns the number of bytes read in bytes_read
    KERNEL_API Status console_read(
        char* buffer,
        uint32_t buffer_size,
        uint32_t* bytes_read
    );

    // Clears the console screen
    KERNEL_API Status console_clear();

    // ==================== APPLICATION ====================

    // Loads an application from disk, creates a process and starts it
    // Parses the .app format, loads code into process memory
    // Returns the PID of the new process, or INVALID_PID on failure
    KERNEL_API pid_t launch_app(const char* path);

} // namespace kernel

// ==================== C API ====================

extern "C" {

    // C-compatible boot function for use from external hosts
    KERNEL_API kernel::Status kernel_boot_c(
        const char* disk_path,
        uint32_t boot_mode
    );

    // C-compatible shutdown function
    KERNEL_API kernel::Status kernel_shutdown_c();

    // C-compatible logging control
    KERNEL_API void kernel_log_set_enabled_c(bool enabled);

}