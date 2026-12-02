#pragma once

#include <kernel/types.h>
#include <kernel/handle.h>
#include <kernel/memory.h>

#include <cstdint>

namespace kernel {

    // ==================== SYSCALL IDS ====================

    // Identifies a specific system call
    enum class SyscallId : uint32_t {
        // ---- Filesystem (100-199) ----

        // Opens a file or directory, returns a handle
        OpenFile = 100,

        // Closes an open handle
        CloseHandle = 101,

        // Reads data from a handle into a buffer
        ReadHandle = 102,

        // Writes data to a handle from a buffer
        WriteHandle = 103,

        // Creates a new empty file at the given path
        CreateFile = 104,

        // Creates a new directory at the given path
        CreateDir = 105,

        // Removes a file or empty directory
        Remove = 106,

        // Renames or moves a file or directory
        Rename = 107,

        // Lists entries in a directory
        ListDir = 108,

        // Imports a file from the host filesystem into the virtual disk
        ImportFile = 109,

        // Exports a file from the virtual disk to the host filesystem
        ExportFile = 110,

        // Seeks to a position within a file handle
        SeekHandle = 111,

        // Retrieves information about a file or directory
        StatFile = 112,

        // ---- Process (200-299) ----

        // Returns the PID of the calling process
        GetPid = 200,

        // Terminates the calling process with an exit code
        Exit = 201,

        // Creates a new process from an application file
        CreateProcess = 202,

        // Starts a created process
        StartProcess = 203,

        // Waits for a process to finish and retrieves its exit code
        WaitProcess = 204,

        // Forcefully terminates a process
        TerminateProcess = 205,

        // Retrieves information about a process
        GetProcessInfo = 206,

        // ---- System (300-399) ----

        // Retrieves system information (boot info, memory stats)
        GetInfo = 300,

        // ---- Memory (400-499) ----

        // Allocates contiguous pages for the calling process
        AllocPages = 400,

        // Frees previously allocated pages
        FreePages = 401,

        // Reads from a virtual memory address
        ReadMemory = 402,

        // Writes to a virtual memory address
        WriteMemory = 403,

        // ---- Console (500-599) ----

        // Writes a string to the console
        ConsoleWrite = 500,

        // Writes a string to the console followed by a newline
        ConsoleWriteLn = 501,

        // Reads a line of input from the console
        ConsoleRead = 502,

        // Clears the console screen
        ConsoleClear = 503
    };

    // ==================== SYSCALL ARGUMENTS ====================

    // Contains all possible arguments for any system call
    // Each syscall uses only the fields it needs
    struct SyscallArgs {
        // Primary resource path (e.g. file to open)
        const char* path;

        // Secondary path (e.g. destination for rename)
        const char* path2;

        // Output buffer for read operations
        void* buffer;

        // Input data for write operations
        const void* data;

        // Size of input data in bytes
        uint32_t size;

        // Size of output buffer in bytes
        uint32_t buffer_size;

        // Pointer to receive a count value (e.g. directory entry count)
        uint32_t* out_count;

        // Pointer to receive bytes read/written
        uint32_t* out_bytes;

        // Handle for operations on already-opened resources
        handle_t handle;

        // Virtual address for memory operations
        memory::vaddr_t vaddr;

        // Number of pages for memory allocation
        uint32_t num_pages;

        // Access flags for handle operations
        AccessFlags access_flags;

        // Cursor position for seek operations
        uint32_t cursor;

        // Exit code for process termination
        uint32_t exit_code;
    };

    // ==================== SYSCALL RESULT ====================

    // Contains all possible return values from any system call
    // Each syscall populates only the fields it needs
    struct SyscallResult {
        // Status code indicating success or failure
        Status status;

        // Returned handle (for open/create operations)
        handle_t handle;

        // Generic return value (e.g. PID, page count)
        uint32_t value;

        // Process exit code (for wait operations)
        uint32_t exit_code;
    };

    // ==================== SYSCALL ENTRY POINT ====================

    // Dispatches a system call based on its ID
    // The caller must be a valid process with appropriate privileges
    // All access checks are performed inside the handler
    KERNEL_API SyscallResult syscall(SyscallId id, const SyscallArgs& args);

} // namespace kernel