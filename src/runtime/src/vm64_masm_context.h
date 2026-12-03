#pragma once

// Private, temporary C++ <-> MASM contract. Not a guest ABI.
#include <runtime/vm64.h>

#include <cstddef>
#include <cstdint>

namespace runtime::vm64 {
    struct MasmContext {
        const Instruction* code;
        uint64_t code_size;
        const Value* constants;
        uint64_t constant_count;
        Value* stack;
        uint64_t stack_limit;
        uint64_t max_steps;
        uint64_t result;
        int32_t error;
        uint8_t* memory;
        uint64_t memory_size;
        uint64_t frame_base;
    };
    static_assert(sizeof(Instruction) == 8 && offsetof(Instruction, opcode) == 0 && offsetof(Instruction, operand) == 4);
    static_assert(offsetof(MasmContext, code) == 0 && offsetof(MasmContext, code_size) == 8);
    static_assert(offsetof(MasmContext, constants) == 16 && offsetof(MasmContext, constant_count) == 24);
    static_assert(offsetof(MasmContext, stack) == 32 && offsetof(MasmContext, stack_limit) == 40);
    static_assert(offsetof(MasmContext, max_steps) == 48 && offsetof(MasmContext, result) == 56);
    static_assert(offsetof(MasmContext, error) == 64 && offsetof(MasmContext, memory) == 72);
    static_assert(offsetof(MasmContext, memory_size) == 80 && offsetof(MasmContext, frame_base) == 88);

    // Enum checks make accidental opcode reordering a build error.
    static_assert(static_cast<int>(Opcode::PUSH_I32) == 0 && static_cast<int>(Opcode::PUSH_U32) == 1);
    static_assert(static_cast<int>(Opcode::PUSH_POOL64) == 2 && static_cast<int>(Opcode::POP) == 3);
    static_assert(static_cast<int>(Opcode::DUP) == 4 && static_cast<int>(Opcode::SWAP) == 5);
    static_assert(static_cast<int>(Opcode::ADD_I32) == 6 && static_cast<int>(Opcode::SUB_I32) == 7 && static_cast<int>(Opcode::MUL_I32) == 8);
    static_assert(static_cast<int>(Opcode::ADD_I64) == 16 && static_cast<int>(Opcode::SUB_I64) == 17 && static_cast<int>(Opcode::MUL_I64) == 18);
    static_assert(static_cast<int>(Opcode::CMP_EQ) == 23 && static_cast<int>(Opcode::CMP_NE) == 24);
    static_assert(static_cast<int>(Opcode::CMP_LT_I32) == 25 && static_cast<int>(Opcode::CMP_LT_U32) == 26);
    static_assert(static_cast<int>(Opcode::CMP_LT_I64) == 27 && static_cast<int>(Opcode::CMP_LT_U64) == 28);
    static_assert(static_cast<int>(Opcode::NOT) == 29 && static_cast<int>(Opcode::JMP) == 30);
    static_assert(static_cast<int>(Opcode::JMP_IF_FALSE) == 31 && static_cast<int>(Opcode::JMP_IF_TRUE) == 32);
    static_assert(static_cast<int>(Opcode::RET) == 36 && static_cast<int>(Opcode::HALT) == 37);
    static_assert(static_cast<int>(Opcode::LOCAL_ADDR) == 38 && static_cast<int>(Opcode::LOAD_I8) == 39);
    static_assert(static_cast<int>(Opcode::LOAD_U8) == 40 && static_cast<int>(Opcode::LOAD_I16) == 41 && static_cast<int>(Opcode::LOAD_U16) == 42);
    static_assert(static_cast<int>(Opcode::LOAD_I32) == 43 && static_cast<int>(Opcode::LOAD_U32) == 44 && static_cast<int>(Opcode::LOAD_64) == 45);
    static_assert(static_cast<int>(Opcode::STORE_8) == 46 && static_cast<int>(Opcode::STORE_16) == 47 && static_cast<int>(Opcode::STORE_32) == 48 && static_cast<int>(Opcode::STORE_64) == 49);
    static_assert(static_cast<int>(Error::InvalidInstruction) == 2 && static_cast<int>(Error::InvalidJump) == 4);
    static_assert(static_cast<int>(Error::InvalidConstant) == 5);
    static_assert(static_cast<int>(Error::StackUnderflow) == 6 && static_cast<int>(Error::StackOverflow) == 7);
    static_assert(static_cast<int>(Error::InvalidMemory) == 8);
    static_assert(static_cast<int>(Error::StepLimit) == 13);
}
