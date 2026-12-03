#include <runtime/vm64.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#elif defined(__linux__)
#include <sys/mman.h>
#include <unistd.h>
#endif

using namespace runtime::vm64;

static Instruction ins(Opcode opcode, int32_t operand = 0) {
    return { opcode, operand };
}

static Result run(
    const std::vector<Instruction>& entry,
    const std::vector<Value>& constants = {},
    const std::vector<Instruction>& callee = {},
    uint32_t params = 0,
    uint64_t callee_frame = 0,
    uint64_t entry_frame = 0,
    Limits limits = {}
) {
    std::vector<uint8_t> memory(256, 0);
    const std::array<Function, 2> functions = { { { entry, 0, entry_frame },
                                                  { callee, params, callee_frame } } };
    Program program{ std::span(functions).first(callee.empty() ? 1 : 2), constants, 0 };
    return execute(program, memory, limits);
}

int main() {
    int passed = 0, failed = 0;
    auto value = [&](const char* name, Result result, Value expected) {
        if (result.success() && result.value == expected) {
            ++passed;
        }
        else {
            std::cerr << "FAIL " << name << ": error=" << static_cast<int>(result.error)
                      << " value=" << result.value << " expected=" << expected << "\n";
            ++failed;
        }
    };
    auto error = [&](const char* name, Result result, Error expected) {
        if (result.error == expected) {
            ++passed;
        }
        else {
            std::cerr << "FAIL " << name << ": error=" << static_cast<int>(result.error)
                      << " expected=" << static_cast<int>(expected) << "\n";
            ++failed;
        }
    };

    const auto binary = [&](Opcode op, Value a, Value b) {
        return run(
            { ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_POOL64, 1), ins(op), ins(Opcode::RET) }, { a, b }
        );
    };
    const auto unary = [&](Opcode op, Value a) {
        return run({ ins(Opcode::PUSH_POOL64, 0), ins(op), ins(Opcode::RET) }, { a });
    };
    value(
        "signed bit and",
        binary(Opcode::BIT_AND_I32, 0x1234567880000000ULL, UINT32_MAX),
        static_cast<Value>(static_cast<int64_t>(INT32_MIN))
    );
    value(
        "signed bit or",
        binary(Opcode::BIT_OR_I32, 0, 0x80000000ULL),
        static_cast<Value>(static_cast<int64_t>(INT32_MIN))
    );
    value("signed bit xor", binary(Opcode::BIT_XOR_I32, 0, UINT32_MAX), UINT64_MAX);
    value("unsigned bit and", binary(Opcode::BIT_AND_U32, UINT64_MAX, UINT32_MAX), UINT32_MAX);
    value("unsigned bit or", binary(Opcode::BIT_OR_U32, 0, 0x80000000ULL), 0x80000000ULL);
    value("unsigned bit xor", binary(Opcode::BIT_XOR_U32, 0, UINT64_MAX), UINT32_MAX);
    value("64-bit and", binary(Opcode::BIT_AND_64, UINT64_MAX, 0x100000000ULL), 0x100000000ULL);
    value("64-bit or", binary(Opcode::BIT_OR_64, 1, 0x100000000ULL), 0x100000001ULL);
    value("64-bit xor", binary(Opcode::BIT_XOR_64, UINT64_MAX, 1), UINT64_MAX - 1);
    value("signed 32 bit not", unary(Opcode::BIT_NOT_I32, 0), UINT64_MAX);
    value("unsigned 32 bit not", unary(Opcode::BIT_NOT_U32, 0), UINT32_MAX);
    value("64-bit bit not", unary(Opcode::BIT_NOT_64, 0), UINT64_MAX);
    value(
        "signed 32 left shift",
        binary(Opcode::SHL_I32, 1, 31),
        static_cast<Value>(static_cast<int64_t>(INT32_MIN))
    );
    value("unsigned 32 left shift", binary(Opcode::SHL_U32, 1, 31), 0x80000000ULL);
    value("signed 32 right shift", binary(Opcode::SHR_I32, 0x80000000ULL, 31), UINT64_MAX);
    value("unsigned 32 right shift", binary(Opcode::SHR_U32, UINT64_MAX, 31), 1);
    value("64-bit left shift", binary(Opcode::SHL_64, 1, 63), 0x8000000000000000ULL);
    value("signed 64 right shift", binary(Opcode::SHR_I64, 0x8000000000000000ULL, 63), UINT64_MAX);
    value("unsigned 64 right shift", binary(Opcode::SHR_U64, UINT64_MAX, 63), 1);
    value(
        "signed 32 shift zero",
        binary(Opcode::SHR_I32, 0x80000000ULL, 0),
        static_cast<Value>(static_cast<int64_t>(INT32_MIN))
    );
    value("signed 64 shift zero", binary(Opcode::SHR_I64, 0x8000000000000000ULL, 0), 0x8000000000000000ULL);
    error("32-bit overshift", binary(Opcode::SHL_U32, 1, 32), Error::InvalidShift);
    error("64-bit overshift", binary(Opcode::SHR_I64, 1, 64), Error::InvalidShift);
    for (Opcode op : { Opcode::SHL_I32, Opcode::SHL_U32, Opcode::SHR_I32, Opcode::SHR_U32 }) {
        error("all 32-bit shifts reject count 32", binary(op, 1, 32), Error::InvalidShift);
    }
    for (Opcode op : { Opcode::SHL_64, Opcode::SHR_I64, Opcode::SHR_U64 }) {
        error("all 64-bit shifts reject count 64", binary(op, 1, 64), Error::InvalidShift);
    }
    error("negative shift count", binary(Opcode::SHL_64, 1, UINT64_MAX), Error::InvalidShift);
    error(
        "large shift count is not truncated", binary(Opcode::SHR_U32, 1, 0x100000000ULL), Error::InvalidShift
    );
    error("bitwise underflow", run({ ins(Opcode::BIT_XOR_64), ins(Opcode::RET) }), Error::StackUnderflow);
    error(
        "bitwise not underflow", run({ ins(Opcode::BIT_NOT_U32), ins(Opcode::RET) }), Error::StackUnderflow
    );

    value("signed 32 immediate", run({ ins(Opcode::PUSH_I32, -1), ins(Opcode::RET) }), UINT64_MAX);
    value("unsigned 32 immediate", run({ ins(Opcode::PUSH_U32, -1), ins(Opcode::RET) }), UINT32_MAX);
    value(
        "64-bit constant",
        run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::RET) }, { 0xfedcba9876543210ULL }),
        0xfedcba9876543210ULL
    );
    value(
        "64-bit add",
        run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_I32, 3), ins(Opcode::ADD_I64), ins(Opcode::RET) },
            { 0x100000000ULL }),
        0x100000003ULL
    );
    value(
        "64-bit subtraction",
        run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_I32, 3), ins(Opcode::SUB_I64), ins(Opcode::RET) },
            { 0x100000000ULL }),
        0xfffffffdULL
    );
    value(
        "64-bit multiply",
        run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_I32, 3), ins(Opcode::MUL_I64), ins(Opcode::RET) },
            { 0x100000000ULL }),
        0x300000000ULL
    );
    value(
        "signed 64 division",
        run({ ins(Opcode::PUSH_I32, -9), ins(Opcode::PUSH_I32, 2), ins(Opcode::DIV_I64), ins(Opcode::RET) }),
        static_cast<Value>(-4)
    );
    value(
        "signed 64 modulo",
        run({ ins(Opcode::PUSH_I32, -9), ins(Opcode::PUSH_I32, 2), ins(Opcode::MOD_I64), ins(Opcode::RET) }),
        UINT64_MAX
    );
    value(
        "unsigned 64 division",
        run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_I32, 2), ins(Opcode::DIV_U64), ins(Opcode::RET) },
            { UINT64_MAX }),
        0x7fffffffffffffffULL
    );
    value(
        "unsigned 64 modulo",
        run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_I32, 2), ins(Opcode::MOD_U64), ins(Opcode::RET) },
            { UINT64_MAX }),
        1
    );
    value(
        "signed 32 wrap",
        run({ ins(Opcode::PUSH_I32, INT32_MAX),
              ins(Opcode::PUSH_I32, 1),
              ins(Opcode::ADD_I32),
              ins(Opcode::RET) }),
        static_cast<Value>(static_cast<int64_t>(INT32_MIN))
    );
    value(
        "unsigned 32 wrap",
        run({ ins(Opcode::PUSH_U32, -1), ins(Opcode::PUSH_I32, 1), ins(Opcode::ADD_U32), ins(Opcode::RET) }),
        0
    );
    value(
        "signed 32 subtract",
        run({ ins(Opcode::PUSH_I32, -3), ins(Opcode::PUSH_I32, 4), ins(Opcode::SUB_I32), ins(Opcode::RET) }),
        static_cast<Value>(-7)
    );
    value(
        "unsigned 32 multiply",
        run({ ins(Opcode::PUSH_U32, -1), ins(Opcode::PUSH_I32, 2), ins(Opcode::MUL_U32), ins(Opcode::RET) }),
        0xfffffffeULL
    );
    value(
        "unsigned 32 divide",
        run({ ins(Opcode::PUSH_U32, -1), ins(Opcode::PUSH_I32, 2), ins(Opcode::DIV_U32), ins(Opcode::RET) }),
        INT32_MAX
    );
    value(
        "signed 64 compare",
        run(
            { ins(Opcode::PUSH_I32, -1), ins(Opcode::PUSH_I32, 1), ins(Opcode::CMP_LT_I64), ins(Opcode::RET) }
        ),
        1
    );
    value(
        "unsigned 64 compare",
        run(
            { ins(Opcode::PUSH_I32, -1), ins(Opcode::PUSH_I32, 1), ins(Opcode::CMP_LT_U64), ins(Opcode::RET) }
        ),
        0
    );
    value(
        "conditional branch",
        run({ ins(Opcode::PUSH_I32, 0),
              ins(Opcode::JMP_IF_FALSE, 4),
              ins(Opcode::PUSH_I32, 0),
              ins(Opcode::RET),
              ins(Opcode::PUSH_I32, 42),
              ins(Opcode::RET) }),
        42
    );
    value(
        "stack dup and swap",
        run({ ins(Opcode::PUSH_I32, 1),
              ins(Opcode::PUSH_I32, 2),
              ins(Opcode::SWAP),
              ins(Opcode::DUP),
              ins(Opcode::ADD_I64),
              ins(Opcode::ADD_I64),
              ins(Opcode::RET) }),
        4
    );
    value(
        "float64 add",
        run({ ins(Opcode::PUSH_POOL64, 0),
              ins(Opcode::PUSH_POOL64, 1),
              ins(Opcode::ADD_F64),
              ins(Opcode::RET) },
            { std::bit_cast<Value>(1.5), std::bit_cast<Value>(2.25) }),
        std::bit_cast<Value>(3.75)
    );
    value(
        "NaN comparison",
        run({ ins(Opcode::PUSH_POOL64, 0),
              ins(Opcode::PUSH_POOL64, 1),
              ins(Opcode::CMP_LT_F64),
              ins(Opcode::RET) },
            { 0x7ff8000000000000ULL, std::bit_cast<Value>(1.0) }),
        0
    );
    // Floating values use their IEEE bits, with f32 in the low 32 bits.
    const auto convert = [&](Opcode op, Value input) {
        return run({ ins(Opcode::PUSH_POOL64, 0), ins(op), ins(Opcode::RET) }, { input });
    };
    const auto f32 = [](float input) -> Value {
        return std::bit_cast<uint32_t>(input);
    };
    const auto f64 = [](double input) -> Value {
        return std::bit_cast<Value>(input);
    };
    const auto float_binary = [&](Opcode op, Value a, Value b) {
        return run(
            { ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_POOL64, 1), ins(op), ins(Opcode::RET) }, { a, b }
        );
    };
    value("f32 add", float_binary(Opcode::ADD_F32, f32(1.5f), f32(2.25f)), f32(3.75f));
    value("f32 subtract", float_binary(Opcode::SUB_F32, f32(1.5f), f32(2.25f)), f32(-0.75f));
    value("f32 multiply", float_binary(Opcode::MUL_F32, f32(-1.5f), f32(2.0f)), f32(-3.0f));
    value("f32 divide", float_binary(Opcode::DIV_F32, f32(3.0f), f32(2.0f)), f32(1.5f));
    value(
        "f32 division by zero is infinity",
        float_binary(Opcode::DIV_F32, f32(1.0f), f32(0.0f)),
        f32(std::numeric_limits<float>::infinity())
    );
    value("f32 negative zero equals zero", float_binary(Opcode::CMP_EQ_F32, f32(-0.0f), f32(0.0f)), 1);
    value(
        "f32 nan inequality",
        float_binary(Opcode::CMP_NE_F32, f32(std::numeric_limits<float>::quiet_NaN()), f32(1.0f)),
        1
    );
    value(
        "f32 nan less than",
        float_binary(Opcode::CMP_LT_F32, f32(std::numeric_limits<float>::quiet_NaN()), f32(1.0f)),
        0
    );
    value("f32 less or equal", float_binary(Opcode::CMP_LE_F32, f32(2.0f), f32(2.0f)), 1);
    value(
        "f32 operands ignore high bits",
        float_binary(Opcode::ADD_F32, f32(1.0f) | 0xffffffff00000000ULL, f32(2.0f)),
        f32(3.0f)
    );
    value("i32 to f32", convert(Opcode::I32_TO_F32, 0xfffffffffffffffdULL), f32(-3.0f));
    value("u32 to f32", convert(Opcode::U32_TO_F32, 0xffffffff00000004ULL), f32(4.0f));
    value("i64 to f32", convert(Opcode::I64_TO_F32, static_cast<Value>(-4294967296LL)), f32(-4294967296.0f));
    value("u64 to f32", convert(Opcode::U64_TO_F32, 0x100000000ULL), f32(4294967296.0f));
    value("i32 to f64", convert(Opcode::I32_TO_F64, 0xfffffffffffffffdULL), f64(-3.0));
    value("u32 to f64", convert(Opcode::U32_TO_F64, UINT64_MAX), f64(4294967295.0));
    value("i64 to f64", convert(Opcode::I64_TO_F64, static_cast<Value>(-4294967296LL)), f64(-4294967296.0));
    value("u64 to f64", convert(Opcode::U64_TO_F64, 0x100000000ULL), f64(4294967296.0));
    value("f32 to i32 truncates", convert(Opcode::F32_TO_I32, f32(-3.9f)), static_cast<Value>(-3));
    value("f32 to u32 truncates", convert(Opcode::F32_TO_U32, f32(3.9f)), 3);
    value("f32 to i64", convert(Opcode::F32_TO_I64, f32(-4294967296.0f)), static_cast<Value>(-4294967296LL));
    value("f32 to u64", convert(Opcode::F32_TO_U64, f32(4294967296.0f)), 0x100000000ULL);
    value("f64 to i32 truncates", convert(Opcode::F64_TO_I32, f64(-3.9)), static_cast<Value>(-3));
    value("f64 to u32 truncates", convert(Opcode::F64_TO_U32, f64(3.9)), 3);
    value("f64 to i64", convert(Opcode::F64_TO_I64, f64(-4294967296.0)), static_cast<Value>(-4294967296LL));
    value("f64 to u64", convert(Opcode::F64_TO_U64, f64(4294967296.0)), 0x100000000ULL);
    value("unsigned conversion negative fraction", convert(Opcode::F64_TO_U64, f64(-0.75)), 0);
    value(
        "i32 lower edge after truncation",
        convert(Opcode::F64_TO_I32, f64(-2147483648.75)),
        static_cast<Value>(static_cast<int64_t>(INT32_MIN))
    );
    value("u32 maximum", convert(Opcode::F64_TO_U32, f64(4294967295.0)), UINT32_MAX);
    value("i64 minimum", convert(Opcode::F64_TO_I64, f64(-0x1p63)), 0x8000000000000000ULL);
    value(
        "largest representable f64 below u64 limit",
        convert(Opcode::F64_TO_U64, f64(std::nextafter(0x1p64, 0.0))),
        0xfffffffffffff800ULL
    );
    error("nan conversion", convert(Opcode::F64_TO_I64, 0x7ff8000000000000ULL), Error::InvalidConversion);
    error(
        "infinite conversion",
        convert(Opcode::F32_TO_U32, f32(std::numeric_limits<float>::infinity())),
        Error::InvalidConversion
    );
    error("i32 positive overflow", convert(Opcode::F64_TO_I32, f64(0x1p31)), Error::InvalidConversion);
    error("i32 negative overflow", convert(Opcode::F64_TO_I32, f64(-2147483649.0)), Error::InvalidConversion);
    error("u32 overflow", convert(Opcode::F64_TO_U32, f64(0x1p32)), Error::InvalidConversion);
    error("negative to unsigned overflow", convert(Opcode::F64_TO_U64, f64(-1.0)), Error::InvalidConversion);
    error("i64 positive overflow", convert(Opcode::F64_TO_I64, f64(0x1p63)), Error::InvalidConversion);
    error(
        "i64 negative overflow",
        convert(Opcode::F64_TO_I64, f64(std::nextafter(-0x1p63, -std::numeric_limits<double>::infinity()))),
        Error::InvalidConversion
    );
    error("u64 overflow", convert(Opcode::F64_TO_U64, f64(0x1p64)), Error::InvalidConversion);
    value("f32 ignores high stack bits", convert(Opcode::F32_TO_I32, 0xffffffff00000000ULL | f32(42.0f)), 42);
    error(
        "f32 nan conversion",
        convert(Opcode::F32_TO_I64, f32(std::numeric_limits<float>::quiet_NaN())),
        Error::InvalidConversion
    );
    error("f32 to u32 upper edge", convert(Opcode::F32_TO_U32, f32(0x1p32f)), Error::InvalidConversion);
    error("f32 to i64 upper edge", convert(Opcode::F32_TO_I64, f32(0x1p63f)), Error::InvalidConversion);
    error("f32 to u64 upper edge", convert(Opcode::F32_TO_U64, f32(0x1p64f)), Error::InvalidConversion);
    error(
        "conversion stack underflow",
        run({ ins(Opcode::F32_TO_I32), ins(Opcode::RET) }),
        Error::StackUnderflow
    );
    value(
        "64-bit load/store",
        run({ ins(Opcode::PUSH_I32, 16),
              ins(Opcode::PUSH_POOL64, 0),
              ins(Opcode::STORE_64),
              ins(Opcode::PUSH_I32, 16),
              ins(Opcode::LOAD_64),
              ins(Opcode::RET) },
            { 0xfedcba9876543210ULL }),
        0xfedcba9876543210ULL
    );
    value(
        "32-bit signed load",
        run({ ins(Opcode::PUSH_I32, 16),
              ins(Opcode::PUSH_U32, -1),
              ins(Opcode::STORE_32),
              ins(Opcode::PUSH_I32, 16),
              ins(Opcode::LOAD_I32),
              ins(Opcode::RET) }),
        UINT64_MAX
    );
    value(
        "32-bit unsigned load",
        run({ ins(Opcode::PUSH_I32, 16),
              ins(Opcode::PUSH_U32, -1),
              ins(Opcode::STORE_32),
              ins(Opcode::PUSH_I32, 16),
              ins(Opcode::LOAD_U32),
              ins(Opcode::RET) }),
        UINT32_MAX
    );
    value(
        "signed 8-bit load",
        run({ ins(Opcode::PUSH_I32, 16),
              ins(Opcode::PUSH_I32, 255),
              ins(Opcode::STORE_8),
              ins(Opcode::PUSH_I32, 16),
              ins(Opcode::LOAD_I8),
              ins(Opcode::RET) }),
        UINT64_MAX
    );
    value(
        "signed 16-bit load",
        run({ ins(Opcode::PUSH_I32, 16),
              ins(Opcode::PUSH_I32, 65535),
              ins(Opcode::STORE_16),
              ins(Opcode::PUSH_I32, 16),
              ins(Opcode::LOAD_I16),
              ins(Opcode::RET) }),
        UINT64_MAX
    );
    const std::vector<Instruction> callee = { ins(Opcode::LOCAL_ADDR, 0), ins(Opcode::LOAD_64),
                                              ins(Opcode::LOCAL_ADDR, 8), ins(Opcode::LOAD_64),
                                              ins(Opcode::ADD_I64),       ins(Opcode::RET) };
    value(
        "call with 64-bit arguments",
        run({ ins(Opcode::PUSH_POOL64, 0),
              ins(Opcode::PUSH_I32, 42),
              ins(Opcode::CALL, 1),
              ins(Opcode::RET) },
            { 0x100000000ULL },
            callee,
            2,
            16),
        0x10000002aULL
    );
    value(
        "indirect 64-bit call",
        run({ ins(Opcode::PUSH_POOL64, 0),
              ins(Opcode::PUSH_I32, 42),
              ins(Opcode::FUNCTION_ADDR, 1),
              ins(Opcode::CALL_INDIRECT),
              ins(Opcode::RET) },
            { 0x100000000ULL },
            callee,
            2,
            16),
        0x10000002aULL
    );
    value(
        "caller operand preserved",
        run({ ins(Opcode::PUSH_I32, 100),
              ins(Opcode::PUSH_I32, 1),
              ins(Opcode::CALL, 1),
              ins(Opcode::ADD_I64),
              ins(Opcode::RET) },
            {},
            { ins(Opcode::LOCAL_ADDR, 0), ins(Opcode::LOAD_64), ins(Opcode::RET) },
            1,
            8),
        101
    );
    const std::vector<Instruction> narrow_callee = {
        ins(Opcode::LOCAL_ADDR, 0), ins(Opcode::LOAD_I8), ins(Opcode::LOCAL_ADDR, 8),
        ins(Opcode::LOAD_I16),      ins(Opcode::ADD_I32), ins(Opcode::LOCAL_ADDR, 16),
        ins(Opcode::LOAD_I32),      ins(Opcode::ADD_I32), ins(Opcode::RET)
    };
    value(
        "narrow parameters in 64-bit slots",
        run({ ins(Opcode::PUSH_I32, -1),
              ins(Opcode::PUSH_I32, -2),
              ins(Opcode::PUSH_I32, 45),
              ins(Opcode::CALL, 1),
              ins(Opcode::RET) },
            {},
            narrow_callee,
            3,
            24),
        42
    );
    const std::vector<Instruction> factorial = { ins(Opcode::LOCAL_ADDR, 0),
                                                 ins(Opcode::LOAD_64),
                                                 ins(Opcode::PUSH_I32, 2),
                                                 ins(Opcode::CMP_LT_U64),
                                                 ins(Opcode::JMP_IF_FALSE, 7),
                                                 ins(Opcode::PUSH_I32, 1),
                                                 ins(Opcode::RET),
                                                 ins(Opcode::LOCAL_ADDR, 0),
                                                 ins(Opcode::LOAD_64),
                                                 ins(Opcode::LOCAL_ADDR, 0),
                                                 ins(Opcode::LOAD_64),
                                                 ins(Opcode::PUSH_I32, 1),
                                                 ins(Opcode::SUB_I64),
                                                 ins(Opcode::CALL, 1),
                                                 ins(Opcode::MUL_I64),
                                                 ins(Opcode::RET) };
    value(
        "recursive 64-bit factorial",
        run({ ins(Opcode::PUSH_I32, 20), ins(Opcode::CALL, 1), ins(Opcode::RET) }, {}, factorial, 1, 8),
        2432902008176640000ULL
    );
    error(
        "callee cannot pop caller values",
        run({ ins(Opcode::PUSH_I32, 9), ins(Opcode::CALL, 1), ins(Opcode::RET) },
            {},
            { ins(Opcode::POP), ins(Opcode::RET) }),
        Error::StackUnderflow
    );
    // A nested call must not consume values below the current frame's
    // operand-stack boundary, even when the total stack has enough values.
    const std::array<Instruction, 3> boundary_entry = { ins(Opcode::PUSH_I32, 42),
                                                        ins(Opcode::CALL, 1),
                                                        ins(Opcode::RET) };
    const std::array<Instruction, 2> boundary_direct = { ins(Opcode::CALL, 2), ins(Opcode::RET) };
    const std::array<Instruction, 3> boundary_indirect = { ins(Opcode::FUNCTION_ADDR, 2),
                                                           ins(Opcode::CALL_INDIRECT),
                                                           ins(Opcode::RET) };
    const std::array<Instruction, 3> boundary_target = { ins(Opcode::LOCAL_ADDR, 0),
                                                         ins(Opcode::LOAD_64),
                                                         ins(Opcode::RET) };
    const auto nested_boundary = [&](std::span<const Instruction> middle) {
        const std::array<Function, 3> functions = {
            { { boundary_entry, 0, 0 }, { middle, 0, 0 }, { boundary_target, 1, 8 } }
        };
        std::array<uint8_t, 256> guest_memory{};
        return execute({ functions, {}, 0 }, guest_memory);
    };
    error(
        "direct nested call cannot consume caller operand",
        nested_boundary(boundary_direct),
        Error::StackUnderflow
    );
    error(
        "indirect nested call cannot consume caller operand",
        nested_boundary(boundary_indirect),
        Error::StackUnderflow
    );
    error(
        "null load",
        run({ ins(Opcode::PUSH_I32, 0), ins(Opcode::LOAD_64), ins(Opcode::RET) }),
        Error::InvalidMemory
    );
    error(
        "out of bounds",
        run({ ins(Opcode::PUSH_I32, 252), ins(Opcode::LOAD_64), ins(Opcode::RET) }),
        Error::InvalidMemory
    );
    error(
        "address overflow",
        run({ ins(Opcode::PUSH_I32, -1), ins(Opcode::LOAD_64), ins(Opcode::RET) }),
        Error::InvalidMemory
    );
    error(
        "divide by zero",
        run({ ins(Opcode::PUSH_I32, 1), ins(Opcode::PUSH_I32, 0), ins(Opcode::DIV_I64), ins(Opcode::RET) }),
        Error::DivisionByZero
    );
    error(
        "signed 64 divide overflow",
        run({ ins(Opcode::PUSH_POOL64, 0),
              ins(Opcode::PUSH_I32, -1),
              ins(Opcode::DIV_I64),
              ins(Opcode::RET) },
            { 0x8000000000000000ULL }),
        Error::DivisionOverflow
    );
    error("invalid constant", run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::RET) }), Error::InvalidConstant);
    error("invalid jump", run({ ins(Opcode::JMP, 10) }), Error::InvalidJump);
    error("invalid function", run({ ins(Opcode::CALL, 1), ins(Opcode::RET) }), Error::InvalidFunction);
    error(
        "null function pointer",
        run({ ins(Opcode::PUSH_I32, 0), ins(Opcode::CALL_INDIRECT), ins(Opcode::RET) }),
        Error::InvalidFunction
    );
    error(
        "large function pointer does not truncate",
        run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::CALL_INDIRECT), ins(Opcode::RET) },
            { 0x100000001ULL }),
        Error::InvalidFunction
    );
    error("invalid opcode", run({ { static_cast<Opcode>(255), 0 } }), Error::InvalidInstruction);
    error(
        "bad frame",
        run({ ins(Opcode::PUSH_I32, 1), ins(Opcode::CALL, 1), ins(Opcode::RET) },
            {},
            { ins(Opcode::RET) },
            1,
            0),
        Error::InvalidProgram
    );
    Limits limit{};
    limit.max_steps = 20;
    error("infinite loop limit", run({ ins(Opcode::JMP, 0) }, {}, {}, 0, 0, 0, limit), Error::StepLimit);
    limit = {};
    limit.max_values = 1;
    error(
        "operand stack limit",
        run({ ins(Opcode::PUSH_I32, 1), ins(Opcode::PUSH_I32, 2), ins(Opcode::RET) }, {}, {}, 0, 0, 0, limit),
        Error::StackOverflow
    );
    limit = {};
    limit.max_frames = 1;
    error(
        "call stack limit",
        run({ ins(Opcode::CALL, 1), ins(Opcode::RET) },
            {},
            { ins(Opcode::PUSH_I32, 0), ins(Opcode::RET) },
            0,
            0,
            0,
            limit),
        Error::StackOverflow
    );

    // Deterministic property checks compare low-width and full-width arithmetic
    // across many bit patterns, without relying on signed-overflow behavior.
    uint64_t seed = 0x4d595df4d0f33173ULL;
    auto random = [&]() {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        return seed;
    };
    bool arithmetic_ok = true;
    for (int i = 0; i < 2048 && arithmetic_ok; ++i) {
        const uint64_t a = random(), b = random();
        const auto calculate = [&](Opcode op) {
            return run(
                { ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_POOL64, 1), ins(op), ins(Opcode::RET) },
                { a, b }
            );
        };
        const uint32_t low = static_cast<uint32_t>(a) + static_cast<uint32_t>(b);
        const uint64_t signed_sum = static_cast<uint64_t>(static_cast<int64_t>(std::bit_cast<int32_t>(low)));
        const Result signed32_result = calculate(Opcode::ADD_I32);
        const Result unsigned32_result = calculate(Opcode::ADD_U32);
        const Result multiply64_result = calculate(Opcode::MUL_I64);
        const Result compare64_result = calculate(Opcode::CMP_LT_U64);
        arithmetic_ok = signed32_result.success() && signed32_result.value == signed_sum &&
                        unsigned32_result.success() && unsigned32_result.value == low &&
                        multiply64_result.success() && multiply64_result.value == a * b &&
                        compare64_result.success() && compare64_result.value == (a < b);
    }
    value("8192 arithmetic property checks", { Error::None, arithmetic_ok ? 1u : 0u }, 1);

    bool bitwise_ok = true;
    for (int i = 0; i < 512 && bitwise_ok; ++i) {
        const uint64_t a = random(), b = random();
        const uint32_t x = static_cast<uint32_t>(a), y = static_cast<uint32_t>(b);
        const uint32_t shift32 = static_cast<uint32_t>(random() % 32);
        const uint32_t shift64 = static_cast<uint32_t>(random() % 64);
        const auto sign_extend = [](uint32_t bits) -> Value {
            return static_cast<Value>(static_cast<int64_t>(std::bit_cast<int32_t>(bits)));
        };
        const std::array<std::pair<Result, Value>, 13> cases = {
            { { binary(Opcode::BIT_AND_I32, a, b), sign_extend(x & y) },
              { binary(Opcode::BIT_OR_U32, a, b), x | y },
              { binary(Opcode::BIT_XOR_64, a, b), a ^ b },
              { unary(Opcode::BIT_NOT_I32, a), sign_extend(~x) },
              { unary(Opcode::BIT_NOT_U32, a), static_cast<uint32_t>(~x) },
              { unary(Opcode::BIT_NOT_64, a), ~a },
              { binary(Opcode::SHL_I32, a, shift32), sign_extend(x << shift32) },
              { binary(Opcode::SHL_U32, a, shift32), static_cast<uint32_t>(x << shift32) },
              { binary(Opcode::SHR_I32, a, shift32),
                static_cast<Value>(static_cast<int64_t>(std::bit_cast<int32_t>(x) >> shift32)) },
              { binary(Opcode::SHR_U32, a, shift32), x >> shift32 },
              { binary(Opcode::SHL_64, a, shift64), a << shift64 },
              { binary(Opcode::SHR_I64, a, shift64),
                static_cast<Value>(std::bit_cast<int64_t>(a) >> shift64) },
              { binary(Opcode::SHR_U64, a, shift64), a >> shift64 } }
        };
        for (const auto& [actual, expected] : cases) {
            if (!actual.success() || actual.value != expected) {
                bitwise_ok = false;
                break;
            }
        }
    }
    value("6656 bitwise and shift property checks", { Error::None, bitwise_ok ? 1u : 0u }, 1);

    bool conversion_ok = true;
    for (int i = 0; i < 2048 && conversion_ok; ++i) {
        const int32_t n = static_cast<int32_t>(random() & 0x1fffff) - 0x100000;
        const uint32_t u = static_cast<uint32_t>(random() & 0x1fffff);
        const Value signed_input = static_cast<Value>(static_cast<int64_t>(n));
        const std::array<std::pair<Opcode, Value>, 8> cases = { { { Opcode::I32_TO_F32, signed_input },
                                                                  { Opcode::U32_TO_F32, u },
                                                                  { Opcode::I64_TO_F32, signed_input },
                                                                  { Opcode::U64_TO_F32, u },
                                                                  { Opcode::I32_TO_F64, signed_input },
                                                                  { Opcode::U32_TO_F64, u },
                                                                  { Opcode::I64_TO_F64, signed_input },
                                                                  { Opcode::U64_TO_F64, u } } };
        const std::array<Opcode, 8> inverse = { { Opcode::F32_TO_I32,
                                                  Opcode::F32_TO_U32,
                                                  Opcode::F32_TO_I64,
                                                  Opcode::F32_TO_U64,
                                                  Opcode::F64_TO_I32,
                                                  Opcode::F64_TO_U32,
                                                  Opcode::F64_TO_I64,
                                                  Opcode::F64_TO_U64 } };
        for (size_t j = 0; j < cases.size(); ++j) {
            const Result forward = convert(cases[j].first, cases[j].second);
            if (!forward.success()) {
                conversion_ok = false;
                break;
            }
            const Result back = convert(inverse[j], forward.value);
            if (!back.success() || back.value != cases[j].second) {
                conversion_ok = false;
                break;
            }
        }
    }
    value(
        "16384 exact conversion round trips (32768 conversions)", { Error::None, conversion_ok ? 1u : 0u }, 1
    );

    // Malformed in-memory programs should fail safely or terminate within the
    // limits. This is a deterministic stress test, not a bytecode verifier.
    bool stress_ok = true;
    for (int n = 0; n < 2048 && stress_ok; ++n) {
        std::vector<Instruction> code = { ins(Opcode::PUSH_POOL64, 0),
                                          ins(Opcode::PUSH_POOL64, 1),
                                          ins(Opcode::PUSH_POOL64, 2) };
        std::vector<Value> constants;
        for (int i = 0; i < 32; ++i) {
            const auto op = static_cast<Opcode>(random() % (static_cast<unsigned>(Opcode::SHR_U64) + 1));
            const int32_t operand = static_cast<int32_t>(random() % 40) - 4;
            code.push_back(ins(op, operand));
            constants.push_back(random());
        }
        Limits bounded{};
        bounded.max_steps = 128;
        bounded.max_values = 32;
        bounded.max_frames = 4;
        const Result result = run(code, constants, {}, 0, 0, 32, bounded);
        stress_ok =
            result.success() || (result.error >= Error::InvalidProgram && result.error <= Error::StepLimit);
    }
    value("2048 bounded malformed programs", { Error::None, stress_ok ? 1u : 0u }, 1);

    // Reserve address space sparsely; only a single page above 4 GiB is made
    // accessible. A platform unable to reserve it reports a skip, not a pass.
    constexpr uint64_t high = 0x100000000ULL;
    size_t length = static_cast<size_t>(high + 65536);
    uint8_t* region = nullptr;
#if defined(_WIN32)
    region = static_cast<uint8_t*>(VirtualAlloc(nullptr, length, MEM_RESERVE, PAGE_NOACCESS));
    if (region && !VirtualAlloc(region + high, 65536, MEM_COMMIT, PAGE_READWRITE)) {
        VirtualFree(region, 0, MEM_RELEASE);
        region = nullptr;
    }
#elif defined(__linux__)
    void* mapping = mmap(nullptr, length, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapping != MAP_FAILED) {
        region = static_cast<uint8_t*>(mapping);
        if (mprotect(region + high, 65536, PROT_READ | PROT_WRITE) != 0) {
            munmap(region, length);
            region = nullptr;
        }
    }
#endif
    if (region) {
        const std::vector<Instruction> code = { ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_POOL64, 1),
                                                ins(Opcode::STORE_64),       ins(Opcode::PUSH_POOL64, 0),
                                                ins(Opcode::LOAD_64),        ins(Opcode::RET) };
        const std::array<Value, 2> constants = { high + 16, 0xfedcba9876543210ULL };
        const std::array<Function, 1> functions = { { { code, 0, 0 } } };
        value(
            "actual memory above 4 GiB",
            execute({ functions, constants, 0 }, { region, length }),
            constants[1]
        );
        const std::array<Instruction, 3> caller = { ins(Opcode::LOCAL_ADDR, 0),
                                                    ins(Opcode::CALL, 1),
                                                    ins(Opcode::RET) };
        const std::array<Instruction, 3> high_callee = { ins(Opcode::LOCAL_ADDR, 0),
                                                         ins(Opcode::LOAD_64),
                                                         ins(Opcode::RET) };
        const std::array<Function, 2> high_functions = { { { caller, 0, 32 }, { high_callee, 1, 8 } } };
        value(
            "64-bit frame pointer passed above 4 GiB",
            execute({ high_functions, {}, 0 }, { region, length }),
            static_cast<Value>(length - 32)
        );
#if defined(_WIN32)
        VirtualFree(region, 0, MEM_RELEASE);
#elif defined(__linux__)
        munmap(region, length);
#endif
    }
    else {
        std::cout << "SKIP: could not reserve sparse address space above 4 GiB\n";
    }
    std::cout << passed << " passed, " << failed << " failed\n";
    return failed ? 1 : 0;
}
