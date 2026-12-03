#pragma once

#include <cstdint>

namespace shared::vm {

    // Represents all bytecode instructions supported by the virtual machine
    enum class Opcode : uint8_t {
        PUSH_CONST = 0,
        POP = 1,
        DUP = 2,

        LOAD_GLOBAL = 3,
        STORE_GLOBAL = 4,

        ADD = 5,
        SUB = 6,
        MUL = 7,
        DIV = 8,
        MOD = 9,
        NEG = 10,

        CMP_EQ = 11,
        CMP_NE = 12,
        CMP_LT = 13,
        CMP_GT = 14,
        CMP_LE = 15,
        CMP_GE = 16,

        NOT = 17,

        JMP = 18,
        JMP_IF_FALSE = 19,
        JMP_IF_TRUE = 20,

        CALL = 21,
        RET = 22,

        SYSCALL = 23,
        HALT = 24,

        LOAD_8 = 25,
        LOAD_32 = 26,
        STORE_8 = 27,
        STORE_32 = 28,
        ALLOCA = 29,
        LOAD_STRING = 30,
        LOAD_LOCAL_ADDR = 31,
        SWAP = 32,

        UDIV = 33,
        UMOD = 34,
        UCMP_LT = 35,
        UCMP_GT = 36,
        UCMP_LE = 37,
        UCMP_GE = 38,

        LOAD_I8 = 39,
        LOAD_U8 = 40,
        LOAD_I16 = 41,
        LOAD_U16 = 42,
        STORE_16 = 43,

        FADD = 44,
        FSUB = 45,
        FMUL = 46,
        FDIV = 47,

        FCMP_EQ = 48,
        FCMP_NE = 49,
        FCMP_LT = 50,
        FCMP_GT = 51,
        FCMP_LE = 52,
        FCMP_GE = 53,

        I2F = 54,
        F2I = 55,
        FNEG = 56,

        CALL_INDIRECT = 57,
        LOAD_LOCAL_32 = 58,
        STORE_LOCAL_32 = 59,
        INC_LOCAL = 60,

        // 64-bit integer operations for the migrating VM
        ADD_I64 = 61,
        SUB_I64 = 62,
        MUL_I64 = 63,
        CMP_LT_I64 = 64,
        LOAD_64 = 65,
        STORE_64 = 66,
        DIV_I64 = 67,
        MOD_I64 = 68,
        UDIV_I64 = 69,
        UMOD_I64 = 70,
        NEG_I64 = 71,
        CMP_EQ_I64 = 72,
        CMP_NE_I64 = 73,
        CMP_GT_I64 = 74,
        CMP_LE_I64 = 75,
        CMP_GE_I64 = 76,
        UCMP_LT_I64 = 77,
        UCMP_GT_I64 = 78,
        UCMP_LE_I64 = 79,
        UCMP_GE_I64 = 80,
        I32_TO_I64 = 81,
        U32_TO_I64 = 82,
        F64_ADD = 83,
        F64_SUB = 84,
        F64_MUL = 85,
        F64_DIV = 86,
        F64_NEG = 87,
        F64_CMP_EQ = 88,
        F64_CMP_NE = 89,
        F64_CMP_LT = 90,
        F64_CMP_GT = 91,
        F64_CMP_LE = 92,
        F64_CMP_GE = 93,
        I64_TO_F64 = 94,
        F64_TO_I64 = 95,
        F32_TO_F64 = 96,
        F64_TO_F32 = 97,
        ALLOCA_64 = 98,
        U64_TO_F64 = 99,
        F64_TO_U64 = 100,
        I64_TO_F32 = 101,
        F32_TO_I64 = 102,
        U64_TO_F32 = 103,
        F32_TO_U64 = 104,
        LOAD_GLOBAL_ADDR = 105,
        BIT_AND_32 = 106, BIT_OR_32 = 107, BIT_XOR_32 = 108, BIT_NOT_32 = 109,
        SHL_32 = 110, SHR_I32 = 111, SHR_U32 = 112,
        BIT_AND_64 = 113, BIT_OR_64 = 114, BIT_XOR_64 = 115, BIT_NOT_64 = 116,
        SHL_64 = 117, SHR_I64 = 118, SHR_U64 = 119,
    };

} // namespace shared::vm