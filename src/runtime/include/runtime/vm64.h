#pragma once

// Experimental 64-bit reference core for the next guest ABI. It is not yet
// connected to the production C+ compiler, image format, or production MASM VM.
// An experimental MASM subset, AST bridge and TV64 serialization are available through
// explicit opt-in compiler commands; neither is a stable production ABI.
#include <cstdint>
#include <span>

namespace runtime::vm64 {

    using Value = uint64_t;
    using Address = uint64_t;

    // This is an in-memory test representation, not an on-disk encoding.
    // operands for constants, functions and jumps are indices, not addresses.
    enum class Opcode : uint8_t {
        PUSH_I32, PUSH_U32, PUSH_POOL64,
        POP, DUP, SWAP,
        ADD_I32, SUB_I32, MUL_I32, DIV_I32, MOD_I32,
        ADD_U32, SUB_U32, MUL_U32, DIV_U32, MOD_U32,
        ADD_I64, SUB_I64, MUL_I64, DIV_I64, MOD_I64,
        DIV_U64, MOD_U64,
        CMP_EQ, CMP_NE, CMP_LT_I32, CMP_LT_U32, CMP_LT_I64, CMP_LT_U64,
        NOT,
        JMP, JMP_IF_FALSE, JMP_IF_TRUE,
        FUNCTION_ADDR, CALL, CALL_INDIRECT, RET, HALT,
        LOCAL_ADDR,
        LOAD_I8, LOAD_U8, LOAD_I16, LOAD_U16, LOAD_I32, LOAD_U32, LOAD_64,
        STORE_8, STORE_16, STORE_32, STORE_64,
        ADD_F32, SUB_F32, MUL_F32, DIV_F32,
        CMP_EQ_F32, CMP_NE_F32, CMP_LT_F32, CMP_LE_F32,
        ADD_F64, SUB_F64, MUL_F64, DIV_F64,
        CMP_EQ_F64, CMP_NE_F64, CMP_LT_F64, CMP_LE_F64,
        I32_TO_F32, U32_TO_F32, I64_TO_F32, U64_TO_F32,
        I32_TO_F64, U32_TO_F64, I64_TO_F64, U64_TO_F64,
        F32_TO_I32, F32_TO_U32, F32_TO_I64, F32_TO_U64,
        F64_TO_I32, F64_TO_U32, F64_TO_I64, F64_TO_U64,
        BIT_AND_I32, BIT_OR_I32, BIT_XOR_I32,
        BIT_AND_U32, BIT_OR_U32, BIT_XOR_U32,
        BIT_AND_64, BIT_OR_64, BIT_XOR_64,
        BIT_NOT_I32, BIT_NOT_U32, BIT_NOT_64,
        SHL_I32, SHL_U32, SHR_I32, SHR_U32,
        SHL_64, SHR_I64, SHR_U64
    };

    struct Instruction {
        Opcode opcode;
        int32_t operand;
    };

    struct Function {
        std::span<const Instruction> instructions;
        uint32_t parameter_count;
        uint64_t frame_size;
    };

    struct Program {
        std::span<const Function> functions;
        std::span<const Value> constants;
        uint32_t entry_function;
        // Minimum reserved guest address range [0, required_heap_end).
        // Test-only metadata; not a final image or memory ABI.
        uint64_t required_heap_end = 8;
    };

    enum class Error {
        None,
        InvalidProgram,
        InvalidInstruction,
        InvalidFunction,
        InvalidJump,
        InvalidConstant,
        StackUnderflow,
        StackOverflow,
        InvalidMemory,
        DivisionByZero,
        DivisionOverflow,
        InvalidConversion,
        InvalidShift,
        StepLimit
    };

    struct Result {
        Error error;
        Value value;
        bool success() const { return error == Error::None; }
    };

    struct Limits {
        uint64_t heap_end = 8; // guest address 0 is reserved for null
        uint64_t max_steps = 0; // 0 means unlimited
        uint32_t max_values = 65536;
        uint32_t max_frames = 1024;
    };

    // This mutates guest memory, but keeps the program and host addresses
    // separate: a guest pointer is always a byte offset, never a host pointer.
    Result execute(const Program& program, std::span<uint8_t> memory, const Limits& limits = {});

} // namespace runtime::vm64
