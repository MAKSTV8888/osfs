#include <runtime/vm64.h>

#include <array>
#include <bit>
#include <cstdint>
#include <iostream>
#include <limits>
#include <vector>

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#elif defined(__linux__)
#include <sys/mman.h>
#include <unistd.h>
#endif

using namespace runtime::vm64;

static Instruction ins(Opcode opcode, int32_t operand = 0) { return { opcode, operand }; }

static Result run(const std::vector<Instruction>& entry,
                  const std::vector<Value>& constants = {},
                  const std::vector<Instruction>& callee = {},
                  uint32_t params = 0, uint64_t callee_frame = 0,
                  uint64_t entry_frame = 0, Limits limits = {}) {
    std::vector<uint8_t> memory(256, 0);
    const std::array<Function, 2> functions = {{
        { entry, 0, entry_frame }, { callee, params, callee_frame }
    }};
    Program program{ std::span(functions).first(callee.empty() ? 1 : 2), constants, 0 };
    return execute(program, memory, limits);
}

int main() {
    int passed = 0, failed = 0;
    auto value = [&](const char* name, Result result, Value expected) {
        if (result.success() && result.value == expected) ++passed;
        else { std::cerr << "FAIL " << name << ": error=" << static_cast<int>(result.error)
                         << " value=" << result.value << " expected=" << expected << "\n"; ++failed; }
    };
    auto error = [&](const char* name, Result result, Error expected) {
        if (result.error == expected) ++passed;
        else { std::cerr << "FAIL " << name << ": error=" << static_cast<int>(result.error)
                         << " expected=" << static_cast<int>(expected) << "\n"; ++failed; }
    };

    value("signed 32 immediate", run({ ins(Opcode::PUSH_I32, -1), ins(Opcode::RET) }), UINT64_MAX);
    value("unsigned 32 immediate", run({ ins(Opcode::PUSH_U32, -1), ins(Opcode::RET) }), UINT32_MAX);
    value("64-bit constant", run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::RET) }, { 0xfedcba9876543210ULL }), 0xfedcba9876543210ULL);
    value("64-bit add", run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_I32, 3), ins(Opcode::ADD_I64), ins(Opcode::RET) }, { 0x100000000ULL }), 0x100000003ULL);
    value("64-bit subtraction", run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_I32, 3), ins(Opcode::SUB_I64), ins(Opcode::RET) }, { 0x100000000ULL }), 0xfffffffdULL);
    value("64-bit multiply", run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_I32, 3), ins(Opcode::MUL_I64), ins(Opcode::RET) }, { 0x100000000ULL }), 0x300000000ULL);
    value("signed 64 division", run({ ins(Opcode::PUSH_I32, -9), ins(Opcode::PUSH_I32, 2), ins(Opcode::DIV_I64), ins(Opcode::RET) }), static_cast<Value>(-4));
    value("signed 64 modulo", run({ ins(Opcode::PUSH_I32, -9), ins(Opcode::PUSH_I32, 2), ins(Opcode::MOD_I64), ins(Opcode::RET) }), UINT64_MAX);
    value("unsigned 64 division", run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_I32, 2), ins(Opcode::DIV_U64), ins(Opcode::RET) }, { UINT64_MAX }), 0x7fffffffffffffffULL);
    value("unsigned 64 modulo", run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_I32, 2), ins(Opcode::MOD_U64), ins(Opcode::RET) }, { UINT64_MAX }), 1);
    value("signed 32 wrap", run({ ins(Opcode::PUSH_I32, INT32_MAX), ins(Opcode::PUSH_I32, 1), ins(Opcode::ADD_I32), ins(Opcode::RET) }), static_cast<Value>(static_cast<int64_t>(INT32_MIN)));
    value("unsigned 32 wrap", run({ ins(Opcode::PUSH_U32, -1), ins(Opcode::PUSH_I32, 1), ins(Opcode::ADD_U32), ins(Opcode::RET) }), 0);
    value("signed 32 subtract", run({ ins(Opcode::PUSH_I32, -3), ins(Opcode::PUSH_I32, 4), ins(Opcode::SUB_I32), ins(Opcode::RET) }), static_cast<Value>(-7));
    value("unsigned 32 multiply", run({ ins(Opcode::PUSH_U32, -1), ins(Opcode::PUSH_I32, 2), ins(Opcode::MUL_U32), ins(Opcode::RET) }), 0xfffffffeULL);
    value("unsigned 32 divide", run({ ins(Opcode::PUSH_U32, -1), ins(Opcode::PUSH_I32, 2), ins(Opcode::DIV_U32), ins(Opcode::RET) }), INT32_MAX);
    value("signed 64 compare", run({ ins(Opcode::PUSH_I32, -1), ins(Opcode::PUSH_I32, 1), ins(Opcode::CMP_LT_I64), ins(Opcode::RET) }), 1);
    value("unsigned 64 compare", run({ ins(Opcode::PUSH_I32, -1), ins(Opcode::PUSH_I32, 1), ins(Opcode::CMP_LT_U64), ins(Opcode::RET) }), 0);
    value("conditional branch", run({ ins(Opcode::PUSH_I32, 0), ins(Opcode::JMP_IF_FALSE, 4), ins(Opcode::PUSH_I32, 0), ins(Opcode::RET), ins(Opcode::PUSH_I32, 42), ins(Opcode::RET) }), 42);
    value("stack dup and swap", run({ ins(Opcode::PUSH_I32, 1), ins(Opcode::PUSH_I32, 2), ins(Opcode::SWAP), ins(Opcode::DUP), ins(Opcode::ADD_I64), ins(Opcode::ADD_I64), ins(Opcode::RET) }), 4);
    value("float64 add", run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_POOL64, 1), ins(Opcode::ADD_F64), ins(Opcode::RET) }, { std::bit_cast<Value>(1.5), std::bit_cast<Value>(2.25) }), std::bit_cast<Value>(3.75));
    value("NaN comparison", run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_POOL64, 1), ins(Opcode::CMP_LT_F64), ins(Opcode::RET) }, { 0x7ff8000000000000ULL, std::bit_cast<Value>(1.0) }), 0);
    value("64-bit load/store", run({ ins(Opcode::PUSH_I32, 16), ins(Opcode::PUSH_POOL64, 0), ins(Opcode::STORE_64), ins(Opcode::PUSH_I32, 16), ins(Opcode::LOAD_64), ins(Opcode::RET) }, { 0xfedcba9876543210ULL }), 0xfedcba9876543210ULL);
    value("32-bit signed load", run({ ins(Opcode::PUSH_I32, 16), ins(Opcode::PUSH_U32, -1), ins(Opcode::STORE_32), ins(Opcode::PUSH_I32, 16), ins(Opcode::LOAD_I32), ins(Opcode::RET) }), UINT64_MAX);
    value("32-bit unsigned load", run({ ins(Opcode::PUSH_I32, 16), ins(Opcode::PUSH_U32, -1), ins(Opcode::STORE_32), ins(Opcode::PUSH_I32, 16), ins(Opcode::LOAD_U32), ins(Opcode::RET) }), UINT32_MAX);
    value("signed 8-bit load", run({ ins(Opcode::PUSH_I32, 16), ins(Opcode::PUSH_I32, 255), ins(Opcode::STORE_8), ins(Opcode::PUSH_I32, 16), ins(Opcode::LOAD_I8), ins(Opcode::RET) }), UINT64_MAX);
    value("signed 16-bit load", run({ ins(Opcode::PUSH_I32, 16), ins(Opcode::PUSH_I32, 65535), ins(Opcode::STORE_16), ins(Opcode::PUSH_I32, 16), ins(Opcode::LOAD_I16), ins(Opcode::RET) }), UINT64_MAX);
    const std::vector<Instruction> callee = { ins(Opcode::LOCAL_ADDR, 0), ins(Opcode::LOAD_64), ins(Opcode::LOCAL_ADDR, 8), ins(Opcode::LOAD_64), ins(Opcode::ADD_I64), ins(Opcode::RET) };
    value("call with 64-bit arguments", run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_I32, 42), ins(Opcode::CALL, 1), ins(Opcode::RET) }, { 0x100000000ULL }, callee, 2, 16), 0x10000002aULL);
    value("indirect 64-bit call", run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_I32, 42), ins(Opcode::FUNCTION_ADDR, 1), ins(Opcode::CALL_INDIRECT), ins(Opcode::RET) }, { 0x100000000ULL }, callee, 2, 16), 0x10000002aULL);
    value("caller operand preserved", run({ ins(Opcode::PUSH_I32, 100), ins(Opcode::PUSH_I32, 1), ins(Opcode::CALL, 1), ins(Opcode::ADD_I64), ins(Opcode::RET) }, {}, { ins(Opcode::LOCAL_ADDR, 0), ins(Opcode::LOAD_64), ins(Opcode::RET) }, 1, 8), 101);
    const std::vector<Instruction> narrow_callee = {
        ins(Opcode::LOCAL_ADDR, 0), ins(Opcode::LOAD_I8),
        ins(Opcode::LOCAL_ADDR, 8), ins(Opcode::LOAD_I16), ins(Opcode::ADD_I32),
        ins(Opcode::LOCAL_ADDR, 16), ins(Opcode::LOAD_I32), ins(Opcode::ADD_I32), ins(Opcode::RET)
    };
    value("narrow parameters in 64-bit slots", run({ ins(Opcode::PUSH_I32, -1), ins(Opcode::PUSH_I32, -2),
        ins(Opcode::PUSH_I32, 45), ins(Opcode::CALL, 1), ins(Opcode::RET) }, {}, narrow_callee, 3, 24), 42);
    const std::vector<Instruction> factorial = {
        ins(Opcode::LOCAL_ADDR, 0), ins(Opcode::LOAD_64), ins(Opcode::PUSH_I32, 2),
        ins(Opcode::CMP_LT_U64), ins(Opcode::JMP_IF_FALSE, 7),
        ins(Opcode::PUSH_I32, 1), ins(Opcode::RET),
        ins(Opcode::LOCAL_ADDR, 0), ins(Opcode::LOAD_64),
        ins(Opcode::LOCAL_ADDR, 0), ins(Opcode::LOAD_64), ins(Opcode::PUSH_I32, 1),
        ins(Opcode::SUB_I64), ins(Opcode::CALL, 1), ins(Opcode::MUL_I64), ins(Opcode::RET)
    };
    value("recursive 64-bit factorial", run({ ins(Opcode::PUSH_I32, 20), ins(Opcode::CALL, 1),
        ins(Opcode::RET) }, {}, factorial, 1, 8), 2432902008176640000ULL);
    error("callee cannot pop caller values", run({ ins(Opcode::PUSH_I32, 9), ins(Opcode::CALL, 1), ins(Opcode::RET) }, {}, { ins(Opcode::POP), ins(Opcode::RET) }), Error::StackUnderflow);
    error("null load", run({ ins(Opcode::PUSH_I32, 0), ins(Opcode::LOAD_64), ins(Opcode::RET) }), Error::InvalidMemory);
    error("out of bounds", run({ ins(Opcode::PUSH_I32, 252), ins(Opcode::LOAD_64), ins(Opcode::RET) }), Error::InvalidMemory);
    error("address overflow", run({ ins(Opcode::PUSH_I32, -1), ins(Opcode::LOAD_64), ins(Opcode::RET) }), Error::InvalidMemory);
    error("divide by zero", run({ ins(Opcode::PUSH_I32, 1), ins(Opcode::PUSH_I32, 0), ins(Opcode::DIV_I64), ins(Opcode::RET) }), Error::DivisionByZero);
    error("signed 64 divide overflow", run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_I32, -1), ins(Opcode::DIV_I64), ins(Opcode::RET) }, { 0x8000000000000000ULL }), Error::DivisionOverflow);
    error("invalid constant", run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::RET) }), Error::InvalidConstant);
    error("invalid jump", run({ ins(Opcode::JMP, 10) }), Error::InvalidJump);
    error("invalid function", run({ ins(Opcode::CALL, 1), ins(Opcode::RET) }), Error::InvalidFunction);
    error("null function pointer", run({ ins(Opcode::PUSH_I32, 0), ins(Opcode::CALL_INDIRECT), ins(Opcode::RET) }), Error::InvalidFunction);
    error("large function pointer does not truncate", run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::CALL_INDIRECT), ins(Opcode::RET) }, { 0x100000001ULL }), Error::InvalidFunction);
    error("invalid opcode", run({ { static_cast<Opcode>(255), 0 } }), Error::InvalidInstruction);
    error("bad frame", run({ ins(Opcode::PUSH_I32, 1), ins(Opcode::CALL, 1), ins(Opcode::RET) }, {}, { ins(Opcode::RET) }, 1, 0), Error::InvalidProgram);
    Limits limit{}; limit.max_steps = 20;
    error("infinite loop limit", run({ ins(Opcode::JMP, 0) }, {}, {}, 0, 0, 0, limit), Error::StepLimit);
    limit = {}; limit.max_values = 1;
    error("operand stack limit", run({ ins(Opcode::PUSH_I32, 1), ins(Opcode::PUSH_I32, 2), ins(Opcode::RET) }, {}, {}, 0, 0, 0, limit), Error::StackOverflow);
    limit = {}; limit.max_frames = 1;
    error("call stack limit", run({ ins(Opcode::CALL, 1), ins(Opcode::RET) }, {}, { ins(Opcode::PUSH_I32, 0), ins(Opcode::RET) }, 0, 0, 0, limit), Error::StackOverflow);

    // Deterministic property checks compare low-width and full-width arithmetic
    // across many bit patterns, without relying on signed-overflow behavior.
    uint64_t seed = 0x4d595df4d0f33173ULL;
    auto random = [&]() {
        seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17;
        return seed;
    };
    bool arithmetic_ok = true;
    for (int i = 0; i < 2048 && arithmetic_ok; ++i) {
        const uint64_t a = random(), b = random();
        const auto calculate = [&](Opcode op) {
            return run({ ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_POOL64, 1),
                ins(op), ins(Opcode::RET) }, { a, b });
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

    // Reserve address space sparsely; only a single page above 4 GiB is made
    // accessible. A platform unable to reserve it reports a skip, not a pass.
    constexpr uint64_t high = 0x100000000ULL;
    size_t length = static_cast<size_t>(high + 65536);
    uint8_t* region = nullptr;
#if defined(_WIN32)
    region = static_cast<uint8_t*>(VirtualAlloc(nullptr, length, MEM_RESERVE, PAGE_NOACCESS));
    if (region && !VirtualAlloc(region + high, 65536, MEM_COMMIT, PAGE_READWRITE)) { VirtualFree(region, 0, MEM_RELEASE); region = nullptr; }
#elif defined(__linux__)
    void* mapping = mmap(nullptr, length, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapping != MAP_FAILED) {
        region = static_cast<uint8_t*>(mapping);
        if (mprotect(region + high, 65536, PROT_READ | PROT_WRITE) != 0) { munmap(region, length); region = nullptr; }
    }
#endif
    if (region) {
        const std::vector<Instruction> code = { ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_POOL64, 1), ins(Opcode::STORE_64), ins(Opcode::PUSH_POOL64, 0), ins(Opcode::LOAD_64), ins(Opcode::RET) };
        const std::array<Value, 2> constants = { high + 16, 0xfedcba9876543210ULL };
        const std::array<Function, 1> functions = {{ { code, 0, 0 } }};
        value("actual memory above 4 GiB", execute({ functions, constants, 0 }, { region, length }), constants[1]);
#if defined(_WIN32)
        VirtualFree(region, 0, MEM_RELEASE);
#elif defined(__linux__)
        munmap(region, length);
#endif
    } else {
        std::cout << "SKIP: could not reserve sparse address space above 4 GiB\n";
    }
    std::cout << passed << " passed, " << failed << " failed\n";
    return failed ? 1 : 0;
}
