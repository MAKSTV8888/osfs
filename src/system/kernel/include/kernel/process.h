#pragma once

#include <kernel/types.h>
#include <kernel/memory.h>

#include <cstdint>

// Forward declaration to avoid including Windows.h in header
typedef void* HANDLE;
typedef unsigned long DWORD;

namespace kernel {

    // ==================== CONSTANTS ====================

    // Maximum number of simultaneous processes
    constexpr uint32_t MAX_PROCESSES = 64;

    // Default number of stack pages allocated for a new process
    constexpr uint32_t DEFAULT_STACK_PAGES = 4;

    // Default number of data/heap pages allocated for a new process
    constexpr uint32_t DEFAULT_DATA_PAGES = 16;

    // ==================== PROCESS STATE ====================

    // Represents the lifecycle state of a process
    enum class ProcessState : uint32_t {
        // Slot is empty and available
        Empty = 0,

        // Process has been created but not yet started
        Created = 1,

        // Process is currently executing
        Running = 2,

        // Process has been asked to stop gracefully
        Stopping = 3,

        // Process has finished execution
        Stopped = 4
    };

    // ==================== PROCESS LEVEL ====================

    // Privilege level of a process
    enum class ProcessLevel : uint32_t {
        // Regular application
        User = 0,

        // Elevated application (admin rights)
        Admin = 1,

        // System service or driver
        System = 2,

        // Kernel internal process
        Kernel = 3
    };

    // ==================== PROCESS INFO ====================

    // Safe copy of process information returned to callers
    struct ProcessInfo {
        // Process identifier
        pid_t pid;

        // Current lifecycle state
        ProcessState state;

        // Privilege level
        ProcessLevel level;

        // Process name (null-terminated)
        char name[64];

        // Virtual address of stack base
        memory::vaddr_t stack_base;

        // Number of stack pages
        uint32_t stack_pages;

        // Virtual address of stack top
        memory::vaddr_t stack_top;

        // Virtual address of code section
        memory::vaddr_t code_base;

        // Number of code pages
        uint32_t code_pages;

        // Actual size of loaded code in bytes
        uint32_t code_size;

        // Exit code after process has stopped
        uint32_t exit_code;

        // Virtual address of data/heap region
        memory::vaddr_t data_base;

        // Number of data/heap pages
        uint32_t data_pages;
    };

    // ==================== INITIALIZATION ====================

    // Initializes the process table and creates the kernel process (PID 0)
    KERNEL_API void process_table_init();

    // ==================== PROCESS LIFECYCLE ====================

    // Creates a new process with the given name and privilege level
    // Allocates stack memory automatically
    // Returns INVALID_PID on failure
    KERNEL_API pid_t process_create(const char* name, ProcessLevel level);

    // Starts execution of a created process in a new thread
    // Process must be in Created state
    KERNEL_API bool process_start(pid_t pid);

    // Requests a process to stop gracefully, then cleans up resources
    // Cannot kill the kernel process (PID 0)
    KERNEL_API bool process_kill(pid_t pid);

    // Blocks until the process finishes, then returns its exit code
    // The process is automatically cleaned up after waiting
    KERNEL_API bool process_wait(pid_t pid, uint32_t& exit_code);

    // Loads code into an already created process
    // Allocates code pages and copies the image into process memory
    KERNEL_API Status process_load_code(pid_t pid, const void* code, uint32_t size);

    // ==================== PROCESS QUERIES ====================

    // Returns the PID of the current process on the calling thread
    KERNEL_API pid_t process_current();

    // Sets the current process for the calling thread
    KERNEL_API void process_set_current(pid_t pid);

    // Retrieves a safe copy of process information
    // Returns false if the PID is invalid or process is not in use
    KERNEL_API bool process_get_info(pid_t pid, ProcessInfo& out_info);

    // Checks whether a process exists and is in use
    KERNEL_API bool process_exists(pid_t pid);

    // Returns the current state of a process
    // Returns ProcessState::Empty if the PID is invalid
    KERNEL_API ProcessState process_get_state(pid_t pid);

} // namespace kernel