#pragma once

#include <kernel/types.h>
#include <kernel/syscall.h>

#include <cstdint>

namespace kernel::trace {

    // ==================== CONSTANTS ====================

    // Maximum number of trace entries stored in the ring buffer
    constexpr uint32_t MAX_TRACE_ENTRIES = 1024;

    // ==================== TRACE ENTRY ====================

    // Represents a single recorded syscall event
    struct TraceEntry {
        // Process that made the syscall
        pid_t pid;

        // Which syscall was invoked
        SyscallId syscall_id;

        // Result status of the syscall
        Status status;

        // Whether this entry is populated
        bool in_use;
    };

    // ==================== INITIALIZATION ====================

    // Initializes the trace subsystem and clears all entries
    KERNEL_API void init();

    // ==================== RECORDING ====================

    // Records a syscall invocation before it executes
    KERNEL_API void log_call(pid_t pid, SyscallId id);

    // Records a successful syscall result
    KERNEL_API void log_result(pid_t pid, SyscallId id, Status status);

    // Records a failed syscall result
    KERNEL_API void log_error(pid_t pid, SyscallId id, Status status);

    // ==================== QUERIES ====================

    // Returns the total number of recorded trace entries
    KERNEL_API uint32_t get_trace_count();

    // Retrieves a trace entry as a human-readable string
    // Format: "[pid=N] SyscallName -> StatusName"
    // Returns false if the index is out of range
    KERNEL_API bool get_trace_entry(uint32_t index, char* buffer, uint32_t buffer_size);

    // Retrieves a raw trace entry by index
    // Returns false if the index is out of range
    KERNEL_API bool get_trace_entry_raw(uint32_t index, TraceEntry& out_entry);

    // Clears all trace entries
    KERNEL_API void clear();

} // namespace kernel::trace