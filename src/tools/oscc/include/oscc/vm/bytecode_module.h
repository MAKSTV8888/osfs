#pragma once

#include <oscc/vm/instruction.h>

#include <cstdint>
#include <string>
#include <vector>

namespace oscc::vm {

    // Represents a compiled function in bytecode form
    struct BytecodeFunction {
        // Function name
        std::string name;

        // Function instructions
        std::vector<Instruction> instructions;

        // Number of parameters
        uint32_t parameter_count;

        // Stack frame size in bytes
        uint64_t frame_size;
    };

    // Represents a compiled bytecode module
    struct BytecodeModule {
        // False if code generation exceeded representable frame limits.
        bool valid = true;
        // All compiled functions
        std::vector<BytecodeFunction> functions;

        // Source declaration index to object function index. Defined functions
        // precede imports so direct images can use the same operands.
        std::vector<uint32_t> function_indices;
        uint32_t defined_function_count = UINT32_MAX;

        // Named globals can occupy several contiguous eight-byte slots.
        std::vector<uint32_t> global_indices;
        std::vector<uint32_t> global_sizes;
        std::vector<uint32_t> global_byte_sizes;
        uint32_t named_global_slot_count = 0;
        // Includes module-private slots used for function-local statics.
        uint32_t global_slot_count = 0;

        // Index of the hidden @init function for globals (-1 if none)
        int32_t init_function_index = -1;
    };

    // Finds a function by name
    BytecodeFunction* find_function(BytecodeModule& module, const std::string& name);

    // Finds a function by name
    const BytecodeFunction* find_function(const BytecodeModule& module, const std::string& name);

} // namespace oscc::vm