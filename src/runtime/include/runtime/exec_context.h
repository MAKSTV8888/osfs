#pragma once

#include <cstdint>

namespace runtime {
    // Forward declaration for Instruction from image.h
    struct Instruction;

    // Default limits
    constexpr uint32_t MAX_STACK = 65536;
    constexpr uint32_t MAX_FRAMES = 1024;
    constexpr uint32_t MAX_GLOBALS = 256;

    // Call frame layout (shared with asm)
    struct Frame {
        uint32_t function_index;
        uint32_t instruction_pointer;
        uint64_t base_pointer;
        uint64_t saved_sp;
        int32_t stack_base;
    };

    // Function bytecode container
    struct Function {
        const Instruction* instructions;
        uint32_t instruction_count;
        uint32_t parameter_count;
        uint64_t frame_size;
    };

    // Bytecode module container
    struct Module {
        const Function* functions;
        uint32_t function_count;
        uint32_t entry_function;
    };

    // Execution context (will be passed to execute_internal)
    struct ExecContext {
        // Operand stack
        // Operand values are 64-bit; existing 32-bit instructions extend their result.
        int64_t* stack;
        int32_t stack_top;

        // Call frames
        Frame* frames;
        int32_t frame_count;

        // Globals
        int64_t* globals;

        // Linear memory
        uint8_t* memory;
        uint64_t memory_size;

        // Memory management
        uint64_t heap_top;
        uint64_t sp;

        // Module
        const Function* functions;
        uint32_t function_count;

        // Strings
        const uint64_t* string_addresses;
        uint32_t string_count;

        // Syscall
        void* syscall_handler;
        void* user_data;

        // Result (written by execute_internal)
        int32_t exit_code;
        int32_t error_code;
        int64_t return_value;

        // Effective limits, bounded by MAX_STACK and MAX_FRAMES.
        uint32_t max_stack_size;
        uint32_t max_call_depth;

        // Guest address of the optional addressable global slot region.
        uint64_t global_base;
    };

} // namespace runtime