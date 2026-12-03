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
    };

} // namespace shared::vm