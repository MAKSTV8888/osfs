#pragma once

#include <cstdint>

// DLL export/import macro for kernel module
#ifdef KERNEL_EXPORTS
#define KERNEL_API __declspec(dllexport)
#else
#define KERNEL_API __declspec(dllimport)
#endif

namespace kernel {

    // ==================== BOOT ====================

    // Boot mode determines security and access level
    enum class BootMode : uint32_t {
        // osdbg.exe Ring -1, full access, no security checks
        Service = 0,

        // boot.exe normal boot with security enforcement
        Normal = 1
    };

    // ==================== STATUS ====================

    // Universal status codes used across the kernel
    enum class Status : uint32_t {
        // Operation completed successfully
        OK = 0,

        // Kernel has not been initialized yet
        NotInitialized = 1,

        // Kernel is already running
        AlreadyRunning = 2,

        // Disk image file was not found
        DiskNotFound = 3,

        // Disk image is corrupted or has invalid format
        DiskCorrupted = 4,

        // Not enough memory to complete the operation
        OutOfMemory = 5,

        // The provided handle is invalid or expired
        InvalidHandle = 6,

        // The caller does not have permission for this operation
        AccessDenied = 7,

        // The requested resource was not found
        NotFound = 8,

        // The resource already exists
        AlreadyExists = 9,

        // One or more arguments are invalid
        InvalidArg = 10,

        // An I/O error occurred during disk operation
        IOError = 11,

        // An unexpected internal error occurred
        InternalError = 99
    };

    // ==================== KERNEL STATE ====================

    // Represents the current lifecycle state of the kernel
    enum class State : uint32_t {
        // Kernel is not running
        Offline = 0,

        // Kernel is initializing subsystems
        Booting = 1,

        // Kernel is fully operational
        Running = 2,

        // Kernel is shutting down
        Shutdown = 3
    };

    // ==================== BOOT INFO ====================

    // Information returned after a successful kernel boot
    struct BootInfo {
        // Current kernel state
        State state;

        // OS version
        uint32_t os_version_major;
        uint32_t os_version_minor;
        uint32_t os_version_patch;

        // Filesystem format version
        uint32_t fs_version;

        // Total number of blocks on disk
        uint32_t total_blocks;

        // Number of free blocks on disk
        uint32_t free_blocks;

        // Total number of inodes
        uint32_t total_inodes;

        // Number of free inodes
        uint32_t free_inodes;

        // Volume label string (null-terminated)
        char volume_label[32];
    };

    // ==================== COMMON TYPES ====================

    // Process identifier
    using pid_t = uint32_t;

    // Handle identifier
    using handle_t = uint32_t;

    // Invalid PID constant
    constexpr pid_t INVALID_PID = 0xFFFFFFFF;

    // Invalid handle constant
    constexpr handle_t INVALID_HANDLE = 0xFFFFFFFF;

    // Kernel process PID (always 0)
    constexpr pid_t KERNEL_PID = 0;

    // ==================== ACCESS LEVELS ====================

    // Defines the privilege level for handles and operations
    enum class AccessLevel : uint32_t {
        // Lowest privilege � regular applications
        User = 0,

        // Elevated privilege � can install apps, change settings
        Admin = 1,

        // System services and drivers
        System = 2,

        // Kernel internals � full access to everything
        Kernel = 3
    };

    // ==================== OS VERSION ====================

    // Major version � breaking changes
    constexpr uint32_t OS_VERSION_MAJOR = 0;

    // Minor version � new features
    constexpr uint32_t OS_VERSION_MINOR = 2;

    // Patch version � bug fixes
    constexpr uint32_t OS_VERSION_PATCH = 0;

    // Human-readable version string
    constexpr const char* OS_VERSION_STRING = "0.2.0";

    // Build name for identification
    constexpr const char* OS_BUILD_NAME = "dev";

} // namespace kernel