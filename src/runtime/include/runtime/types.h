#pragma once

#include <cstdint>

#if defined(_WIN32) && defined(RUNTIME_EXPORTS)
#define RUNTIME_API __declspec(dllexport)
#elif defined(_WIN32) && !defined(RUNTIME_STATIC)
#define RUNTIME_API __declspec(dllimport)
#else
#define RUNTIME_API
#endif

namespace runtime {

    // Callback invoked by the VM when a syscall instruction is executed
    using SyscallHandler = int32_t(*)(
        int32_t syscall_id,
        int32_t* args,
        uint32_t arg_count,
        void* user_data,
        uint8_t* memory_base,
        uint32_t memory_size
        );

    // Result of program execution
    struct ExecResult {
        // Process exit code
        int32_t exit_code;

        // Whether execution completed successfully
        bool success;

        // Optional error code
        int32_t error_code;

        // Complete value returned by the entry function; exit_code is its low 32 bits.
        int64_t return_value;
    };

    // Execution configuration for the VM
    struct VMConfig {
        // Maximum value stack size in 64-bit values (0 selects the hard limit).
        uint32_t max_stack_size;

        // Maximum call stack depth (0 selects the hard limit).
        uint32_t max_call_depth;

        // Syscall callback used by the VM
        SyscallHandler syscall_handler;

        // Opaque pointer passed to syscall handler
        void* user_data;

        // Base pointer to linear memory available to the program
        uint8_t* memory_base;

        // Size of linear memory in bytes
        uint64_t memory_size;

        // Offset where heap starts (after read-only string data)
        uint64_t heap_start;
    };

    // Default stack size
    constexpr uint32_t DEFAULT_MAX_STACK_SIZE = 4096;

    // Default maximum call depth
    constexpr uint32_t DEFAULT_MAX_CALL_DEPTH = 256;

    // Generic runtime error codes
    enum class ErrorCode : int32_t {
        None = 0,
        InvalidBytecode = 1,
        StackOverflow = 2,
        StackUnderflow = 3,
        InvalidLocalIndex = 4,
        InvalidJump = 5,
        InvalidFunction = 6,
        DivisionByZero = 7,
        InvalidOpcode = 8,
        SyscallFailed = 9
    };

} // namespace runtime