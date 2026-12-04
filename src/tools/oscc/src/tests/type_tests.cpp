#include <cstring>
#include <oscc/codegen/object_writer.h>
#include <oscc/codegen/app_writer.h>
#include <oscc/linker/linker.h>
#include <shared/app_format.h>
#include "test_helpers.h"

#include <bit>
#include <cstdint>
#include <limits>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <sys/mman.h>
#endif

using namespace test;

int run_type_tests() {
    std::cout << "\n=== Type Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // These instructions are not emitted by C+ yet. Exercise the actual
    // runtime image through both the reference and Windows MASM paths.
    {
        using shared::vm::Opcode;
        const auto ins = [](Opcode op, int64_t arg = 0) {
            return oscc::vm::make_instruction(op, arg);
        };
        const auto run = [](std::vector<oscc::vm::Instruction> code,
                            std::vector<oscc::vm::Instruction> callee = {},
                            uint32_t params = 0) {
            oscc::vm::BytecodeModule module{};
            module.functions.push_back({ "main", std::move(code), 0, 0 });
            if (!callee.empty()) {
                module.functions.push_back({ "callee", std::move(callee), params, params * 8 });
            }
            oscc::codegen::ImageWriter writer;
            return run_image(writer.write_runtime_image(module, {}));
        };
        check(
            "VM 64-bit addition crosses 32-bit boundary",
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::SWAP),
                  ins(Opcode::CMP_LT_I64),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM 64-bit subtraction preserves negative high bits",
            run({ ins(Opcode::PUSH_CONST, 0),
                  ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::SUB_I64),
                  ins(Opcode::PUSH_CONST, -2147483647),
                  ins(Opcode::CMP_LT_I64),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM 64-bit multiplication preserves high bits",
            run({ ins(Opcode::PUSH_CONST, 100000),
                  ins(Opcode::PUSH_CONST, 100000),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::SWAP),
                  ins(Opcode::CMP_LT_I64),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM 64-bit multiplication wraps at 64 bits",
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::DUP),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::PUSH_CONST, 0),
                  ins(Opcode::CMP_LT_I64),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM 64-bit value survives duplicate and swap",
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::DUP),
                  ins(Opcode::POP),
                  ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::SWAP),
                  ins(Opcode::CMP_LT_I64),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM 64-bit memory store and load",
            run({ ins(Opcode::PUSH_CONST, 9),
                  ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::STORE_64),
                  ins(Opcode::PUSH_CONST, 9),
                  ins(Opcode::LOAD_64),
                  ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::SWAP),
                  ins(Opcode::CMP_LT_I64),
                  ins(Opcode::RET) }) == 1
        );
        const auto high_address =
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::LOAD_64),
                  ins(Opcode::RET) });
        check(
            "VM 64-bit memory rejects address above 4 GiB without narrowing",
            high_address.status == RunStatus::VmError &&
                high_address.error_code == static_cast<int32_t>(runtime::ErrorCode::InvalidLocalIndex)
        );
        const auto end_address =
            run({ ins(Opcode::PUSH_CONST, 65529), ins(Opcode::LOAD_64), ins(Opcode::RET) });
        check(
            "VM 64-bit memory rejects partially out-of-bounds access",
            end_address.status == RunStatus::VmError &&
                end_address.error_code == static_cast<int32_t>(runtime::ErrorCode::InvalidLocalIndex)
        );
        check(
            "VM 64-bit value survives global store and load",
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::STORE_GLOBAL, 0),
                  ins(Opcode::LOAD_GLOBAL, 0),
                  ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::SWAP),
                  ins(Opcode::CMP_LT_I64),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM 64-bit global values use separate slots",
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::STORE_GLOBAL, 0),
                  ins(Opcode::PUSH_CONST, 7),
                  ins(Opcode::STORE_GLOBAL, 1),
                  ins(Opcode::LOAD_GLOBAL, 0),
                  ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::SWAP),
                  ins(Opcode::CMP_LT_I64),
                  ins(Opcode::LOAD_GLOBAL, 1),
                  ins(Opcode::ADD),
                  ins(Opcode::RET) }) == 8
        );
        check(
            "VM 64-bit value survives function return",
            run({ ins(Opcode::CALL, 1),
                  ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::SWAP),
                  ins(Opcode::CMP_LT_I64),
                  ins(Opcode::RET) },
                { ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM 64-bit call preserves two full-width arguments",
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::DUP),
                  ins(Opcode::CALL, 1),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::DIV_I64),
                  ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::SWAP),
                  ins(Opcode::CMP_LT_I64),
                  ins(Opcode::RET) },
                { ins(Opcode::LOAD_LOCAL_ADDR, 0),
                  ins(Opcode::LOAD_64),
                  ins(Opcode::LOAD_LOCAL_ADDR, 8),
                  ins(Opcode::LOAD_64),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::RET) },
                2) == 1
        );
        check(
            "VM 64-bit division and modulo",
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::PUSH_CONST, 7),
                  ins(Opcode::DIV_I64),
                  ins(Opcode::PUSH_CONST, 10),
                  ins(Opcode::MOD_I64),
                  ins(Opcode::RET) }) == 8
        );
        check(
            "VM unsigned 64-bit division",
            run({ ins(Opcode::PUSH_CONST, -2),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::UDIV_I64),
                  ins(Opcode::PUSH_CONST, 0),
                  ins(Opcode::CMP_GT_I64),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM unsigned 64-bit remainder",
            run({ ins(Opcode::PUSH_CONST, -1),
                  ins(Opcode::PUSH_CONST, 10),
                  ins(Opcode::UMOD_I64),
                  ins(Opcode::RET) }) == 5
        );
        check(
            "VM 64-bit negation",
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::NEG_I64),
                  ins(Opcode::PUSH_CONST, -2147483647),
                  ins(Opcode::CMP_LT_I64),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM zero extends unsigned 32-bit values",
            run({ ins(Opcode::PUSH_CONST, -1),
                  ins(Opcode::U32_TO_I64),
                  ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::CMP_GT_I64),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM sign extends signed 32-bit values",
            run({ ins(Opcode::PUSH_CONST, -1),
                  ins(Opcode::U32_TO_I64),
                  ins(Opcode::I32_TO_I64),
                  ins(Opcode::PUSH_CONST, 0),
                  ins(Opcode::CMP_LT_I64),
                  ins(Opcode::RET) }) == 1
        );
        struct Compare {
            Opcode op;
            int expected;
        };
        const Compare comparisons[] = { { Opcode::CMP_EQ_I64, 0 },  { Opcode::CMP_NE_I64, 1 },
                                        { Opcode::CMP_LT_I64, 1 },  { Opcode::CMP_GT_I64, 0 },
                                        { Opcode::CMP_LE_I64, 1 },  { Opcode::CMP_GE_I64, 0 },
                                        { Opcode::UCMP_LT_I64, 0 }, { Opcode::UCMP_GT_I64, 1 },
                                        { Opcode::UCMP_LE_I64, 0 }, { Opcode::UCMP_GE_I64, 1 } };
        for (const auto& c : comparisons) {
            check(
                oscc::vm::opcode_to_string(c.op),
                run(
                    { ins(Opcode::PUSH_CONST, -1), ins(Opcode::PUSH_CONST, 1), ins(c.op), ins(Opcode::RET) }
                ) == c.expected
            );
        }
        check(
            "VM 64-bit branch uses high bits",
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::JMP_IF_TRUE, 8),
                  ins(Opcode::PUSH_CONST, 0),
                  ins(Opcode::RET),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM 64-bit allocation alignment",
            run({ ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ALLOCA_64),
                  ins(Opcode::PUSH_CONST, 8),
                  ins(Opcode::CMP_EQ_I64),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM 64-bit double arithmetic and conversions",
            run({ ins(Opcode::PUSH_CONST, 21),
                  ins(Opcode::I64_TO_F64),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::I64_TO_F64),
                  ins(Opcode::F64_MUL),
                  ins(Opcode::F64_TO_F32),
                  ins(Opcode::F32_TO_F64),
                  ins(Opcode::F64_TO_I64),
                  ins(Opcode::RET) }) == 42
        );
        check(
            "VM unsigned 64-bit and double conversion across sign bit",
            run({ ins(Opcode::PUSH_CONST, INT32_MIN),
                  ins(Opcode::U32_TO_I64),
                  ins(Opcode::DUP),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::DUP),
                  ins(Opcode::U64_TO_F64),
                  ins(Opcode::F64_TO_U64),
                  ins(Opcode::CMP_EQ_I64),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM unsigned 64-bit and float conversion across sign bit",
            run({ ins(Opcode::PUSH_CONST, INT32_MIN),
                  ins(Opcode::U32_TO_I64),
                  ins(Opcode::DUP),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::DUP),
                  ins(Opcode::U64_TO_F32),
                  ins(Opcode::F32_TO_U64),
                  ins(Opcode::CMP_EQ_I64),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM signed 64-bit division rounds toward zero",
            run({ ins(Opcode::PUSH_CONST, -17),
                  ins(Opcode::PUSH_CONST, 5),
                  ins(Opcode::DIV_I64),
                  ins(Opcode::RET) }) == -3
        );
        check(
            "VM signed 64-bit remainder keeps dividend sign",
            run({ ins(Opcode::PUSH_CONST, -17),
                  ins(Opcode::PUSH_CONST, 5),
                  ins(Opcode::MOD_I64),
                  ins(Opcode::RET) }) == -2
        );
        check(
            "VM 64-bit equality compares high bits",
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::PUSH_CONST, 0),
                  ins(Opcode::CMP_NE_I64),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM signed 64-bit and float conversion",
            run({ ins(Opcode::PUSH_CONST, 42),
                  ins(Opcode::I64_TO_F32),
                  ins(Opcode::F32_TO_I64),
                  ins(Opcode::RET) }) == 42
        );
        check(
            "VM double addition subtraction and division",
            run({ ins(Opcode::PUSH_CONST, 80),
                  ins(Opcode::I64_TO_F64),
                  ins(Opcode::PUSH_CONST, 8),
                  ins(Opcode::I64_TO_F64),
                  ins(Opcode::F64_ADD),
                  ins(Opcode::PUSH_CONST, 4),
                  ins(Opcode::I64_TO_F64),
                  ins(Opcode::F64_SUB),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::I64_TO_F64),
                  ins(Opcode::F64_DIV),
                  ins(Opcode::F64_TO_I64),
                  ins(Opcode::RET) }) == 42
        );
        const Compare double_comparisons[] = { { Opcode::F64_CMP_EQ, 0 }, { Opcode::F64_CMP_NE, 1 },
                                               { Opcode::F64_CMP_LT, 1 }, { Opcode::F64_CMP_GT, 0 },
                                               { Opcode::F64_CMP_LE, 1 }, { Opcode::F64_CMP_GE, 0 } };
        for (const auto& c : double_comparisons) {
            check(
                oscc::vm::opcode_to_string(c.op),
                run({ ins(Opcode::PUSH_CONST, -1),
                      ins(Opcode::I64_TO_F64),
                      ins(Opcode::PUSH_CONST, 1),
                      ins(Opcode::I64_TO_F64),
                      ins(c.op),
                      ins(Opcode::RET) }) == c.expected
            );
        }
        check(
            "VM double ordered comparison",
            run({ ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::I64_TO_F64),
                  ins(Opcode::F64_NEG),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::I64_TO_F64),
                  ins(Opcode::F64_CMP_LT),
                  ins(Opcode::RET) }) == 1
        );
        check(
            "VM double NaN comparison",
            run({ ins(Opcode::PUSH_CONST, 0),
                  ins(Opcode::I64_TO_F64),
                  ins(Opcode::DUP),
                  ins(Opcode::F64_DIV),
                  ins(Opcode::PUSH_CONST, 0),
                  ins(Opcode::I64_TO_F64),
                  ins(Opcode::F64_CMP_LT),
                  ins(Opcode::RET) }) == 0
        );
        const Compare nan_comparisons[] = { { Opcode::F64_CMP_EQ, 0 }, { Opcode::F64_CMP_NE, 1 },
                                            { Opcode::F64_CMP_LT, 0 }, { Opcode::F64_CMP_GT, 0 },
                                            { Opcode::F64_CMP_LE, 0 }, { Opcode::F64_CMP_GE, 0 } };
        for (const auto& c : nan_comparisons) {
            check(
                "VM double NaN comparison",
                run({ ins(Opcode::PUSH_CONST, 0),
                      ins(Opcode::I64_TO_F64),
                      ins(Opcode::DUP),
                      ins(Opcode::F64_DIV),
                      ins(Opcode::PUSH_CONST, 0),
                      ins(Opcode::I64_TO_F64),
                      ins(c.op),
                      ins(Opcode::RET) }) == c.expected
            );
        }
        check(
            "VM return without value preserves caller stack",
            run({ ins(Opcode::PUSH_CONST, 42), ins(Opcode::CALL, 1), ins(Opcode::POP), ins(Opcode::RET) },
                { ins(Opcode::RET) }) == 42
        );
        const auto syscall_underflow =
            run({ ins(Opcode::PUSH_CONST, 42), ins(Opcode::CALL, 1), ins(Opcode::RET) },
                { ins(Opcode::PUSH_CONST, 1), ins(Opcode::SYSCALL, 1), ins(Opcode::RET) });
        check(
            "VM syscall cannot consume caller values",
            syscall_underflow.status == RunStatus::VmError &&
                syscall_underflow.error_code == static_cast<int32_t>(runtime::ErrorCode::StackUnderflow)
        );
        const auto alloc_overflow =
            run({ ins(Opcode::PUSH_CONST, -1), ins(Opcode::ALLOCA_64), ins(Opcode::RET) });
        check(
            "VM 64-bit allocation rejects overflow",
            alloc_overflow.status == RunStatus::VmError &&
                alloc_overflow.error_code == static_cast<int32_t>(runtime::ErrorCode::StackOverflow)
        );
        check(
            "VM callee return preserves caller values",
            run({ ins(Opcode::PUSH_CONST, 40), ins(Opcode::CALL, 1), ins(Opcode::ADD), ins(Opcode::RET) },
                { ins(Opcode::PUSH_CONST, 100), ins(Opcode::PUSH_CONST, 2), ins(Opcode::RET) }) == 42
        );
        const auto frame_underflow =
            run({ ins(Opcode::PUSH_CONST, 42), ins(Opcode::CALL, 1), ins(Opcode::RET) },
                { ins(Opcode::POP), ins(Opcode::RET) });
        check(
            "VM callee cannot pop caller values",
            frame_underflow.status == RunStatus::VmError &&
                frame_underflow.error_code == static_cast<int32_t>(runtime::ErrorCode::StackUnderflow)
        );
        const auto div_zero = run(
            { ins(Opcode::PUSH_CONST, 1), ins(Opcode::PUSH_CONST, 0), ins(Opcode::DIV_I64), ins(Opcode::RET) }
        );
        check(
            "VM 64-bit division by zero is reported",
            div_zero.status == RunStatus::VmError &&
                div_zero.error_code == static_cast<int32_t>(runtime::ErrorCode::DivisionByZero)
        );
        const auto div_overflow =
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::DUP),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::PUSH_CONST, -1),
                  ins(Opcode::DIV_I64),
                  ins(Opcode::RET) });
        check(
            "VM signed 64-bit division overflow is reported",
            div_overflow.status == RunStatus::VmError &&
                div_overflow.error_code == static_cast<int32_t>(runtime::ErrorCode::InvalidBytecode)
        );
        const auto invalid_global_address =
            run({ ins(Opcode::LOAD_GLOBAL_ADDR, INT64_C(4294967296)), ins(Opcode::RET) });
        check(
            "VM global address rejects wide index",
            invalid_global_address.status == RunStatus::VmError &&
                invalid_global_address.error_code ==
                    static_cast<int32_t>(runtime::ErrorCode::InvalidLocalIndex)
        );
        const auto indirect =
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::CALL_INDIRECT),
                  ins(Opcode::RET) });
        check(
            "VM indirect call rejects 64-bit invalid index",
            indirect.status == RunStatus::VmError &&
                indirect.error_code == static_cast<int32_t>(runtime::ErrorCode::InvalidFunction)
        );
        check(
            "VM 32-bit operation resets upper bits",
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD),
                  ins(Opcode::PUSH_CONST, 0),
                  ins(Opcode::CMP_LT_I64),
                  ins(Opcode::RET) }) == 1
        );
    }

    {
        // Exercise the full runtime result and call contract through the same
        // image path used by the Windows MASM backend.
        using shared::vm::Opcode;
        const auto ins = [](Opcode op, int64_t arg = 0) {
            return oscc::vm::make_instruction(op, arg);
        };
        const auto run = [](std::vector<oscc::vm::Instruction> code,
                            std::vector<oscc::vm::Instruction> callee = {},
                            uint32_t params = 0,
                            uint32_t frame_size = 0,
                            uint32_t stack_limit = 0,
                            uint32_t frame_limit = 0,
                            uint32_t entry_params = 0) {
            oscc::vm::BytecodeModule module{};
            module.functions.push_back({ "main", std::move(code), entry_params, entry_params * 8 });
            if (!callee.empty()) {
                module.functions.push_back({ "callee", std::move(callee), params, frame_size });
            }
            oscc::codegen::ImageWriter writer;
            const auto image = writer.write_runtime_image(module, {});
            std::vector<uint8_t> memory(1024, 0);
            auto config = runtime::create_default_config();
            config.memory_base = memory.data();
            config.memory_size = memory.size();
            config.heap_start = 8;
            config.max_stack_size = stack_limit;
            config.max_call_depth = frame_limit;
            return runtime::execute_image(image.data(), static_cast<uint32_t>(image.size()), config);
        };
        const auto immediate =
            run({ ins(Opcode::PUSH_CONST, INT64_C(0x123456789abcdef0)), ins(Opcode::RET) });
        check(
            "VM image preserves 64-bit immediate",
            immediate.success && immediate.return_value == INT64_C(0x123456789abcdef0)
        );
        const auto negative_immediate = run({ ins(Opcode::PUSH_CONST, INT64_MIN), ins(Opcode::RET) });
        check(
            "VM image preserves negative 64-bit immediate",
            negative_immediate.success && negative_immediate.return_value == INT64_MIN
        );
        const auto wide_offset = run({ ins(Opcode::LOAD_LOCAL_ADDR, INT64_C(4294967296)), ins(Opcode::RET) });
        check(
            "VM local address preserves wide immediate",
            wide_offset.success && wide_offset.return_value == INT64_C(4294968320)
        );
        const auto high_call = run({ ins(Opcode::CALL, INT64_C(4294967296)), ins(Opcode::RET) });
        check(
            "VM rejects wide direct call index",
            !high_call.success &&
                high_call.error_code == static_cast<int32_t>(runtime::ErrorCode::InvalidFunction)
        );
        const auto high_global = run({ ins(Opcode::LOAD_GLOBAL, INT64_C(4294967296)), ins(Opcode::RET) });
        check(
            "VM rejects wide global index",
            !high_global.success &&
                high_global.error_code == static_cast<int32_t>(runtime::ErrorCode::InvalidLocalIndex)
        );
        const auto high_jump = run({ ins(Opcode::JMP, INT64_C(4294967296)), ins(Opcode::RET) });
        check(
            "VM rejects wide jump",
            !high_jump.success &&
                high_jump.error_code == static_cast<int32_t>(runtime::ErrorCode::InvalidBytecode)
        );
        check("VM rejects old and overflowing image headers", [&]() {
            oscc::vm::BytecodeModule module{};
            module.functions.push_back({ "main", { ins(Opcode::PUSH_CONST, 42), ins(Opcode::RET) }, 0, 0 });
            oscc::codegen::ImageWriter writer;
            auto image = writer.write_runtime_image(module, {});
            uint8_t memory[64]{};
            auto config = runtime::create_default_config();
            config.memory_base = memory;
            config.memory_size = sizeof(memory);
            auto rejects = [&](const std::vector<uint8_t>& bytes) {
                return !runtime::execute_image(bytes.data(), bytes.size(), config).success;
            };
            runtime::ImageHeader h{};
            std::memcpy(&h, image.data(), sizeof(h));
            auto bad = image;
            auto changed = h;
            changed.version = 2;
            std::memcpy(bad.data(), &changed, sizeof(changed));
            if (!rejects(bad)) {
                return false;
            }
            changed = h;
            changed.version = 3;
            std::memcpy(bad.data(), &changed, sizeof(changed));
            if (!rejects(bad)) {
                return false;
            }
            changed = h;
            changed.version = 4;
            std::memcpy(bad.data(), &changed, sizeof(changed));
            if (!rejects(bad)) {
                return false;
            }
            changed = h;
            changed.strings_offset = UINT64_MAX;
            changed.strings_size = 2;
            std::memcpy(bad.data(), &changed, sizeof(changed));
            if (!rejects(bad)) {
                return false;
            }
            bad = image;
            runtime::FunctionHeader f{};
            std::memcpy(&f, bad.data() + h.functions_offset, sizeof(f));
            f.instruction_offset = UINT64_MAX;
            std::memcpy(bad.data() + h.functions_offset, &f, sizeof(f));
            return rejects(bad);
        }());
        for (const Opcode ending : { Opcode::RET, Opcode::HALT }) {
            const auto result =
                run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                      ins(Opcode::PUSH_CONST, 1),
                      ins(Opcode::ADD_I64),
                      ins(Opcode::PUSH_CONST, 2),
                      ins(Opcode::MUL_I64),
                      ins(Opcode::PUSH_CONST, 42),
                      ins(Opcode::ADD_I64),
                      ins(ending) });
            check(
                ending == Opcode::RET ? "VM entry RET preserves 64-bit result"
                                      : "VM HALT preserves 64-bit result",
                result.success && result.return_value == 0x10000002aLL && result.exit_code == 42
            );
        }
        const auto recursion =
            run({ ins(Opcode::PUSH_CONST, 3), ins(Opcode::CALL, 1), ins(Opcode::RET) },
                { ins(Opcode::LOAD_LOCAL_ADDR, 0),
                  ins(Opcode::LOAD_64),
                  ins(Opcode::PUSH_CONST, 0),
                  ins(Opcode::CMP_EQ_I64),
                  ins(Opcode::JMP_IF_TRUE, 13),
                  ins(Opcode::LOAD_LOCAL_ADDR, 0),
                  ins(Opcode::LOAD_64),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::SUB_I64),
                  ins(Opcode::CALL, 1),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::RET),
                  ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::RET) },
                1,
                8);
        check(
            "VM recursive 64-bit arguments and returns",
            recursion.success && recursion.return_value == 0x100000003LL
        );
        const auto indirect =
            run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                  ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::ADD_I64),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::MUL_I64),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::CALL_INDIRECT),
                  ins(Opcode::RET) },
                { ins(Opcode::LOAD_LOCAL_ADDR, 0), ins(Opcode::LOAD_64), ins(Opcode::RET) },
                1,
                8);
        check(
            "VM indirect call preserves 64-bit argument and return",
            indirect.success && indirect.return_value == 0x100000000LL
        );
        const auto stack_over =
            run({ ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::PUSH_CONST, 3),
                  ins(Opcode::RET) },
                {},
                0,
                0,
                2);
        check(
            "VM honors configured operand stack limit",
            !stack_over.success &&
                stack_over.error_code == static_cast<int32_t>(runtime::ErrorCode::StackOverflow)
        );
        const auto depth_over =
            run({ ins(Opcode::CALL, 1), ins(Opcode::RET) },
                { ins(Opcode::PUSH_CONST, 1), ins(Opcode::RET) },
                0,
                0,
                0,
                1);
        check(
            "VM honors configured call depth limit",
            !depth_over.success &&
                depth_over.error_code == static_cast<int32_t>(runtime::ErrorCode::StackOverflow)
        );
        const auto bad_layout =
            run({ ins(Opcode::PUSH_CONST, 1),
                  ins(Opcode::PUSH_CONST, 2),
                  ins(Opcode::CALL, 1),
                  ins(Opcode::RET) },
                { ins(Opcode::RET) },
                2,
                8);
        check(
            "VM rejects argument slots outside the frame",
            !bad_layout.success &&
                bad_layout.error_code == static_cast<int32_t>(runtime::ErrorCode::InvalidBytecode)
        );
        const auto bad_entry = run({ ins(Opcode::RET) }, {}, 0, 0, 0, 0, 1);
        check(
            "VM rejects entry function parameters",
            !bad_entry.success &&
                bad_entry.error_code == static_cast<int32_t>(runtime::ErrorCode::InvalidBytecode)
        );
        const auto bad_limit = run({ ins(Opcode::RET) }, {}, 0, 0, 65537);
        check(
            "VM rejects limits exceeding allocated stack",
            !bad_limit.success &&
                bad_limit.error_code == static_cast<int32_t>(runtime::ErrorCode::InvalidBytecode)
        );
        for (const Opcode op : { Opcode::FCMP_LT, Opcode::FCMP_LE }) {
            const auto result = run(
                { ins(Opcode::PUSH_CONST, 0x7fc00000), ins(Opcode::PUSH_CONST, 0), ins(op), ins(Opcode::RET) }
            );
            check("VM float unordered comparison", result.success && result.return_value == 0);
        }
        // Construct full-width values using the existing 32-bit immediate
        // encoding; the future image/constant format is a separate step.
        const auto push_u64 = [&](std::vector<oscc::vm::Instruction>& code, uint64_t value) {
            code.push_back(
                ins(Opcode::PUSH_CONST, std::bit_cast<int32_t>(static_cast<uint32_t>(value >> 32)))
            );
            code.push_back(ins(Opcode::U32_TO_I64));
            code.push_back(ins(Opcode::PUSH_CONST, INT32_MAX));
            code.push_back(ins(Opcode::PUSH_CONST, 1));
            code.push_back(ins(Opcode::ADD_I64));
            code.push_back(ins(Opcode::PUSH_CONST, 2));
            code.push_back(ins(Opcode::MUL_I64));
            code.push_back(ins(Opcode::MUL_I64));
            code.push_back(ins(Opcode::PUSH_CONST, std::bit_cast<int32_t>(static_cast<uint32_t>(value))));
            code.push_back(ins(Opcode::U32_TO_I64));
            code.push_back(ins(Opcode::ADD_I64));
        };
        bool integer_ok = true;
        const uint64_t operands[] = { 0,
                                      1,
                                      0xffffffffULL,
                                      0x100000000ULL,
                                      0x7fffffffffffffffULL,
                                      0x8000000000000000ULL,
                                      0x8000000000000001ULL,
                                      UINT64_MAX };
        for (const uint64_t a : operands) {
            const uint64_t b = 0x100000001ULL;
            const struct {
                Opcode op;
                uint64_t expected;
            } cases[] = { { Opcode::ADD_I64, a + b },
                          { Opcode::SUB_I64, a - b },
                          { Opcode::MUL_I64, a * b },
                          { Opcode::UDIV_I64, a / b },
                          { Opcode::UMOD_I64, a % b },
                          { Opcode::UCMP_LT_I64, a < b },
                          { Opcode::CMP_LT_I64, std::bit_cast<int64_t>(a) < std::bit_cast<int64_t>(b) } };
            for (const auto& c : cases) {
                std::vector<oscc::vm::Instruction> code;
                push_u64(code, a);
                push_u64(code, b);
                code.push_back(ins(c.op));
                code.push_back(ins(Opcode::RET));
                const auto result = run(std::move(code));
                integer_ok = integer_ok && result.success &&
                             std::bit_cast<uint64_t>(result.return_value) == c.expected;
            }
        }
        bool bitwise_ok = true;
        for (const uint64_t a : operands) {
            const uint64_t b = 0x84210001ULL;
            const struct {
                Opcode op;
                uint64_t expected;
            } cases[] = { { Opcode::BIT_AND_64, a & b },
                          { Opcode::BIT_OR_64, a | b },
                          { Opcode::BIT_XOR_64, a ^ b },
                          { Opcode::SHL_64, a << 17 },
                          { Opcode::SHR_U64, a >> 17 },
                          { Opcode::SHR_I64, std::bit_cast<uint64_t>(std::bit_cast<int64_t>(a) >> 17) } };
            for (const auto& c : cases) {
                const bool shift =
                    c.op == Opcode::SHL_64 || c.op == Opcode::SHR_U64 || c.op == Opcode::SHR_I64;
                const auto result =
                    run({ ins(Opcode::PUSH_CONST, std::bit_cast<int64_t>(a)),
                          ins(Opcode::PUSH_CONST, shift ? 17 : static_cast<int64_t>(b)),
                          ins(c.op),
                          ins(Opcode::RET) });
                bitwise_ok = bitwise_ok && result.success &&
                             std::bit_cast<uint64_t>(result.return_value) == c.expected;
            }
        }
        for (const uint64_t a : operands) {
            const auto complement =
                run({ ins(Opcode::PUSH_CONST, std::bit_cast<int64_t>(a)),
                      ins(Opcode::BIT_NOT_64),
                      ins(Opcode::RET) });
            bitwise_ok =
                bitwise_ok && complement.success && std::bit_cast<uint64_t>(complement.return_value) == ~a;
            const uint32_t x = static_cast<uint32_t>(a), y = 0x84210001u;
            const struct {
                Opcode op;
                uint32_t expected;
            } cases32[] = { { Opcode::BIT_AND_32, x & y },
                            { Opcode::BIT_OR_32, x | y },
                            { Opcode::BIT_XOR_32, x ^ y },
                            { Opcode::SHL_32, x << 17 },
                            { Opcode::SHR_U32, x >> 17 },
                            { Opcode::SHR_I32, std::bit_cast<uint32_t>(std::bit_cast<int32_t>(x) >> 17) } };
            for (const auto& c : cases32) {
                const bool shift =
                    c.op == Opcode::SHL_32 || c.op == Opcode::SHR_U32 || c.op == Opcode::SHR_I32;
                const auto result =
                    run({ ins(Opcode::PUSH_CONST, x),
                          ins(Opcode::PUSH_CONST, shift ? 17 : y),
                          ins(c.op),
                          ins(Opcode::RET) });
                bitwise_ok =
                    bitwise_ok && result.success && result.return_value == std::bit_cast<int32_t>(c.expected);
            }
            const auto complement32 =
                run({ ins(Opcode::PUSH_CONST, x), ins(Opcode::BIT_NOT_32), ins(Opcode::RET) });
            bitwise_ok =
                bitwise_ok && complement32.success && complement32.return_value == std::bit_cast<int32_t>(~x);
        }
        check("VM 64-bit bitwise boundary matrix", bitwise_ok);
        for (Opcode op : { Opcode::SHL_32,
                           Opcode::SHR_I32,
                           Opcode::SHR_U32,
                           Opcode::SHL_64,
                           Opcode::SHR_I64,
                           Opcode::SHR_U64 }) {
            const int64_t width =
                (op == Opcode::SHL_32 || op == Opcode::SHR_I32 || op == Opcode::SHR_U32) ? 32 : 64;
            for (int64_t count : { int64_t{ -1 }, width }) {
                const auto result = run(
                    { ins(Opcode::PUSH_CONST, 1), ins(Opcode::PUSH_CONST, count), ins(op), ins(Opcode::RET) }
                );
                check(
                    "VM rejects invalid shift count",
                    !result.success &&
                        result.error_code == static_cast<int32_t>(runtime::ErrorCode::InvalidBytecode)
                );
            }
        }
        check("VM 64-bit integer boundary matrix", integer_ok);
        bool conversions_ok = true;
        for (const uint64_t value : operands) {
            for (const Opcode op : { Opcode::U64_TO_F64, Opcode::U64_TO_F32 }) {
                std::vector<oscc::vm::Instruction> code;
                push_u64(code, value);
                code.push_back(ins(op));
                code.push_back(ins(Opcode::RET));
                const auto result = run(std::move(code));
                const uint64_t expected =
                    op == Opcode::U64_TO_F64
                        ? std::bit_cast<uint64_t>(static_cast<double>(value))
                        : static_cast<uint64_t>(std::bit_cast<uint32_t>(static_cast<float>(value)));
                conversions_ok = conversions_ok && result.success &&
                                 std::bit_cast<uint64_t>(result.return_value) == expected;
            }
        }
        check("VM unsigned integer to floating-point boundary matrix", conversions_ok);
    }

    {
        // Reserve sparsely so the real production VM can exercise addresses and
        // call frames above 4 GiB without allocating 4 GiB of physical RAM.
        constexpr uint64_t high = 0x100000000ULL;
        constexpr size_t committed = 131072;
        uint8_t* region = nullptr;
        const size_t length = static_cast<size_t>(high + committed);
#if defined(_WIN32)
        region = static_cast<uint8_t*>(VirtualAlloc(nullptr, length, MEM_RESERVE, PAGE_NOACCESS));
        if (region && !VirtualAlloc(region + high, committed, MEM_COMMIT, PAGE_READWRITE)) {
            VirtualFree(region, 0, MEM_RELEASE);
            region = nullptr;
        }
#elif defined(__linux__)
        void* mapping = mmap(nullptr, length, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mapping != MAP_FAILED) {
            region = static_cast<uint8_t*>(mapping);
            if (mprotect(region + high, committed, PROT_READ | PROT_WRITE) != 0) {
                munmap(region, length);
                region = nullptr;
            }
        }
#endif
        if (region) {
            using shared::vm::Opcode;
            const auto ins = [](Opcode op, int32_t arg = 0) {
                return oscc::vm::make_instruction(op, arg);
            };
            const auto run = [&](std::vector<oscc::vm::Instruction> code,
                                 std::vector<oscc::vm::Instruction> callee = {},
                                 uint64_t heap_start = 0x100000008ULL) {
                oscc::vm::BytecodeModule module{};
                module.functions.push_back({ "main", std::move(code), 0, 16 });
                if (!callee.empty()) {
                    module.functions.push_back({ "callee", std::move(callee), 1, 8 });
                }
                oscc::codegen::ImageWriter writer;
                auto image = writer.write_runtime_image(module, {});
                auto config = runtime::create_default_config();
                config.memory_base = region;
                config.memory_size = length;
                config.heap_start = heap_start;
                config.syscall_handler = test_syscall_handler;
                return runtime::execute_image(image.data(), static_cast<uint32_t>(image.size()), config);
            };
            const auto memory =
                run({ ins(Opcode::PUSH_CONST, 8),
                      ins(Opcode::ALLOCA),
                      ins(Opcode::DUP),
                      ins(Opcode::PUSH_CONST, 42),
                      ins(Opcode::STORE_64),
                      ins(Opcode::LOAD_64),
                      ins(Opcode::RET) });
            check(
                "production VM allocates and accesses memory above 4 GiB",
                memory.success && memory.exit_code == 42
            );
            const auto large_allocation =
                run({ ins(Opcode::PUSH_CONST, INT32_MAX),
                      ins(Opcode::PUSH_CONST, 1),
                      ins(Opcode::ADD_I64),
                      ins(Opcode::PUSH_CONST, 2),
                      ins(Opcode::MUL_I64),
                      ins(Opcode::ALLOCA_64),
                      ins(Opcode::POP),
                      ins(Opcode::PUSH_CONST, 1),
                      ins(Opcode::ALLOCA_64),
                      ins(Opcode::RET) },
                    {},
                    8);
            check(
                "production VM allocates a 4 GiB region without size truncation",
                large_allocation.success && large_allocation.return_value == 0x100000008LL
            );
            const auto narrow =
                run({ ins(Opcode::PUSH_CONST, 4),
                      ins(Opcode::ALLOCA),
                      ins(Opcode::DUP),
                      ins(Opcode::PUSH_CONST, 255),
                      ins(Opcode::STORE_8),
                      ins(Opcode::LOAD_U8),
                      ins(Opcode::RET) });
            check("production VM byte access above 4 GiB", narrow.success && narrow.exit_code == 255);
            const auto word =
                run({ ins(Opcode::PUSH_CONST, 4),
                      ins(Opcode::ALLOCA),
                      ins(Opcode::DUP),
                      ins(Opcode::PUSH_CONST, 65535),
                      ins(Opcode::STORE_16),
                      ins(Opcode::LOAD_U16),
                      ins(Opcode::RET) });
            check("production VM word access above 4 GiB", word.success && word.exit_code == 65535);
            const auto frame =
                run({ ins(Opcode::PUSH_CONST, 41),
                      ins(Opcode::CALL, 1),
                      ins(Opcode::STORE_LOCAL_32, 0),
                      ins(Opcode::LOAD_LOCAL_ADDR, 0),
                      ins(Opcode::LOAD_32),
                      ins(Opcode::RET) },
                    { ins(Opcode::INC_LOCAL, 0), ins(Opcode::RET) });
            check("production VM call and local frame above 4 GiB", frame.success && frame.exit_code == 42);
            const auto pointer_arg =
                run({ ins(Opcode::PUSH_CONST, 8),
                      ins(Opcode::ALLOCA_64),
                      ins(Opcode::DUP),
                      ins(Opcode::PUSH_CONST, 42),
                      ins(Opcode::STORE_64),
                      ins(Opcode::CALL, 1),
                      ins(Opcode::RET) },
                    { ins(Opcode::LOAD_LOCAL_ADDR, 0),
                      ins(Opcode::LOAD_64),
                      ins(Opcode::LOAD_64),
                      ins(Opcode::RET) });
            check(
                "production VM passes pointer above 4 GiB through a call",
                pointer_arg.success && pointer_arg.exit_code == 42
            );
            // Compile real C+ pointer operations against the sparse high frame,
            // then execute both the direct image and the linked .app payload.
            const std::string source = R"(
                int* saved;
                int global_value = 40;
                int* global_ptr = &global_value;
                long long global_array[4];
                struct GlobalBox { char tag; long long value; }; GlobalBox global_box;
                GlobalBox copy_box(GlobalBox b) { return b; }
                int read(int* p) { return p[0]; }
                int* static_address() { static int value[4]; value[3] = 2; return &value[3]; }
                int* identity(int* p) { return p; }
                struct Box { int* p; int tag; };
                int main() {
                    int a[3]; a[0] = 40; a[1] = 2; a[2] = 99;
                    int* p = a; int** pp = &p;
                    struct Box box; box.p = identity(*pp);
                    saved = box.p; p++;
                    int (*fn)(int*) = read;
                    if (saved == nullptr || saved == (int*)(int)saved || p - saved != 1 || !(p > saved) ||
                        global_ptr == (int*)(int)global_ptr || global_ptr != &global_value ||
                        static_address() == (int*)(int)static_address()) { return 0; }
                    *global_ptr = fn(saved);
                    *static_address() = *p;
                    global_array[3] = global_value;
                    global_box.value = *static_address();
                    if (&global_array[3] == (long long*)(int)&global_array[3] ||
                        &global_box == (GlobalBox*)(int)&global_box) return 0;
                    GlobalBox copy = copy_box(global_box);
                    return (int)global_array[3] + (int)copy.value;
                }
            )";
            oscc::frontend::Lexer lexer(source, "<pointer-sparse>");
            std::vector<oscc::frontend::Token> tokens;
            bool lexical_ok = true;
            while (true) {
                auto token = lexer.get_next_token();
                if (token.type == oscc::frontend::TokenType::ERROR_TOKEN) {
                    lexical_ok = false;
                    break;
                }
                const bool done = token.type == oscc::frontend::TokenType::END_OF_FILE;
                tokens.push_back(std::move(token));
                if (done) {
                    break;
                }
            }
            bool direct_ok = false, linked_ok = false;
            if (lexical_ok) {
                oscc::frontend::Parser parser(std::move(tokens));
                auto program = parser.parse_program();
                oscc::semantic::SemanticAnalyzer semantic(false);
                if (!parser.has_errors() && program && semantic.analyze(*program, "<pointer-sparse>")) {
                    oscc::codegen::BytecodeGenerator generator;
                    auto module = generator.generate(*program);
                    oscc::codegen::ImageWriter image_writer;
                    const auto image = image_writer.write_runtime_image(module, generator.get_string_table());
                    auto config = runtime::create_default_config();
                    config.memory_base = region;
                    config.memory_size = length;
                    config.heap_start = high + 8;
                    auto result = runtime::execute_image(image.data(), image.size(), config);
                    direct_ok = result.success && result.return_value == 42;
                    oscc::codegen::ObjectWriter object_writer;
                    auto object = object_writer.write_object(module, *program, generator.get_string_table());
                    auto path = test_file_path("pointer-sparse.cpo");
                    {
                        std::ofstream file(path, std::ios::binary);
                        file.write(reinterpret_cast<const char*>(object.data()), object.size());
                    }
                    oscc::linker::Linker linker;
                    auto linked = linker.link({ path });
                    std::filesystem::remove(path);
                    oscc::codegen::AppWriter app_writer;
                    auto app = app_writer.write_app(linked);
                    shared::app::CodeRange range{};
                    if (!linker.has_errors() && shared::app::find_code(app.data(), app.size(), range)) {
                        result = runtime::execute_image(app.data() + range.offset, range.size, config);
                        linked_ok = result.success && result.return_value == 42;
                    }
                }
            }
            check("compiled aggregates and pointers above 4 GiB through direct image", direct_ok);
            check("compiled aggregates and pointers above 4 GiB through object linker and app", linked_ok);
            const auto bridge =
                run({ ins(Opcode::PUSH_CONST, 0), ins(Opcode::SYSCALL, 1), ins(Opcode::RET) });
            check(
                "legacy syscall rejects 64-bit memory size",
                !bridge.success &&
                    bridge.error_code == static_cast<int32_t>(runtime::ErrorCode::SyscallFailed)
            );
#if defined(_WIN32)
            VirtualFree(region, 0, MEM_RELEASE);
#elif defined(__linux__)
            munmap(region, length);
#endif
        }
        else {
#if defined(_WIN32)
            if (GetEnvironmentVariableA("OSCC_REQUIRE_SPARSE", nullptr, 0) != 0) {
                check("required production VM sparse memory above 4 GiB", false);
            }
            else
#endif
                std::cout << "  [SKIP] production VM sparse memory above 4 GiB unavailable\n";
        }
    }

    check(
        "decimal literal retains double precision",
        compile_and_run("int main() { double x = 1.0000000000000002; return x > 1.0; }") == 1
    );
    check(
        "float suffix selects float size",
        compile_and_run("int main() { return sizeof(1.0f) + sizeof(1.0); }") == 12
    );
    check(
        "sizeof local 64-bit array", compile_and_run("int main() { long long a[3]; return sizeof(a); }") == 24
    );
    check(
        "sizeof expression has target width",
        compile_and_run("int main() { return sizeof(sizeof(int)); }") == 8
    );
    check(
        "target-sized integer aliases",
        compile_and_run(
            "typedef unsigned long long size_t; typedef long long intptr_t; typedef unsigned long long "
            "uintptr_t; int main() { return sizeof(size_t) + sizeof(intptr_t) + sizeof(uintptr_t); }"
        ) == 24
    );
    check(
        "double and long double size",
        compile_and_run("int main() { return sizeof(double) + sizeof(long double); }") == 16
    );
    check(
        "double preserves integer precision beyond float",
        compile_and_run("int main() { double x = (double)16777217; return x > (double)16777216; }") == 1
    );
    check(
        "double arithmetic",
        compile_and_run(
            "int main() { double a = (double)80; double b = (double)2; return (int)(a / b + (double)2); }"
        ) == 42
    );
    check(
        "double signed and unsigned integer conversions",
        compile_and_run(
            "int main() { unsigned long long n = -1; double x = (double)n; return x > (double)4294967296; }"
        ) == 1
    );
    check(
        "double to long long conversion",
        compile_and_run(
            "int main() { double x = (double)4294967296; long long y = (long long)x; return y == 4294967296; "
            "}"
        ) == 1
    );
    check(
        "float to unsigned int above signed range",
        compile_and_run(
            "int main() { float f = 4294967040.0f; unsigned int x = f; return (long long)x == 4294967040; }"
        ) == 1
    );
    check(
        "float to unsigned long above signed range",
        compile_and_run(
            "int main() { float f = 2147483648.0f; unsigned long x = f; return (long long)x == 2147483648; }"
        ) == 1
    );
    check(
        "double float conversions",
        compile_and_run("int main() { float f = 1.5; double d = f; float g = d; return (int)(g * 2); }") == 3
    );
    check(
        "double call and return",
        compile_and_run(
            "double f(double x) { return x + (double)2; } int main() { return (int)f((double)40); }"
        ) == 42
    );
    check(
        "double function pointer call",
        compile_and_run(
            "double f(double x) { return x + (double)2; } int main() { double (*p)(double) = f; return "
            "(int)p((double)40); }"
        ) == 42
    );
    check(
        "double array",
        compile_and_run(
            "int main() { double a[2]; a[0] = (double)40; a[1] = (double)2; return (int)(a[0] + a[1]); }"
        ) == 42
    );
    check(
        "double updates and bool",
        compile_and_run(
            "int main() { double x = (double)40; x++; ++x; if (x) { return (int)x; } return 0; }"
        ) == 42
    );
    check(
        "double global", compile_and_run("double x = (double)41; int main() { x++; return (int)x; }") == 42
    );
    check(
        "double negative zero is false",
        compile_and_run("int main() { double x = -(double)0; if (x) { return 1; } return 0; }") == 0
    );

    check(
        "signed char assignment expression is narrowed",
        compile_and_run("int main() { char x = 0; return (x = 255); }") == -1
    );
    check(
        "signed short assignment expression is narrowed",
        compile_and_run("int main() { short x = 0; return (x = 65535); }") == -1
    );
    check(
        "unsigned char assignment expression is narrowed",
        compile_and_run("int main() { unsigned char x = 0; return (x = -1); }") == 255
    );
    check(
        "unsigned short assignment expression is narrowed",
        compile_and_run("int main() { unsigned short x = 0; return (x = -1); }") == 65535
    );
    check(
        "signed char global initializer is narrowed",
        compile_and_run("char x = 255; int main() { return x; }") == -1
    );
    check(
        "float to signed char assignment expression is narrowed",
        compile_and_run("int main() { char x = 0; return (x = 255.0); }") == -1
    );

    check(
        "signed char global prefix update is narrowed",
        compile_and_run("char x = 127; int main() { return ++x; }") == -128
    );
    check(
        "signed char global postfix update stores narrowed value",
        compile_and_run("char x = 127; int main() { x++; return x; }") == -128
    );
    check(
        "unsigned char global update wraps",
        compile_and_run("unsigned char x = 255; int main() { x++; return x; }") == 0
    );
    check(
        "negative values narrow correctly",
        compile_and_run("int main() { char x = 0; return (x = -257); }") == -1
    );

    check(
        "unsigned int to unsigned char assignment expression",
        compile_and_run("int main() { unsigned int x = -1; unsigned char y = 0; return (y = x); }") == 255
    );

    check("narrow integer conversion boundaries", [&]() {
        const int32_t inputs[] = { -1000000, -65537, -65536, -65535, -32769,  -32768,   -32767, -257,
                                   -256,     -255,   -129,   -128,   -127,    -1,       0,      1,
                                   127,      128,    129,    255,    256,     257,      32767,  32768,
                                   32769,    65535,  65536,  65537,  1000000, INT32_MAX };
        struct Case {
            const char* type;
            uint32_t modulus;
            bool is_unsigned;
        };
        const Case cases[] = { { "char", 256, false },
                               { "unsigned char", 256, true },
                               { "short", 65536, false },
                               { "unsigned short", 65536, true } };
        for (const auto& type : cases) {
            for (const int32_t input : inputs) {
                const uint32_t bits = static_cast<uint32_t>(input) % type.modulus;
                const int32_t expected = !type.is_unsigned && bits >= type.modulus / 2
                                             ? static_cast<int32_t>(bits) - static_cast<int32_t>(type.modulus)
                                             : static_cast<int32_t>(bits);
                const std::string source = "int main() { " + std::string(type.type) +
                                           " x = 0; return (x = " + std::to_string(input) + "); }";
                if (compile_and_run(source) != expected) {
                    return false;
                }
            }
        }
        return true;
    }());

    check("group typedefs mix pointer and function declarators", compile_and_run(R"(
        typedef int Int, *Ptr, (*Fn)(int), (*Row)[3];
        int f(int n) { return n + 1; }
        int main(void) { Int a[3] = {10,20,12}; Ptr p = &a[0]; Fn fn = f; Row r = &a;
            return p[0] + (*r)[1] + (*r)[2] + fn(0) - 1; }
    )") == 42);
    check("group typedefs preserve pointer to array alias depth", compile_and_run(R"(
        typedef int (*Row)[3]; typedef Row Row2, *RowRef;
        int main(void) { int a[3] = {10,20,12}; Row2 r = &a; RowRef p = &r;
            return (**p)[0] + (**p)[1] + (**p)[2]; }
    )") == 42);
    check("block group typedef shadow is restored", compile_and_run(R"(
        typedef int I; int main(void) { { typedef long I, *P; I n = 1; P p = &n; *p = 2; }
            I x = 42; return sizeof(x) == 4 ? x : 0; }
    )") == 42);
    check("group typedef supports function pointer array alias", compile_and_run(R"(
        typedef int I, (*F[2])(int); int add(int n) { return n + 1; }
        int main(void) { F funcs = {add,add}; return sizeof(funcs) == 16 ? funcs[1](41) : 0; }
    )") == 42);
    check("typedef array local initialization and sizeof", compile_and_run(R"(
        typedef int A[3]; int main(void) { A a = {10,20,12};
            return sizeof(A) == 12 && sizeof(a) == 12 ? a[0]+a[1]+a[2] : 0; }
    )") == 42);
    check("typedef multidimensional array preserves row ordering", compile_and_run(R"(
        typedef int Matrix[2][3]; int main(void) { Matrix a = {{1,2,3},{10,20,12}};
            return sizeof(a) == 24 && sizeof(a[1]) == 12 ? a[1][0]+a[1][1]+a[1][2] : 0; }
    )") == 42);
    check("typedef array reused with additional outer dimensions", compile_and_run(R"(
        typedef int Row[3]; typedef Row Grid[2]; int main(void) { Grid a[2] = {
            {{1,2,3},{4,5,6}}, {{7,8,9},{10,20,12}}};
            return sizeof(a) == 48 ? a[1][1][0]+a[1][1][1]+a[1][1][2] : 0; }
    )") == 42);
    check("pointer to typedef array and pointer arithmetic", compile_and_run(R"(
        typedef int Row[3]; int main(void) { Row a[2] = {{1,2,3},{10,20,12}}; Row *p = &a[0];
            return sizeof(Row) == 12 && sizeof(p) == 8 ? p[1][0]+p[1][1]+p[1][2] : 0; }
    )") == 42);
    check("parameter using typedef multidimensional array adjusts", compile_and_run(R"(
        typedef int Matrix[2][3]; int sum(Matrix a) { return a[1][0]+a[1][1]+a[1][2]; }
        int main(void) { Matrix a = {{1,2,3},{10,20,12}}; return sum(a); }
    )") == 42);
    check("parameter array of typedef array adjusts", compile_and_run(R"(
        typedef int Row[3]; int sum(Row a[2]) { return a[1][0]+a[1][1]+a[1][2]; }
        int main(void) { Row a[2] = {{1,2,3},{10,20,12}}; return sum(a); }
    )") == 42);
    check("typedef array as structure field and array of fields", compile_and_run(R"(
        typedef int Row[3]; struct S { int n; Row r[2]; };
        int main(void) { struct S s = {0, {{1,2,3},{10,20,12}}};
            return sizeof(s.r) == 24 ? s.r[1][0]+s.r[1][1]+s.r[1][2] : 0; }
    )") == 42);
    check("typedef array used as scalar struct field", compile_and_run(R"(
        typedef int Row[3]; struct S { int n; Row r; };
        int main(void) { struct S s = {0, {10,20,12}}; return s.r[0]+s.r[1]+s.r[2]; }
    )") == 42);
    check("pointer to typedef callback array indexes and calls", compile_and_run(R"(
        typedef int (*Callbacks[2])(int); int f(int x) { return x + 1; }
        int main(void) { Callbacks a = {f,f}; Callbacks *p = &a; return (*p)[1](41); }
    )") == 42);
    check("typedef callback array parameter adjusts to callback pointer", compile_and_run(R"(
        typedef int (*Callbacks[2])(int); int f(int x) { return x + 1; }
        int call(Callbacks a) { return a[1](41); }
        int main(void) { Callbacks a = {f,f}; return call(a); }
    )") == 42);
    check("qualified array typedef cannot modify elements", compile_and_run(R"(
        typedef int Row[3]; int main(void) { const Row a = {1,2,3}; a[0] = 5; return 0; }
    )").status == RunStatus::SemanticError);
    check("array of pointers to array typedef", compile_and_run(R"(
        typedef int Row[3]; int main(void) { Row a = {10,20,12}; Row *p[2] = {0,&a};
            return sizeof(p)==16 ? (*p[1])[0]+(*p[1])[1]+(*p[1])[2] : 0; }
    )") == 42);
    check("abstract function returning array typedef is diagnosed", compile_and_run(R"(
        typedef int Row[3]; int main(void) { return sizeof(Row (*)(void)); }
    )").status == RunStatus::ParseError);
    check("typedef array as compound literal", compile_and_run(R"(
        typedef int Row[3]; int main(void) { int *p = (Row){10,20,12}; return p[0]+p[1]+p[2]; }
    )") == 42);
    check("function returning array typedef is rejected", compile_and_run(R"(
        typedef int A[3]; A f(void); int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("function pointer returning array typedef is rejected", compile_and_run(R"(
        typedef int A[3]; A (*f)(void); int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("typedef array sizeof and alignof in integer constant expressions", compile_and_run(R"(
        typedef int A[2][3]; static_assert(sizeof(A) == 24); static_assert(alignof(A) == 4);
        static_assert(sizeof(A[2]) == 48); int main(void) { A a; static_assert(sizeof(a) == 24); return 42; }
    )") == 42);
    check("typedef to pointer to array alias preserves both dimensions", compile_and_run(R"(
        typedef int A[3]; typedef A (*P)[2]; int main(void) { A a[2] = {{1,2,3},{10,20,12}};
            P p = &a; return (*p)[1][0]+(*p)[1][1]+(*p)[1][2]; }
    )") == 42);
    check("typedef array multidimensional string initializer", compile_and_run(R"(
        typedef char Text[4]; int main(void) { Text s[2] = {"abc", "xyz"};
            return sizeof(s) == 8 && s[0][1] == 'b' && s[1][2] == 'z' ? 42 : 0; }
    )") == 42);
    check("typedef const array elements cannot be modified", compile_and_run(R"(
        typedef const int A[3]; int main(void) { A a = {1,2,3}; a[0] = 4; return 0; }
    )").status == RunStatus::SemanticError);
    check("typedef array of void rejected at declaration", compile_and_run(R"(
        typedef void A[3]; int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("typedef array pointer incompatible dimensions rejected", compile_and_run(R"(
        typedef int A[3]; int main(void) { int a[2]; A *p = &a; return 0; }
    )").status == RunStatus::SemanticError);
    check("incomplete array typedef object inferred from initializer", compile_and_run(R"(
        typedef int A[]; int main(void) { A a = {10,20,12};
            return sizeof(a)==12 ? a[0]+a[1]+a[2] : 0; }
    )") == 42);
    check("incomplete array typedef multidimensional inferred initializer", compile_and_run(R"(
        typedef int Matrix[][2]; int main(void) { Matrix m = {{1,2},{20,22}};
            return sizeof(m)==16 && sizeof(m[0])==8 ? m[1][0]+m[1][1] : 0; }
    )") == 42);
    check("incomplete character array typedef infers string size", compile_and_run(R"(
        typedef char Text[]; int main(void) { Text s = "hello";
            static_assert(sizeof(s)==6); return s[0]=='h' && s[4]=='o' && s[5]==0 ? 42 : 0; }
    )") == 42);
    check("incomplete array typedef respects designated bounds", compile_and_run(R"(
        typedef int A[]; int main(void) { A a = {[3]=42};
            static_assert(sizeof(a)==16); return a[3]; }
    )") == 42);
    check("incomplete array typedef mixed declarator group infers independently", compile_and_run(R"(
        typedef int A[]; int main(void) { A a={20,22}, b={1,2,3};
            return sizeof(a)==8 && sizeof(b)==12 ? a[0]+a[1] : 0; }
    )") == 42);
    check("incomplete array typedef composes and adjusts parameter", compile_and_run(R"(
        typedef int A[]; typedef A B; int sum(B a) { return a[0]+a[1]+a[2]; }
        int main(void) { B a = {10,20,12}; return sum(a); }
    )") == 42);
    check("incomplete array typedef compound literal infers bound", compile_and_run(R"(
        typedef int A[]; int main(void) { int *a = (A){10,20,12};
            return sizeof((A){10,20,12})==12 ? a[0]+a[1]+a[2] : 0; }
    )") == 42);
    check("incomplete array typedef object needs initializer", compile_and_run(R"(
        typedef int A[]; int main(void) { A a; return 0; }
    )").status == RunStatus::ParseError);
    check("incomplete array typedef sizeof is rejected", compile_and_run(R"(
        typedef int A[]; int main(void) { return sizeof(A); }
    )").status == RunStatus::ParseError);
    check("incomplete array typedef alignof is rejected", compile_and_run(R"(
        typedef int A[]; int main(void) { return alignof(A); }
    )").status == RunStatus::ParseError);
    check("incomplete array typedef cannot form array element", compile_and_run(R"(
        typedef int A[]; typedef A B[2]; int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("incomplete array typedef cannot form variable array element", compile_and_run(R"(
        typedef int A[]; int main(void) { A a[2]; return 0; }
    )").status == RunStatus::ParseError);
    check("incomplete void array typedef is rejected", compile_and_run(R"(
        typedef void A[]; int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("pointer to incomplete typedef array accepts complete array", compile_and_run(R"(
        typedef int A[]; int main(void) { int a[3]={10,20,12}; A *p=&a;
            return sizeof(p)==8 ? (*p)[0]+(*p)[1]+(*p)[2] : 0; }
    )") == 42);
    check("grouped pointer to incomplete typedef array", compile_and_run(R"(
        typedef int A[]; int main(void) { int a[3]={10,20,12}; A (*p)=&a;
            return (*p)[0]+(*p)[1]+(*p)[2]; }
    )") == 42);
    check("pointer to incomplete array direct declarator", compile_and_run(R"(
        int main(void) { int a[3]={10,20,12}; int (*p)[]=&a;
            return (*p)[0]+(*p)[1]+(*p)[2]; }
    )") == 42);
    check("pointer to incomplete multidimensional array", compile_and_run(R"(
        int main(void) { int a[2][3]={{1,2,3},{10,20,12}}; int (*p)[][3]=&a;
            return (*p)[1][0]+(*p)[1][1]+(*p)[1][2]; }
    )") == 42);
    check("sizeof pointer to incomplete array is valid", compile_and_run(R"(
        typedef int A[]; int main(void) { static_assert(sizeof(A*)==8);
            static_assert(sizeof(int (*)[])==8); return 42; }
    )") == 42);
    check("sizeof pointed to incomplete array is rejected", compile_and_run(R"(
        typedef int A[]; int main(void) { A *p=0; return sizeof(*p); }
    )").status == RunStatus::SemanticError);
    check("pointer arithmetic on incomplete array is rejected", compile_and_run(R"(
        typedef int A[]; int main(void) { A *p=0; p++; return 0; }
    )").status == RunStatus::SemanticError);
    check("pointer difference rejects either incomplete operand", compile_and_run(R"(
        typedef int A[]; int main(void) { int a[2]; A *p=&a; int (*q)[2]=&a; return q-p; }
    )").status == RunStatus::SemanticError);
    check("incomplete inner array of array is rejected", compile_and_run(R"(
        int main(void) { int (*p)[2][]; return 0; }
    )").status == RunStatus::ParseError);
    check("incomplete and complete pointer array prototypes compatible", compile_and_run(R"(
        typedef int A[]; int sum(A *p); int sum(int (*p)[3]) { return (*p)[0]+(*p)[1]+(*p)[2]; }
        int main(void) { int a[3]={10,20,12}; return sum(&a); }
    )") == 42);
    check("incomplete prototype does not hide conflicting bounds", compile_and_run(R"(
        int f(int (*p)[]); int f(int (*p)[2]); int f(int (*p)[3]);
        int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("definition replacement does not hide conflicting earlier bounds", compile_and_run(R"(
        int f(int (*p)[2]); int f(int (*p)[]) { return 0; } int f(int (*p)[3]);
        int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("sizeof incomplete extern array rejected", compile_and_run(R"(
        extern int a[]; int main(void) { return sizeof(a); }
    )").status == RunStatus::SemanticError);
    check("arithmetic on address of incomplete extern array rejected", compile_and_run(R"(
        extern int a[]; int main(void) { return (&a + 1) != &a; }
    )").status == RunStatus::SemanticError);
    check("sizeof element of incomplete extern array accepted", compile_and_run(R"(
        extern int a[]; int main(void) { return sizeof(a[0]) + 38; }
    )") == 42);
    check("repeated incomplete global declarations merge", compile_and_run(R"(
        extern int a[]; extern int a[2]; int a[2]={20,22}; int main(void) { return a[0]+a[1]; }
    )") == 42);
    check("sizeof structure member in file scope ICE", compile_and_run(R"(
        struct S { int x; char c; }; struct S s;
        static_assert(sizeof(s.x)==4); int a[sizeof(s.c)+1];
        int main(void) { return sizeof(a)+34; }
    )") == 42);
    check("sizeof nested and multidimensional members in block ICE", compile_and_run(R"(
        struct I { short n; }; struct S { struct I i; int a[2][3]; };
        int main(void) { struct S s; static_assert(sizeof(s.i.n)==2);
            static_assert(sizeof(s.a)==24); static_assert(sizeof(s.a[0])==12);
            int a[sizeof(s.a[0])]; return sizeof(a)-6; }
    )") == 42);
    check("sizeof member through null pointer cast in ICE", compile_and_run(R"(
        struct S { int x; int a[3]; };
        static_assert(sizeof(((struct S *)0)->x)==4);
        static_assert(sizeof(((struct S *)0)->a)==12);
        static_assert(sizeof(((struct S *)0)->a[0])==4);
        int main(void) { return 42; }
    )") == 42);
    check("sizeof member address in ICE", compile_and_run(R"(
        struct S { int x; int a[3]; }; struct S s;
        static_assert(sizeof(&s.x)==8); static_assert(sizeof(&s.a)==8);
        int main(void) { return 42; }
    )") == 42);
    check("sizeof address of bitfield in ICE rejected", compile_and_run(R"(
        struct S { unsigned int b:3; }; struct S s;
        static_assert(sizeof(&s.b)>0); int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("sizeof invalid float to pointer cast in ICE rejected", compile_and_run(R"(
        static_assert(sizeof((int *)1.5)>0); int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("sizeof union and pointer member access in ICE", compile_and_run(R"(
        union U { double d; char a[8]; }; struct S { union U u; };
        int main(void) { struct S s; struct S *p=&s;
            static_assert(sizeof(p->u.d)==8); static_assert(sizeof(p->u.a)==8); return 42; }
    )") == 42);
    check("sizeof flexible member element in ICE", compile_and_run(R"(
        struct S { int n; char a[]; }; int main(void) { struct S *p=0;
            static_assert(sizeof(p->a[0])==1); return 42; }
    )") == 42);
    check("sizeof flexible member in ICE rejected", compile_and_run(R"(
        struct S { int n; char a[]; }; int main(void) { struct S *p=0;
            static_assert(sizeof(p->a)>0); return 0; }
    )").status == RunStatus::ParseError);
    check("sizeof bitfield in ICE rejected", compile_and_run(R"(
        struct S { unsigned int b:3; }; int main(void) { struct S s;
            static_assert(sizeof(s.b)>0); return 0; }
    )").status == RunStatus::ParseError);
    check("sizeof promoted bitfield expression in ICE", compile_and_run(R"(
        struct S { unsigned int b:3; }; int main(void) { struct S s;
            static_assert(sizeof(s.b+0)==sizeof(int)); return 42; }
    )") == 42);
    check("unknown member in sizeof ICE rejected", compile_and_run(R"(
        struct S { int x; }; int main(void) { struct S s; static_assert(sizeof(s.y)>0); return 0; }
    )").status == RunStatus::ParseError);
    check("digraph brackets and braces", compile_and_run(R"(
        int main(void) <% int a<:2:> = <%20,22%>; return a<:0:>+a<:1:>; %>
    )") == 42);
    // ---- Sizeof ----
    std::cout << "\n-- Sizeof --\n";

    check("sizeof int", compile_and_run(R"(
            int main() {
                return sizeof(int);
            }
        )") == 4);

    check("sizeof char", compile_and_run(R"(
            int main() {
                return sizeof(char);
            }
        )") == 1);

    check("sizeof bool", compile_and_run(R"(
            int main() {
                return sizeof(bool);
            }
        )") == 1);

    check("sizeof pointer", compile_and_run(R"(
            int main() {
                return sizeof(int*);
            }
        )") == 8);

    check("sizeof variable", compile_and_run(R"(
            int main() {
                int x = 10;
                return sizeof(x);
            }
        )") == 4);

    check("sizeof char variable", compile_and_run(R"(
            int main() {
                char c = 'A';
                return sizeof(c);
            }
        )") == 1);

    check("sizeof in expression", compile_and_run(R"(
            int main() {
                int arr[10];
                return sizeof(int) * 10;
            }
        )") == 40);

    // ---- Unsigned ----
    std::cout << "\n-- Unsigned --\n";

    check("unsigned int basic", compile_and_run(R"(
            int main() {
                unsigned int x = 42;
                return x;
            }
        )") == 42);

    check("unsigned int arithmetic", compile_and_run(R"(
            int main() {
                unsigned int a = 10;
                unsigned int b = 3;
                return a + b;
            }
        )") == 13);

    check("unsigned int division", compile_and_run(R"(
            int main() {
                unsigned int a = 10;
                unsigned int b = 3;
                return a / b;
            }
        )") == 3);

    check("unsigned int modulo", compile_and_run(R"(
            int main() {
                unsigned int a = 10;
                unsigned int b = 3;
                return a % b;
            }
        )") == 1);

    check("unsigned int comparison", compile_and_run(R"(
            int main() {
                unsigned int a = 5;
                unsigned int b = 10;
                if (a < b) {
                    return 1;
                }
                return 0;
            }
        )") == 1);

    check("unsigned shorthand", compile_and_run(R"(
            int main() {
                unsigned x = 99;
                return x;
            }
        )") == 99);

    check("unsigned to signed assign", compile_and_run(R"(
            int main() {
                unsigned int u = 42;
                int s = u;
                return s;
            }
        )") == 42);

    check("signed to unsigned assign", compile_and_run(R"(
            int main() {
                int s = 42;
                unsigned int u = s;
                return u;
            }
        )") == 42);

    check("unsigned char", compile_and_run(R"(
            int main() {
                unsigned char c = 200;
                return c;
            }
        )") == 200);

    // ---- Short ----
    std::cout << "\n-- Short --\n";

    check("short basic", compile_and_run(R"(
            int main() {
                short x = 42;
                return x;
            }
        )") == 42);

    check("signed short basic", compile_and_run(R"(
            int main() {
                signed short x = -5;
                return x;
            }
        )") == -5);

    check("unsigned short basic", compile_and_run(R"(
            int main() {
                unsigned short x = 60000;
                return x;
            }
        )") == 60000);

    check("short shorthand", compile_and_run(R"(
            int main() {
                short x = 99;
                return x;
            }
        )") == 99);

    check("short int syntax", compile_and_run(R"(
            int main() {
                short int x = 1234;
                return x;
            }
        )") == 1234);

    check("unsigned short int syntax", compile_and_run(R"(
            int main() {
                unsigned short int x = 50000;
                return x;
            }
        )") == 50000);

    check("short arithmetic", compile_and_run(R"(
            int main() {
                short a = 10;
                short b = 3;
                return a + b;
            }
        )") == 13);

    check("unsigned short comparison", compile_and_run(R"(
            int main() {
                unsigned short a = 65000;
                unsigned short b = 1;
                if (a > b) {
                    return 1;
                }
                return 0;
            }
        )") == 1);

    check("short array", compile_and_run(R"(
            int main() {
                short arr[3];
                arr[0] = 10;
                arr[1] = 20;
                arr[2] = 30;
                return arr[0] + arr[1] + arr[2];
            }
        )") == 60);

    check("short struct field", compile_and_run(R"(
            struct Pair {
                short a;
                unsigned short b;
            };

            int main() {
                Pair p;
                p.a = 10;
                p.b = 20;
                return p.a + p.b;
            }
        )") == 30);

    check("cast to short", compile_and_run(R"(
            int main() {
                int x = 1000;
                short y = (short)x;
                return y;
            }
        )") == 1000);

    check("cast to unsigned short", compile_and_run(R"(
            int main() {
                int x = 50000;
                unsigned short y = (unsigned short)x;
                return y;
            }
        )") == 50000);

    // ---- Float ----
    std::cout << "\n-- Float --\n";

    check("float literal", compile_and_run(R"(
            int main() {
                float x = 1.0;
                return (int)x;
            }
        )") == 1);

    check("float add", compile_and_run(R"(
            int main() {
                float a = 1.5;
                float b = 2.5;
                return (int)(a + b);
            }
        )") == 4);

    check("float sub", compile_and_run(R"(
            int main() {
                float a = 10.0;
                float b = 3.0;
                return (int)(a - b);
            }
        )") == 7);

    check("float mul", compile_and_run(R"(
            int main() {
                float a = 3.0;
                float b = 4.0;
                return (int)(a * b);
            }
        )") == 12);

    check("float div", compile_and_run(R"(
            int main() {
                float a = 10.0;
                float b = 2.0;
                return (int)(a / b);
            }
        )") == 5);

    check("float negate", compile_and_run(R"(
            int main() {
                float a = 5.0;
                float b = -a;
                return (int)b;
            }
        )") == -5);

    check("float compare eq", compile_and_run(R"(
            int main() {
                float a = 1.5;
                float b = 1.5;
                if (a == b) { return 1; }
                return 0;
            }
        )") == 1);

    check("float compare ne", compile_and_run(R"(
            int main() {
                float a = 1.5;
                float b = 2.5;
                if (a != b) { return 1; }
                return 0;
            }
        )") == 1);

    check("float compare lt", compile_and_run(R"(
            int main() {
                float a = 1.0;
                float b = 2.0;
                if (a < b) { return 1; }
                return 0;
            }
        )") == 1);

    check("float compare gt", compile_and_run(R"(
            int main() {
                float a = 3.0;
                float b = 2.0;
                if (a > b) { return 1; }
                return 0;
            }
        )") == 1);

    check("float compare le", compile_and_run(R"(
            int main() {
                float a = 2.0;
                float b = 2.0;
                if (a <= b) { return 1; }
                return 0;
            }
        )") == 1);

    check("float compare ge", compile_and_run(R"(
            int main() {
                float a = 2.0;
                float b = 2.0;
                if (a >= b) { return 1; }
                return 0;
            }
        )") == 1);

    check("float cast int to float", compile_and_run(R"(
            int main() {
                int x = 7;
                float f = (float)x;
                return (int)f;
            }
        )") == 7);

    check("float cast float to int truncate", compile_and_run(R"(
            int main() {
                float f = 7.9;
                return (int)f;
            }
        )") == 7);

    check("float cast to bool true", compile_and_run(R"(
            int main() {
                float f = 1.5;
                bool b = (bool)f;
                if (b) { return 1; }
                return 0;
            }
        )") == 1);

    check("float cast to bool false", compile_and_run(R"(
            int main() {
                float f = 0.0;
                bool b = (bool)f;
                if (b) { return 1; }
                return 0;
            }
        )") == 0);

    check("float implicit int to float", compile_and_run(R"(
            int main() {
                int x = 3;
                float f = x;
                return (int)f;
            }
        )") == 3);

    check("float mixed add", compile_and_run(R"(
            int main() {
                int a = 2;
                float b = 3.5;
                float c = a + b;
                return (int)c;
            }
        )") == 5);

    check("float mixed compare", compile_and_run(R"(
            int main() {
                int a = 5;
                float b = 3.0;
                if (a > b) { return 1; }
                return 0;
            }
        )") == 1);

    check("float condition truthy", compile_and_run(R"(
            int main() {
                float f = 0.1;
                if (f) { return 1; }
                return 0;
            }
        )") == 1);

    check("float condition falsy", compile_and_run(R"(
            int main() {
                float f = 0.0;
                if (f) { return 1; }
                return 0;
            }
        )") == 0);

    check("float pre increment", compile_and_run(R"(
            int main() {
                float f = 1.0;
                ++f;
                return (int)f;
            }
        )") == 2);

    check("float post increment", compile_and_run(R"(
            int main() {
                float f = 1.0;
                float old = f++;
                return (int)old + (int)f;
            }
        )") == 3);

    check("float pre decrement", compile_and_run(R"(
            int main() {
                float f = 5.0;
                --f;
                return (int)f;
            }
        )") == 4);

    check("float function return", compile_and_run(R"(
            float half(float x) {
                return x / 2.0;
            }

            int main() {
                float r = half(10.0);
                return (int)r;
            }
        )") == 5);

    check("float function param conversion", compile_and_run(R"(
            float add_one(float x) {
                return x + 1.0;
            }

            int main() {
                int v = 4;
                float r = add_one(v);
                return (int)r;
            }
        )") == 5);

    check("float sizeof", compile_and_run(R"(
            int main() {
                return sizeof(float);
            }
        )") == 4);

    check("float ternary", compile_and_run(R"(
            int main() {
                float a = 1.0;
                float b = 2.0;
                float r = (a < b) ? a : b;
                return (int)r;
            }
        )") == 1);

    check("float global", compile_and_run(R"(
            float g = 10.0;

            int main() {
                g = g + 5.0;
                return (int)g;
            }
        )") == 15);

    check("float array", compile_and_run(R"(
            int main() {
                float arr[3];
                arr[0] = 1.0;
                arr[1] = 2.0;
                arr[2] = 3.0;
                return (int)(arr[0] + arr[1] + arr[2]);
            }
        )") == 6);

    check("float mod rejected", [&]() {
        auto code = compile_and_run(R"(
                int main() {
                    float a = 5.0;
                    float b = 2.0;
                    float c = a % b;
                    return 0;
                }
            )");
        return code.status == RunStatus::SemanticError;
    }());

    check("float switch rejected", [&]() {
        auto code = compile_and_run(R"(
                int main() {
                    float f = 1.0;
                    switch (f) {
                        case 1: return 1;
                    }
                    return 0;
                }
            )");
        return code.status == RunStatus::SemanticError;
    }());

    check("float dot literal", compile_and_run(R"(
            int main() {
                float f = .5;
                return (int)(f + f);
            }
        )") == 1);

    check("float trailing dot", compile_and_run(R"(
            int main() {
                float f = 3.;
                return (int)f;
            }
        )") == 3);

    check("float struct field", compile_and_run(R"(
            struct Vec2 {
                float x;
                float y;
            };

            int main() {
                Vec2 v;
                v.x = 3.0;
                v.y = 4.0;
                return (int)(v.x + v.y);
            }
        )") == 7);

    check("float compound assign", compile_and_run(R"(
            int main() {
                float f = 10.0;
                f += 5.0;
                f -= 3.0;
                f *= 2.0;
                f /= 4.0;
                return (int)f;
            }
        )") == 6);

    check("float div int by float", compile_and_run(R"(
            int main() {
                int a = 9;
                float b = 2.0;
                float c = a / b;
                return (int)c;
            }
        )") == 4);

    check("float div float by int", compile_and_run(R"(
            int main() {
                float a = 9.0;
                int b = 2;
                float c = a / b;
                return (int)c;
            }
        )") == 4);

    check("float global initialized from int", compile_and_run(R"(
            float g = 7;

            int main() {
                return (int)g;
            }
        )") == 7);

    check("float ternary int float", compile_and_run(R"(
            int main() {
                int a = 1;
                float b = 2.0;
                float c = 1 ? a : b;
                return (int)c;
            }
        )") == 1);

    check("float ternary float int", compile_and_run(R"(
            int main() {
                float a = 3.0;
                int b = 2;
                float c = 0 ? a : b;
                return (int)c;
            }
        )") == 2);

    check("float while condition", compile_and_run(R"(
            int main() {
                float f = 3.0;
                int count = 0;

                while (f) {
                    count = count + 1;
                    f = f - 1.0;
                }

                return count;
            }
        )") == 3);

    check("static float local", compile_and_run(R"(
            int next() {
                static float x = 0.0;
                x = x + 1.0;
                return (int)x;
            }

            int main() {
                next();
                next();
                return next();
            }
        )") == 3);

    check("float function param from float ternary", compile_and_run(R"(
            float id(float x) {
                return x;
            }

            int main() {
                int a = 1;
                float b = 2.0;
                float c = id(1 ? a : b);
                return (int)c;
            }
        )") == 1);

    // ---- Const ----
    std::cout << "\n-- Const --\n";

    check("const basic", compile_and_run(R"(
        int main() {
            const int x = 42;
            return x;
        }
    )") == 42);

    check("const in expression", compile_and_run(R"(
        int main() {
            const int a = 10;
            const int b = 20;
            return a + b;
        }
    )") == 30);

    check("const char", compile_and_run(R"(
        int main() {
            const char c = 65;
            return c;
        }
    )") == 65);

    check("const with cast", compile_and_run(R"(
        int main() {
            const int x = 1000;
            short y = (short)x;
            return y;
        }
    )") == 1000);

    check("const assign rejected", [&]() {
        auto code = compile_and_run(R"(
            int main() {
                const int x = 42;
                x = 10;
                return x;
            }
        )");
        return code.status == RunStatus::SemanticError;
    }());

    check("const increment rejected", [&]() {
        auto code = compile_and_run(R"(
            int main() {
                const int x = 42;
                x++;
                return x;
            }
        )");
        return code.status == RunStatus::SemanticError;
    }());

    check("const no init rejected", [&]() {
        auto code = compile_and_run(R"(
            int main() {
                const int x;
                return 0;
            }
        )");
        return code.status == RunStatus::SemanticError;
    }());

    check("const unsigned", compile_and_run(R"(
        int main() {
            const unsigned int x = 42;
            return x;
        }
    )") == 42);

    check("const short", compile_and_run(R"(
        int main() {
            const short x = 100;
            return x;
        }
    )") == 100);

    check("const pointer to int", compile_and_run(R"(
        int main() {
            int x = 10;
            const int* p = &x;
            return *p;
        }
    )") == 10);

    check("const pointer to int write rejected", [&]() {
        auto code = compile_and_run(R"(
            int main() {
                int x = 10;
                const int* p = &x;
                *p = 20;
                return x;
            }
        )");
        return code.status == RunStatus::SemanticError;
    }());

    check(
        "unsigned typedef retains signedness",
        compile_and_run("typedef unsigned int U; int main() { U x = -1; return x > 0; }") == 1
    );
    check(
        "const pointer typedef is not reassignable",
        compile_and_run("typedef int* P; int main() { int x = 1; const P p = &x; p = &x; return 0; }")
                .status == RunStatus::SemanticError
    );
    check(
        "pointer to const typedef remains reassignable",
        compile_and_run("typedef const int C; int main() { int x = 7; C* p = &x; p = &x; return *p; }") == 7
    );
    check(
        "pointer to const typedef rejects write",
        compile_and_run("typedef const int C; int main() { int x = 7; C* p = &x; *p = 2; return 0; }")
                .status == RunStatus::SemanticError
    );

    check(
        "pointer to const may be reassigned and incremented",
        compile_and_run(
            "int main() { int a[2]; a[1] = 42; const int* p = &a[0]; p = &a[0]; p++; return *p; }"
        ) == 42
    );
    check(
        "const pointer to const cannot be reassigned",
        compile_and_run("int main() { int x = 1; const int* const p = &x; p = &x; return 0; }").status ==
            RunStatus::SemanticError
    );

    check("int const pointer", compile_and_run(R"(
        int main() {
            int x = 10;
            int y = 20;
            int* const p = &x;
            return *p;
        }
    )") == 10);

    check("int const pointer reassign rejected", [&]() {
        auto code = compile_and_run(R"(
            int main() {
                int x = 10;
                int y = 20;
                int* const p = &x;
                p = &y;
                return *p;
            }
        )");
        return code.status == RunStatus::SemanticError;
    }());

    check("const pointer to int read", compile_and_run(R"(
        int main() {
            int x = 10;
            const int* p = &x;
            return *p;
        }
    )") == 10);

    check("const pointer to int write rejected", [&]() {
        auto code = compile_and_run(R"(
            int main() {
                int x = 10;
                const int* p = &x;
                *p = 20;
                return x;
            }
        )");
        return code.status == RunStatus::SemanticError;
    }());

    check("int pointer const read", compile_and_run(R"(
        int main() {
            int x = 10;
            int* const p = &x;
            return *p;
        }
    )") == 10);

    check("int pointer const reassign rejected", [&]() {
        auto code = compile_and_run(R"(
            int main() {
                int x = 10;
                int y = 20;
                int* const p = &x;
                p = &y;
                return *p;
            }
        )");
        return code.status == RunStatus::SemanticError;
    }());

    // ---- Cast ----
    std::cout << "\n-- Cast --\n";

    check("cast int to char", compile_and_run(R"(
        int main() {
            int x = 65;
            char c = (char)x;
            return c;
        }
    )") == 65);

    check("cast char to int", compile_and_run(R"(
        int main() {
            char c = 10;
            int x = (int)c;
            return x;
        }
    )") == 10);

    check("cast enum class to int", compile_and_run(R"(
        enum class Color {
            RED,
            GREEN,
            BLUE
        };

        int main() {
            Color c = Color::BLUE;
            int x = (int)c;
            return x;
        }
    )") == 2);

    check("cast int to enum class", compile_and_run(R"(
        enum class Color {
            RED,
            GREEN,
            BLUE
        };

        int main() {
            int x = 1;
            Color c = (Color)x;
            if (c == Color::GREEN) {
                return 1;
            }
            return 0;
        }
    )") == 1);

    check("cast int to bool", compile_and_run(R"(
        int main() {
            int x = 42;
            bool b = (bool)x;
            return b;
        }
    )") == 1);

    check("cast bool to int", compile_and_run(R"(
        int main() {
            bool b = true;
            int x = (int)b;
            return x;
        }
    )") == 1);

    check("cast in expression", compile_and_run(R"(
        int main() {
            char c = 10;
            return (int)c + 5;
        }
    )") == 15);

    cleanup_test_dir();

    return 0;
}