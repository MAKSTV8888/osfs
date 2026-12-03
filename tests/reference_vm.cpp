#include <runtime/vm.h>
#include <shared/opcode.h>

#include <bit>
#include <cstdint>
#include <iostream>
#include <vector>

using shared::vm::Opcode;
using runtime::Instruction;

static Instruction ins(Opcode op, int64_t operand = 0) {
    return Instruction{ static_cast<uint8_t>(op), operand };
}

static int32_t syscall(int32_t id, int32_t* args, uint32_t count, void*, uint8_t*, uint32_t) {
    return id == 7 && count == 2 ? args[0] + args[1] : -1;
}

static runtime::ExecResult execute(
    const std::vector<Instruction>& entry,
    const std::vector<Instruction>& callee = {},
    uint32_t params = 0,
    uint32_t callee_frame = 0,
    uint32_t entry_frame = 0,
    uint32_t memory_size = 1024
) {
    std::vector<uint8_t> memory(memory_size, 0);
    runtime::VMConfig config{};
    config.memory_base = memory.data();
    config.memory_size = static_cast<uint32_t>(memory.size());
    config.heap_start = 4;
    config.syscall_handler = syscall;
    runtime::Function functions[] = {
        { entry.data(), static_cast<uint32_t>(entry.size()), 0, entry_frame },
        { callee.data(), static_cast<uint32_t>(callee.size()), params, callee_frame }
    };
    runtime::Module module{ functions, callee.empty() ? 1u : 2u, 0 };
    return runtime::VM(config).execute(module);
}

int main() {
    int failed = 0;
    auto value = [&](const char* name, runtime::ExecResult result, int expected) {
        if (!result.success || result.exit_code != expected) {
            std::cerr << name << ": got result=" << result.exit_code << " error=" << result.error_code
                      << "\n";
            ++failed;
        }
    };
    auto error = [&](const char* name, runtime::ExecResult result, runtime::ErrorCode expected) {
        if (result.success || result.error_code != static_cast<int>(expected)) {
            std::cerr << name << ": got success=" << result.success << " error=" << result.error_code << "\n";
            ++failed;
        }
    };

    value(
        "32-bit bitwise and",
        execute(
            { ins(Opcode::PUSH_CONST, 0xf0),
              ins(Opcode::PUSH_CONST, 0x3c),
              ins(Opcode::BIT_AND_32),
              ins(Opcode::RET) }
        ),
        0x30
    );
    value(
        "signed 32-bit right shift",
        execute(
            { ins(Opcode::PUSH_CONST, -8),
              ins(Opcode::PUSH_CONST, 2),
              ins(Opcode::SHR_I32),
              ins(Opcode::RET) }
        ),
        -2
    );
    value(
        "unsigned 32-bit right shift",
        execute(
            { ins(Opcode::PUSH_CONST, INT32_MIN),
              ins(Opcode::PUSH_CONST, 31),
              ins(Opcode::SHR_U32),
              ins(Opcode::RET) }
        ),
        1
    );
    error(
        "invalid negative shift",
        execute({ ins(Opcode::PUSH_CONST, 1), ins(Opcode::PUSH_CONST, -1), ins(Opcode::SHL_64) }),
        runtime::ErrorCode::InvalidBytecode
    );
    error(
        "bitwise binary underflow",
        execute({ ins(Opcode::PUSH_CONST, 1), ins(Opcode::BIT_XOR_64) }),
        runtime::ErrorCode::StackUnderflow
    );
    error(
        "bitwise unary underflow", execute({ ins(Opcode::BIT_NOT_32) }), runtime::ErrorCode::StackUnderflow
    );
    auto wide = execute({ ins(Opcode::PUSH_CONST, INT64_C(0x123456789abcdef0)), ins(Opcode::RET) });
    if (!wide.success || wide.return_value != INT64_C(0x123456789abcdef0)) {
        std::cerr << "wide immediate failed\n";
        ++failed;
    }
    error(
        "wide function index",
        execute({ ins(Opcode::CALL, INT64_C(4294967296)) }),
        runtime::ErrorCode::InvalidFunction
    );
    error(
        "wide global index",
        execute({ ins(Opcode::LOAD_GLOBAL, INT64_C(4294967296)) }),
        runtime::ErrorCode::InvalidLocalIndex
    );
    value(
        "addressable global slot aliases memory",
        execute(
            { ins(Opcode::PUSH_CONST, -1),
              ins(Opcode::STORE_GLOBAL, 2),
              ins(Opcode::LOAD_GLOBAL_ADDR, 2),
              ins(Opcode::PUSH_CONST, 42),
              ins(Opcode::STORE_8),
              ins(Opcode::LOAD_GLOBAL_ADDR, 2),
              ins(Opcode::LOAD_U8),
              ins(Opcode::RET) },
            {},
            0,
            0,
            0,
            4096
        ),
        42
    );
    error(
        "invalid global address index",
        execute({ ins(Opcode::LOAD_GLOBAL_ADDR, -1) }, {}, 0, 0, 0, 4096),
        runtime::ErrorCode::InvalidLocalIndex
    );
    {
        std::vector<uint8_t> memory(4097, 0xaa);
        runtime::VMConfig config{};
        config.memory_base = memory.data() + 1;
        config.memory_size = 4096;
        const std::vector<Instruction> code = { ins(Opcode::PUSH_CONST, 42),
                                                ins(Opcode::STORE_GLOBAL, 1),
                                                ins(Opcode::LOAD_GLOBAL_ADDR, 1),
                                                ins(Opcode::LOAD_64),
                                                ins(Opcode::RET) };
        runtime::Function fn{ code.data(), static_cast<uint32_t>(code.size()), 0, 0 };
        runtime::Module module{ &fn, 1, 0 };
        value("unaligned host base for global slots", runtime::VM(config).execute(module), 42);
    }
    error(
        "global region does not fit",
        execute({ ins(Opcode::LOAD_GLOBAL_ADDR, 0) }, {}, 0, 0, 0, 1024),
        runtime::ErrorCode::StackOverflow
    );
    error(
        "wide jump", execute({ ins(Opcode::JMP, INT64_C(4294967296)) }), runtime::ErrorCode::InvalidBytecode
    );
    value(
        "arithmetic and wrap",
        execute(
            { ins(Opcode::PUSH_CONST, INT32_MAX),
              ins(Opcode::PUSH_CONST, 1),
              ins(Opcode::ADD),
              ins(Opcode::HALT) }
        ),
        INT32_MIN
    );
    value(
        "signed and unsigned comparison",
        execute(
            { ins(Opcode::PUSH_CONST, -1),
              ins(Opcode::PUSH_CONST, 1),
              ins(Opcode::UCMP_GT),
              ins(Opcode::HALT) }
        ),
        1
    );
    value(
        "unsigned division",
        execute(
            { ins(Opcode::PUSH_CONST, -2), ins(Opcode::PUSH_CONST, 2), ins(Opcode::UDIV), ins(Opcode::HALT) }
        ),
        INT32_MAX
    );
    value(
        "conditional jump",
        execute(
            { ins(Opcode::PUSH_CONST, 0),
              ins(Opcode::JMP_IF_FALSE, 4),
              ins(Opcode::PUSH_CONST, 10),
              ins(Opcode::RET),
              ins(Opcode::PUSH_CONST, 42),
              ins(Opcode::RET) }
        ),
        42
    );
    value(
        "direct call and parameters",
        execute(
            { ins(Opcode::PUSH_CONST, 19),
              ins(Opcode::PUSH_CONST, 23),
              ins(Opcode::CALL, 1),
              ins(Opcode::RET) },
            { ins(Opcode::LOAD_LOCAL_32, 0),
              ins(Opcode::LOAD_LOCAL_32, 8),
              ins(Opcode::ADD),
              ins(Opcode::RET) },
            2,
            16
        ),
        42
    );
    value(
        "indirect call",
        execute(
            { ins(Opcode::PUSH_CONST, 2), ins(Opcode::CALL_INDIRECT), ins(Opcode::RET) },
            { ins(Opcode::PUSH_CONST, 42), ins(Opcode::RET) }
        ),
        42
    );
    value(
        "local fast path",
        execute(
            { ins(Opcode::PUSH_CONST, 41),
              ins(Opcode::STORE_LOCAL_32, 0),
              ins(Opcode::INC_LOCAL, 0),
              ins(Opcode::RET) },
            {},
            0,
            0,
            4
        ),
        42
    );
    value(
        "memory sign extension",
        execute(
            { ins(Opcode::PUSH_CONST, 4),
              ins(Opcode::PUSH_CONST, 255),
              ins(Opcode::STORE_8),
              ins(Opcode::PUSH_CONST, 4),
              ins(Opcode::LOAD_I8),
              ins(Opcode::RET) }
        ),
        -1
    );
    value("allocation", execute({ ins(Opcode::PUSH_CONST, 3), ins(Opcode::ALLOCA), ins(Opcode::RET) }), 4);
    value(
        "syscall",
        execute(
            { ins(Opcode::PUSH_CONST, 19),
              ins(Opcode::PUSH_CONST, 23),
              ins(Opcode::PUSH_CONST, 2),
              ins(Opcode::SYSCALL, 7),
              ins(Opcode::RET) }
        ),
        42
    );
    value(
        "float conversion",
        execute({ ins(Opcode::PUSH_CONST, 42), ins(Opcode::I2F), ins(Opcode::F2I), ins(Opcode::RET) }),
        42
    );
    const int32_t nan = std::bit_cast<int32_t>(0x7fc00000u);
    value(
        "unordered float comparison",
        execute(
            { ins(Opcode::PUSH_CONST, nan),
              ins(Opcode::PUSH_CONST, 0),
              ins(Opcode::FCMP_LT),
              ins(Opcode::RET) }
        ),
        0
    );
    error(
        "null indirect function",
        execute({ ins(Opcode::PUSH_CONST, 0), ins(Opcode::CALL_INDIRECT) }),
        runtime::ErrorCode::InvalidFunction
    );
    error(
        "wide indirect function",
        execute({ ins(Opcode::PUSH_CONST, INT64_C(4294967296)), ins(Opcode::CALL_INDIRECT) }),
        runtime::ErrorCode::InvalidFunction
    );
    error("underflow", execute({ ins(Opcode::POP) }), runtime::ErrorCode::StackUnderflow);
    error(
        "division by zero",
        execute({ ins(Opcode::PUSH_CONST, 1), ins(Opcode::PUSH_CONST, 0), ins(Opcode::DIV) }),
        runtime::ErrorCode::DivisionByZero
    );
    error("invalid function", execute({ ins(Opcode::CALL, 4) }), runtime::ErrorCode::InvalidFunction);
    error(
        "out of bounds memory",
        execute({ ins(Opcode::PUSH_CONST, 1023), ins(Opcode::LOAD_32) }),
        runtime::ErrorCode::InvalidLocalIndex
    );
    error("invalid opcode", execute({ Instruction{ 255, 0 } }), runtime::ErrorCode::InvalidOpcode);
    error("invalid jump", execute({ ins(Opcode::JMP, -1) }), runtime::ErrorCode::InvalidBytecode);
    if (!failed) {
        std::cout << "18 reference VM checks passed\n";
    }
    return failed ? 1 : 0;
}
