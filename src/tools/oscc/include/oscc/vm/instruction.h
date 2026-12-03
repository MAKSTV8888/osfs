#pragma once

#include <shared/opcode.h>

#include <cstdint>
#include <string>

namespace oscc::vm {

    // Represents a single bytecode instruction
    struct Instruction {
        // Instruction opcode
        shared::vm::Opcode opcode;

        // Primary operand
        int32_t operand;

        // Optional debug/comment text
        std::string comment;

        // The immediate is a module-local function index, not an integer.
        // ObjectWriter preserves this distinction for linker relocation;
        // regular OSVM images still contain ordinary PUSH_CONST instructions.
        bool function_relocation = false;
    };

    // Creates an instruction with no operand
    Instruction make_instruction(shared::vm::Opcode opcode);

    // Creates an instruction with one operand
    Instruction make_instruction(shared::vm::Opcode opcode, int32_t operand);

    // Returns a readable opcode name
    const char* opcode_to_string(shared::vm::Opcode opcode);

} // namespace oscc::vm