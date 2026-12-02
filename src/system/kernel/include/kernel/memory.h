#pragma once

#include <kernel/types.h>

#include <cstdint>

namespace kernel::memory {

    // ==================== CONSTANTS ====================

    // Virtual address type
    using vaddr_t = uint32_t;

    // Returned when allocation fails
    constexpr vaddr_t INVALID_VADDR = 0xFFFFFFFFu;

    // Size of a single memory page in bytes
    constexpr uint32_t PAGE_SIZE = 4096;

    // Maximum number of pages in the system
    constexpr uint32_t MAX_PAGES = 1024;

    // Total available memory in bytes
    constexpr uint32_t TOTAL_MEMORY = PAGE_SIZE * MAX_PAGES;

    // Base address for virtual memory mapping
    constexpr vaddr_t VADDR_BASE = 0x10000;

    // ==================== STRUCTURES ====================

    // Describes a single page in the page table
    struct PageEntry {
        // Whether this page is currently allocated
        bool in_use;

        // PID of the process that owns this page
        pid_t owner_pid;

        // Allocation group ID (pages allocated together share this)
        uint32_t alloc_id;
    };

    // ==================== INITIALIZATION ====================

    // Initializes the memory subsystem, clears all pages
    KERNEL_API void init();

    // ==================== ALLOCATION ====================

    // Allocates N contiguous pages for a process
    // Returns the virtual address of the first page, or INVALID_VADDR on failure
    KERNEL_API vaddr_t alloc(pid_t pid, uint32_t num_pages);

    // Frees an allocation by its virtual address without ownership checks
    // All pages with the same alloc_id are freed together
    KERNEL_API bool free(vaddr_t vaddr);

    // Frees an allocation by its virtual address with ownership validation
    // Returns AccessDenied if the caller does not own the allocation
    KERNEL_API Status free_for_pid(pid_t pid, vaddr_t vaddr);

    // Frees all pages owned by a specific process
    // Returns the number of pages that were freed
    KERNEL_API uint32_t free_all(pid_t pid);

    // ==================== DATA ACCESS ====================

    // Writes data to a virtual address
    // Validates that all touched pages belong to the specified process
    KERNEL_API Status write(pid_t pid, vaddr_t vaddr, const void* data, uint32_t size);

    // Reads data from a virtual address into a buffer
    // Validates that all touched pages belong to the specified process
    KERNEL_API Status read(pid_t pid, vaddr_t vaddr, void* buffer, uint32_t size);

    // ==================== STATISTICS ====================

    // Returns the total number of pages in the system
    KERNEL_API uint32_t get_total_pages();

    // Returns the number of currently free pages
    KERNEL_API uint32_t get_free_pages();

    // Returns the number of currently used pages
    KERNEL_API uint32_t get_used_pages();

    // Returns the number of pages owned by a specific process
    KERNEL_API uint32_t get_pages_for_pid(pid_t pid);

    // Returns a direct pointer to allocated memory at the given virtual address
    // Returns nullptr if the address is invalid or not owned by the process
    KERNEL_API uint8_t* get_ptr(pid_t pid, vaddr_t vaddr);

} // namespace kernel::memory