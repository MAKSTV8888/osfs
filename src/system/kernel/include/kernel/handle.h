#pragma once

#include <kernel/types.h>

#include <cstdint>

namespace kernel {

    // ==================== CONSTANTS ====================

    // Maximum number of simultaneous open handles in the system
    constexpr uint32_t MAX_HANDLES = 256;

    // ==================== HANDLE TYPES ====================

    // Describes what kind of resource a handle refers to
    enum class HandleType : uint32_t {
        // Slot is empty
        None = 0,

        // Handle to a regular file
        File = 1,

        // Handle to a directory
        Directory = 2,

        // Handle to a process
        Process = 3,

        // Handle to the console (stdin/stdout)
        Console = 4,

        // Handle to a memory region
        Memory = 5
    };

    // ==================== ACCESS FLAGS ====================

    // Bitwise flags for allowed operations on a handle
    enum class AccessFlags : uint32_t {
        // No access
        None = 0,

        // Read access
        Read = 1,

        // Write access
        Write = 2,

        // Read and write access
        ReadWrite = 3
    };

    // ==================== HANDLE ENTRY ====================

    // Describes a single entry in the global handle table
    struct HandleEntry {
        // Whether this slot is currently in use
        bool in_use;

        // What kind of resource this handle refers to
        HandleType type;

        // Privilege level required to access this handle
        AccessLevel level;

        // Allowed operations on this handle
        AccessFlags flags;

        // PID of the process that owns this handle
        pid_t owner_pid;

        // Resource path (e.g. "/docs/test.txt" for files)
        char path[256];

        // Current read/write cursor position (for files)
        uint32_t cursor;

        // Size of the resource in bytes (cached, for files)
        uint32_t size;
    };

    // ==================== HANDLE INFO ====================

    // Safe copy of handle information returned to callers
    struct HandleInfo {
        // Handle type
        HandleType type;

        // Privilege level
        AccessLevel level;

        // Access flags
        AccessFlags flags;

        // Owner process ID
        pid_t owner_pid;

        // Resource path
        char path[256];

        // Current cursor position
        uint32_t cursor;

        // Resource size
        uint32_t size;
    };

    // ==================== INITIALIZATION ====================

    // Initializes the handle table, clearing all entries
    KERNEL_API void handle_table_init();

    // ==================== HANDLE LIFECYCLE ====================

    // Allocates a new handle for the given resource
    // Returns INVALID_HANDLE if the table is full or arguments are invalid
    KERNEL_API handle_t handle_alloc(
        HandleType type,
        AccessLevel level,
        AccessFlags flags,
        pid_t owner,
        const char* path
    );

    // Closes a handle after verifying ownership and access level
    // Returns false if the handle is invalid or access is denied
    KERNEL_API bool handle_close(
        handle_t handle,
        AccessLevel caller_level,
        pid_t caller_pid
    );

    // Closes all handles owned by a specific process
    // Returns the number of handles that were closed
    KERNEL_API uint32_t handle_close_all_for_pid(pid_t pid);

    // ==================== HANDLE QUERIES ====================

    // Retrieves a safe copy of handle information
    // Returns false if the handle is invalid or not in use
    KERNEL_API bool handle_get_info(handle_t handle, HandleInfo& out_info);

    // Checks whether the caller has permission to access a handle
    KERNEL_API bool handle_can_access(
        handle_t handle,
        AccessLevel caller_level,
        pid_t caller_pid
    );

    // Checks whether the handle has the specified access flags
    KERNEL_API bool handle_has_flags(handle_t handle, AccessFlags required);

    // ==================== HANDLE OPERATIONS ====================

    // Updates the cursor position for a handle
    // Returns false if the handle is invalid or access is denied
    KERNEL_API bool handle_set_cursor(
        handle_t handle,
        uint32_t new_cursor,
        AccessLevel caller_level,
        pid_t caller_pid
    );

    // Updates the cached size for a handle
    // Returns false if the handle is invalid or access is denied
    KERNEL_API bool handle_set_size(
        handle_t handle,
        uint32_t new_size,
        AccessLevel caller_level,
        pid_t caller_pid
    );

} // namespace kernel