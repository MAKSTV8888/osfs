// Reference interpreter for the current OSVM bytecode. This is a test
// baseline for migration, not a 32-bit compatibility mode for the future OS.
#include <runtime/exec_context.h>
#include <runtime/image.h>
#include <runtime/linear_memory.h>
#include <runtime/types.h>
#include <shared/opcode.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>

namespace runtime {
    extern "C" void syscall_bridge(ExecContext* ctx, int32_t syscall_id);

    extern "C" void execute_internal(ExecContext* ctx) {
        using shared::vm::Opcode;
        auto& top = ctx->stack_top;
        auto* stack = ctx->stack;

        auto fail = [&](ErrorCode code) {
            ctx->error_code = static_cast<int32_t>(code);
        };
        auto need = [&](int n) {
            if (top - ctx->frames[ctx->frame_count - 1].stack_base >= n) {
                return true;
            }
            fail(ErrorCode::StackUnderflow);
            return false;
        };
        auto push = [&](int64_t value) {
            if (top >= static_cast<int32_t>(ctx->max_stack_size)) {
                fail(ErrorCode::StackOverflow);
                return false;
            }
            stack[top++] = value;
            return true;
        };
        auto low32 = [](int64_t value) {
            return std::bit_cast<int32_t>(static_cast<uint32_t>(value));
        };
        auto memory = [&](uint64_t address, uint32_t size) {
            if (!linear_memory::contains(ctx->memory, ctx->memory_size, address, size)) {
                fail(ErrorCode::InvalidLocalIndex);
                return false;
            }
            return true;
        };
        auto read = [&](uint64_t address, uint32_t size) {
            uint64_t value = 0;
            if (!linear_memory::read_le(ctx->memory, ctx->memory_size, address, size, value)) {
                fail(ErrorCode::InvalidLocalIndex);
            }
            return static_cast<uint32_t>(value);
        };
        auto write = [&](uint64_t address, uint32_t size, uint32_t value) {
            if (!linear_memory::write_le(ctx->memory, ctx->memory_size, address, size, value)) {
                fail(ErrorCode::InvalidLocalIndex);
            }
        };

        while (ctx->frame_count > 0 && !ctx->error_code) {
            Frame& frame = ctx->frames[ctx->frame_count - 1];
            if (frame.function_index >= ctx->function_count) {
                fail(ErrorCode::InvalidFunction);
                break;
            }
            const Function& function = ctx->functions[frame.function_index];
            if (!function.instructions || frame.instruction_pointer >= function.instruction_count) {
                fail(ErrorCode::InvalidBytecode);
                break;
            }
            const Instruction& instruction = function.instructions[frame.instruction_pointer++];
            const Opcode op = static_cast<Opcode>(instruction.opcode);
            const int64_t operand = instruction.operand;

            switch (op) {
            case Opcode::PUSH_CONST:
                push(operand);
                break;
            case Opcode::POP:
                if (need(1)) {
                    --top;
                }
                break;
            case Opcode::DUP:
                if (need(1)) {
                    push(stack[top - 1]);
                }
                break;
            case Opcode::SWAP:
                if (need(2)) {
                    std::swap(stack[top - 1], stack[top - 2]);
                }
                break;
            case Opcode::LOAD_GLOBAL:
            case Opcode::STORE_GLOBAL:
                if (operand < 0 || static_cast<uint64_t>(operand) >= MAX_GLOBALS) {
                    fail(ErrorCode::InvalidLocalIndex);
                    break;
                }
                if (op == Opcode::LOAD_GLOBAL) {
                    int64_t value = 0;
                    std::memcpy(
                        &value, reinterpret_cast<const uint8_t*>(ctx->globals) + operand * 8, sizeof(value)
                    );
                    push(value);
                }
                else if (need(1)) {
                    const int64_t value = stack[--top];
                    std::memcpy(
                        reinterpret_cast<uint8_t*>(ctx->globals) + operand * 8, &value, sizeof(value)
                    );
                }
                break;
            case Opcode::LOAD_GLOBAL_ADDR:
                if (operand < 0 || static_cast<uint64_t>(operand) >= MAX_GLOBALS ||
                    ctx->global_base == UINT64_MAX) {
                    fail(ErrorCode::InvalidLocalIndex);
                    break;
                }
                push(std::bit_cast<int64_t>(ctx->global_base + static_cast<uint64_t>(operand) * 8));
                break;

            case Opcode::BIT_NOT_32:
                if (need(1)) {
                    stack[top - 1] = std::bit_cast<int32_t>(~static_cast<uint32_t>(stack[top - 1]));
                }
                break;
            case Opcode::BIT_NOT_64:
                if (need(1)) {
                    stack[top - 1] = std::bit_cast<int64_t>(~std::bit_cast<uint64_t>(stack[top - 1]));
                }
                break;
            case Opcode::BIT_AND_32:
            case Opcode::BIT_OR_32:
            case Opcode::BIT_XOR_32:
            case Opcode::SHL_32:
            case Opcode::SHR_I32:
            case Opcode::SHR_U32:
            case Opcode::BIT_AND_64:
            case Opcode::BIT_OR_64:
            case Opcode::BIT_XOR_64:
            case Opcode::SHL_64:
            case Opcode::SHR_I64:
            case Opcode::SHR_U64: {
                if (!need(2)) {
                    break;
                }
                const int64_t b = stack[--top];
                const int64_t a = stack[top - 1];
                const bool wide = op == Opcode::BIT_AND_64 || op == Opcode::BIT_OR_64 ||
                                  op == Opcode::BIT_XOR_64 || op == Opcode::SHL_64 || op == Opcode::SHR_I64 ||
                                  op == Opcode::SHR_U64;
                const bool shift = op == Opcode::SHL_32 || op == Opcode::SHR_I32 || op == Opcode::SHR_U32 ||
                                   op == Opcode::SHL_64 || op == Opcode::SHR_I64 || op == Opcode::SHR_U64;
                if (shift && (b < 0 || static_cast<uint64_t>(b) >= (wide ? 64u : 32u))) {
                    fail(ErrorCode::InvalidBytecode);
                    break;
                }
                if (wide) {
                    const uint64_t ua = std::bit_cast<uint64_t>(a), ub = std::bit_cast<uint64_t>(b);
                    uint64_t result = 0;
                    switch (op) {
                    case Opcode::BIT_AND_64:
                        result = ua & ub;
                        break;
                    case Opcode::BIT_OR_64:
                        result = ua | ub;
                        break;
                    case Opcode::BIT_XOR_64:
                        result = ua ^ ub;
                        break;
                    case Opcode::SHL_64:
                        result = ua << b;
                        break;
                    case Opcode::SHR_U64:
                        result = ua >> b;
                        break;
                    case Opcode::SHR_I64:
                        result = std::bit_cast<uint64_t>(a >> b);
                        break;
                    default:
                        break;
                    }
                    stack[top - 1] = std::bit_cast<int64_t>(result);
                }
                else {
                    const uint32_t ua = static_cast<uint32_t>(a), ub = static_cast<uint32_t>(b);
                    uint32_t result = 0;
                    switch (op) {
                    case Opcode::BIT_AND_32:
                        result = ua & ub;
                        break;
                    case Opcode::BIT_OR_32:
                        result = ua | ub;
                        break;
                    case Opcode::BIT_XOR_32:
                        result = ua ^ ub;
                        break;
                    case Opcode::SHL_32:
                        result = ua << b;
                        break;
                    case Opcode::SHR_U32:
                        result = ua >> b;
                        break;
                    case Opcode::SHR_I32:
                        result = std::bit_cast<uint32_t>(std::bit_cast<int32_t>(ua) >> b);
                        break;
                    default:
                        break;
                    }
                    stack[top - 1] = std::bit_cast<int32_t>(result);
                }
                break;
            }

            case Opcode::ADD_I64:
            case Opcode::SUB_I64:
            case Opcode::MUL_I64:
            case Opcode::DIV_I64:
            case Opcode::MOD_I64:
            case Opcode::UDIV_I64:
            case Opcode::UMOD_I64:
            case Opcode::CMP_EQ_I64:
            case Opcode::CMP_NE_I64:
            case Opcode::CMP_LT_I64:
            case Opcode::CMP_GT_I64:
            case Opcode::CMP_LE_I64:
            case Opcode::CMP_GE_I64:
            case Opcode::UCMP_LT_I64:
            case Opcode::UCMP_GT_I64:
            case Opcode::UCMP_LE_I64:
            case Opcode::UCMP_GE_I64: {
                if (!need(2)) {
                    break;
                }
                const int64_t b = stack[--top];
                const int64_t a = stack[top - 1];
                const uint64_t ua = std::bit_cast<uint64_t>(a);
                const uint64_t ub = std::bit_cast<uint64_t>(b);
                switch (op) {
                case Opcode::ADD_I64:
                    stack[top - 1] = std::bit_cast<int64_t>(ua + ub);
                    break;
                case Opcode::SUB_I64:
                    stack[top - 1] = std::bit_cast<int64_t>(ua - ub);
                    break;
                case Opcode::MUL_I64:
                    stack[top - 1] = std::bit_cast<int64_t>(ua * ub);
                    break;
                case Opcode::DIV_I64:
                case Opcode::MOD_I64:
                    if (!b) {
                        fail(ErrorCode::DivisionByZero);
                        break;
                    }
                    if (a == std::numeric_limits<int64_t>::min() && b == -1) {
                        fail(ErrorCode::InvalidBytecode);
                        break;
                    }
                    stack[top - 1] = op == Opcode::DIV_I64 ? a / b : a % b;
                    break;
                case Opcode::UDIV_I64:
                case Opcode::UMOD_I64:
                    if (!ub) {
                        fail(ErrorCode::DivisionByZero);
                        break;
                    }
                    stack[top - 1] = std::bit_cast<int64_t>(op == Opcode::UDIV_I64 ? ua / ub : ua % ub);
                    break;
                case Opcode::CMP_EQ_I64:
                    stack[top - 1] = a == b;
                    break;
                case Opcode::CMP_NE_I64:
                    stack[top - 1] = a != b;
                    break;
                case Opcode::CMP_LT_I64:
                    stack[top - 1] = a < b;
                    break;
                case Opcode::CMP_GT_I64:
                    stack[top - 1] = a > b;
                    break;
                case Opcode::CMP_LE_I64:
                    stack[top - 1] = a <= b;
                    break;
                case Opcode::CMP_GE_I64:
                    stack[top - 1] = a >= b;
                    break;
                case Opcode::UCMP_LT_I64:
                    stack[top - 1] = ua < ub;
                    break;
                case Opcode::UCMP_GT_I64:
                    stack[top - 1] = ua > ub;
                    break;
                case Opcode::UCMP_LE_I64:
                    stack[top - 1] = ua <= ub;
                    break;
                case Opcode::UCMP_GE_I64:
                    stack[top - 1] = ua >= ub;
                    break;
                default:
                    break;
                }
                break;
            }
            case Opcode::ADD:
            case Opcode::SUB:
            case Opcode::MUL:
            case Opcode::DIV:
            case Opcode::MOD:
            case Opcode::UDIV:
            case Opcode::UMOD:
            case Opcode::CMP_EQ:
            case Opcode::CMP_NE:
            case Opcode::CMP_LT:
            case Opcode::CMP_GT:
            case Opcode::CMP_LE:
            case Opcode::CMP_GE:
            case Opcode::UCMP_LT:
            case Opcode::UCMP_GT:
            case Opcode::UCMP_LE:
            case Opcode::UCMP_GE:
            case Opcode::FADD:
            case Opcode::FSUB:
            case Opcode::FMUL:
            case Opcode::FDIV:
            case Opcode::FCMP_EQ:
            case Opcode::FCMP_NE:
            case Opcode::FCMP_LT:
            case Opcode::FCMP_GT:
            case Opcode::FCMP_LE:
            case Opcode::FCMP_GE: {
                if (!need(2)) {
                    break;
                }
                const int32_t b = low32(stack[--top]);
                const int32_t a = low32(stack[top - 1]);
                const uint32_t ua = std::bit_cast<uint32_t>(a), ub = std::bit_cast<uint32_t>(b);
                const float fa = std::bit_cast<float>(a), fb = std::bit_cast<float>(b);
                int32_t result = 0;
                switch (op) {
                case Opcode::ADD:
                    result = std::bit_cast<int32_t>(ua + ub);
                    break;
                case Opcode::SUB:
                    result = std::bit_cast<int32_t>(ua - ub);
                    break;
                case Opcode::MUL:
                    result = std::bit_cast<int32_t>(ua * ub);
                    break;
                case Opcode::DIV:
                case Opcode::MOD:
                    if (!b) {
                        fail(ErrorCode::DivisionByZero);
                        break;
                    }
                    if (a == std::numeric_limits<int32_t>::min() && b == -1) {
                        fail(ErrorCode::InvalidBytecode);
                        break;
                    }
                    result = op == Opcode::DIV ? a / b : a % b;
                    break;
                case Opcode::UDIV:
                case Opcode::UMOD:
                    if (!ub) {
                        fail(ErrorCode::DivisionByZero);
                        break;
                    }
                    result = std::bit_cast<int32_t>(op == Opcode::UDIV ? ua / ub : ua % ub);
                    break;
                case Opcode::CMP_EQ:
                    result = a == b;
                    break;
                case Opcode::CMP_NE:
                    result = a != b;
                    break;
                case Opcode::CMP_LT:
                    result = a < b;
                    break;
                case Opcode::CMP_GT:
                    result = a > b;
                    break;
                case Opcode::CMP_LE:
                    result = a <= b;
                    break;
                case Opcode::CMP_GE:
                    result = a >= b;
                    break;
                case Opcode::UCMP_LT:
                    result = ua < ub;
                    break;
                case Opcode::UCMP_GT:
                    result = ua > ub;
                    break;
                case Opcode::UCMP_LE:
                    result = ua <= ub;
                    break;
                case Opcode::UCMP_GE:
                    result = ua >= ub;
                    break;
                case Opcode::FADD:
                    result = std::bit_cast<int32_t>(fa + fb);
                    break;
                case Opcode::FSUB:
                    result = std::bit_cast<int32_t>(fa - fb);
                    break;
                case Opcode::FMUL:
                    result = std::bit_cast<int32_t>(fa * fb);
                    break;
                case Opcode::FDIV:
                    result = std::bit_cast<int32_t>(fa / fb);
                    break;
                case Opcode::FCMP_EQ:
                    result = fa == fb;
                    break;
                case Opcode::FCMP_NE:
                    result = fa != fb;
                    break;
                case Opcode::FCMP_LT:
                    result = fa < fb;
                    break;
                case Opcode::FCMP_GT:
                    result = fa > fb;
                    break;
                case Opcode::FCMP_LE:
                    result = fa <= fb;
                    break;
                case Opcode::FCMP_GE:
                    result = fa >= fb;
                    break;
                default:
                    break;
                }
                stack[top - 1] = result;
                break;
            }
            case Opcode::NEG_I64:
                if (need(1)) {
                    stack[top - 1] =
                        std::bit_cast<int64_t>(uint64_t{ 0 } - std::bit_cast<uint64_t>(stack[top - 1]));
                }
                break;
            case Opcode::I32_TO_I64:
                if (need(1)) {
                    stack[top - 1] = low32(stack[top - 1]);
                }
                break;
            case Opcode::U32_TO_I64:
                if (need(1)) {
                    stack[top - 1] = static_cast<uint32_t>(stack[top - 1]);
                }
                break;
            case Opcode::F64_ADD:
            case Opcode::F64_SUB:
            case Opcode::F64_MUL:
            case Opcode::F64_DIV:
            case Opcode::F64_CMP_EQ:
            case Opcode::F64_CMP_NE:
            case Opcode::F64_CMP_LT:
            case Opcode::F64_CMP_GT:
            case Opcode::F64_CMP_LE:
            case Opcode::F64_CMP_GE: {
                if (!need(2)) {
                    break;
                }
                const double b = std::bit_cast<double>(stack[--top]);
                const double a = std::bit_cast<double>(stack[top - 1]);
                switch (op) {
                case Opcode::F64_ADD:
                    stack[top - 1] = std::bit_cast<int64_t>(a + b);
                    break;
                case Opcode::F64_SUB:
                    stack[top - 1] = std::bit_cast<int64_t>(a - b);
                    break;
                case Opcode::F64_MUL:
                    stack[top - 1] = std::bit_cast<int64_t>(a * b);
                    break;
                case Opcode::F64_DIV:
                    stack[top - 1] = std::bit_cast<int64_t>(a / b);
                    break;
                case Opcode::F64_CMP_EQ:
                    stack[top - 1] = a == b;
                    break;
                case Opcode::F64_CMP_NE:
                    stack[top - 1] = a != b;
                    break;
                case Opcode::F64_CMP_LT:
                    stack[top - 1] = a < b;
                    break;
                case Opcode::F64_CMP_GT:
                    stack[top - 1] = a > b;
                    break;
                case Opcode::F64_CMP_LE:
                    stack[top - 1] = a <= b;
                    break;
                case Opcode::F64_CMP_GE:
                    stack[top - 1] = a >= b;
                    break;
                default:
                    break;
                }
                break;
            }
            case Opcode::F64_NEG:
                if (need(1)) {
                    stack[top - 1] = std::bit_cast<int64_t>(
                        std::bit_cast<uint64_t>(stack[top - 1]) ^ (uint64_t{ 1 } << 63)
                    );
                }
                break;
            case Opcode::I64_TO_F64:
                if (need(1)) {
                    stack[top - 1] = std::bit_cast<int64_t>(static_cast<double>(stack[top - 1]));
                }
                break;
            case Opcode::F64_TO_I64:
                if (need(1)) {
                    const double value = std::bit_cast<double>(stack[top - 1]);
                    stack[top - 1] = (!std::isfinite(value) || value >= 0x1p63 || value < -0x1p63)
                                         ? std::numeric_limits<int64_t>::min()
                                         : static_cast<int64_t>(value);
                }
                break;
            case Opcode::U64_TO_F64:
                if (need(1)) {
                    stack[top - 1] =
                        std::bit_cast<int64_t>(static_cast<double>(std::bit_cast<uint64_t>(stack[top - 1])));
                }
                break;
            case Opcode::F64_TO_U64:
                if (need(1)) {
                    const double value = std::bit_cast<double>(stack[top - 1]);
                    const uint64_t result = (!std::isfinite(value) || value < 0.0 || value >= 0x1p64)
                                                ? uint64_t{ 0 }
                                                : static_cast<uint64_t>(value);
                    stack[top - 1] = std::bit_cast<int64_t>(result);
                }
                break;
            case Opcode::I64_TO_F32:
                if (need(1)) {
                    stack[top - 1] = std::bit_cast<int32_t>(static_cast<float>(stack[top - 1]));
                }
                break;
            case Opcode::F32_TO_I64:
                if (need(1)) {
                    const float value = std::bit_cast<float>(static_cast<uint32_t>(stack[top - 1]));
                    stack[top - 1] = (!std::isfinite(value) || value >= 0x1p63f || value < -0x1p63f)
                                         ? std::numeric_limits<int64_t>::min()
                                         : static_cast<int64_t>(value);
                }
                break;
            case Opcode::U64_TO_F32:
                if (need(1)) {
                    stack[top - 1] =
                        std::bit_cast<int32_t>(static_cast<float>(std::bit_cast<uint64_t>(stack[top - 1])));
                }
                break;
            case Opcode::F32_TO_U64:
                if (need(1)) {
                    const float value = std::bit_cast<float>(static_cast<uint32_t>(stack[top - 1]));
                    const uint64_t result = (!std::isfinite(value) || value < 0.0f || value >= 0x1p64f)
                                                ? uint64_t{ 0 }
                                                : static_cast<uint64_t>(value);
                    stack[top - 1] = std::bit_cast<int64_t>(result);
                }
                break;
            case Opcode::F32_TO_F64:
                if (need(1)) {
                    stack[top - 1] = std::bit_cast<int64_t>(
                        static_cast<double>(std::bit_cast<float>(static_cast<uint32_t>(stack[top - 1])))
                    );
                }
                break;
            case Opcode::F64_TO_F32:
                if (need(1)) {
                    stack[top - 1] =
                        std::bit_cast<int32_t>(static_cast<float>(std::bit_cast<double>(stack[top - 1])));
                }
                break;
            case Opcode::NEG:
                if (need(1)) {
                    stack[top - 1] = std::bit_cast<int32_t>(0u - static_cast<uint32_t>(stack[top - 1]));
                }
                break;
            case Opcode::NOT:
                if (need(1)) {
                    stack[top - 1] = !stack[top - 1];
                }
                break;
            case Opcode::FNEG:
                if (need(1)) {
                    stack[top - 1] =
                        std::bit_cast<int32_t>(static_cast<uint32_t>(stack[top - 1]) ^ 0x80000000u);
                }
                break;
            case Opcode::I2F:
                if (need(1)) {
                    stack[top - 1] = std::bit_cast<int32_t>(static_cast<float>(low32(stack[top - 1])));
                }
                break;
            case Opcode::F2I:
                if (need(1)) {
                    const float value = std::bit_cast<float>(static_cast<uint32_t>(stack[top - 1]));
                    stack[top - 1] =
                        (!std::isfinite(value) || value >= 2147483648.0f || value < -2147483648.0f)
                            ? std::numeric_limits<int32_t>::min()
                            : static_cast<int32_t>(value);
                }
                break;
            case Opcode::JMP:
                if (operand < 0 || static_cast<uint64_t>(operand) >= function.instruction_count) {
                    fail(ErrorCode::InvalidBytecode);
                }
                else {
                    frame.instruction_pointer = static_cast<uint32_t>(operand);
                }
                break;
            case Opcode::JMP_IF_FALSE:
            case Opcode::JMP_IF_TRUE:
                if (need(1)) {
                    const bool value = stack[--top] != 0;
                    if (value == (op == Opcode::JMP_IF_TRUE)) {
                        if (operand < 0 || static_cast<uint64_t>(operand) >= function.instruction_count) {
                            fail(ErrorCode::InvalidBytecode);
                        }
                        else {
                            frame.instruction_pointer = static_cast<uint32_t>(operand);
                        }
                    }
                }
                break;
            case Opcode::CALL:
            case Opcode::CALL_INDIRECT: {
                int64_t target = operand;
                if (op == Opcode::CALL_INDIRECT) {
                    if (!need(1)) {
                        break;
                    }
                    const int64_t index = stack[--top];
                    if (index <= 0 || static_cast<uint64_t>(index) > ctx->function_count) {
                        fail(ErrorCode::InvalidFunction);
                        break;
                    }
                    target = index - 1;
                }
                if (target < 0 || static_cast<uint64_t>(target) >= ctx->function_count) {
                    fail(ErrorCode::InvalidFunction);
                    break;
                }
                const Function& callee = ctx->functions[target];
                if (static_cast<uint64_t>(callee.parameter_count) * 8 > callee.frame_size) {
                    fail(ErrorCode::InvalidBytecode);
                    break;
                }
                if (callee.parameter_count > static_cast<uint32_t>(top - frame.stack_base)) {
                    fail(ErrorCode::StackUnderflow);
                    break;
                }
                if (ctx->frame_count >= static_cast<int32_t>(ctx->max_call_depth) ||
                    callee.frame_size > ctx->sp || ctx->sp - callee.frame_size < ctx->heap_top) {
                    fail(ErrorCode::StackOverflow);
                    break;
                }
                const uint64_t base = ctx->sp - callee.frame_size;
                if (callee.frame_size && !memory(base, callee.frame_size)) {
                    break;
                }
                top -= static_cast<int32_t>(callee.parameter_count);
                Frame& next = ctx->frames[ctx->frame_count++];
                next = Frame{ static_cast<uint32_t>(target), 0, base, ctx->sp, top };
                ctx->sp = base;
                if (callee.frame_size) {
                    std::memset(ctx->memory + base, 0, callee.frame_size);
                }
                for (uint32_t i = 0; i < callee.parameter_count; ++i) {
                    if (!linear_memory::write_le(
                            ctx->memory,
                            ctx->memory_size,
                            base + uint64_t{ i } * 8,
                            8,
                            std::bit_cast<uint64_t>(stack[top + i])
                        )) {
                        fail(ErrorCode::InvalidLocalIndex);
                        break;
                    }
                }
                break;
            }
            case Opcode::RET: {
                const int64_t value = top > frame.stack_base ? stack[top - 1] : 0;
                top = frame.stack_base;
                ctx->sp = frame.saved_sp;
                if (--ctx->frame_count == 0) {
                    ctx->return_value = value;
                    ctx->exit_code = low32(value);
                    return;
                }
                push(value);
                break;
            }
            case Opcode::HALT:
                ctx->return_value = top > frame.stack_base ? stack[top - 1] : 0;
                ctx->exit_code = low32(ctx->return_value);
                return;
            case Opcode::SYSCALL:
                syscall_bridge(ctx, low32(operand));
                break;
            case Opcode::LOAD_STRING:
                if (operand < 0 || static_cast<uint64_t>(operand) >= ctx->string_count) {
                    fail(ErrorCode::InvalidLocalIndex);
                }
                else {
                    push(std::bit_cast<int64_t>(ctx->string_addresses[operand]));
                }
                break;
            case Opcode::LOAD_LOCAL_ADDR: {
                const uint64_t offset = static_cast<uint64_t>(operand);
                if (offset > UINT64_MAX - frame.base_pointer) {
                    fail(ErrorCode::InvalidLocalIndex);
                }
                else {
                    push(std::bit_cast<int64_t>(frame.base_pointer + offset));
                }
                break;
            }
            case Opcode::ALLOCA_64: {
                if (!need(1)) {
                    break;
                }
                const uint64_t size = std::bit_cast<uint64_t>(stack[--top]);
                if (!size) {
                    fail(ErrorCode::InvalidLocalIndex);
                    break;
                }
                if (size > UINT64_MAX - 7 || ctx->heap_top > UINT64_MAX - 7) {
                    fail(ErrorCode::StackOverflow);
                    break;
                }
                const uint64_t aligned_size = (size + 7) & ~uint64_t{ 7 };
                const uint64_t address = (ctx->heap_top + 7) & ~uint64_t{ 7 };
                if (address > ctx->memory_size || aligned_size > ctx->memory_size - address ||
                    address > ctx->sp || aligned_size > ctx->sp - address) {
                    fail(ErrorCode::StackOverflow);
                    break;
                }
                ctx->heap_top = address + aligned_size;
                push(std::bit_cast<int64_t>(address));
                break;
            }
            case Opcode::ALLOCA:
                if (need(1)) {
                    const int32_t size = low32(stack[--top]);
                    if (size <= 0) {
                        fail(ErrorCode::InvalidLocalIndex);
                        break;
                    }
                    const uint64_t aligned = (static_cast<uint64_t>(size) + 3) & ~uint64_t{ 3 };
                    if (ctx->heap_top > ctx->memory_size || aligned > ctx->memory_size - ctx->heap_top ||
                        ctx->heap_top > ctx->sp || aligned > ctx->sp - ctx->heap_top) {
                        fail(ErrorCode::StackOverflow);
                        break;
                    }
                    const uint64_t address = ctx->heap_top;
                    ctx->heap_top += aligned;
                    push(std::bit_cast<int64_t>(address));
                }
                break;
            case Opcode::LOAD_64: {
                if (!need(1)) {
                    break;
                }
                const uint64_t address = std::bit_cast<uint64_t>(stack[top - 1]);
                uint64_t value = 0;
                if (!linear_memory::read_le(ctx->memory, ctx->memory_size, address, 8, value)) {
                    fail(ErrorCode::InvalidLocalIndex);
                    break;
                }
                stack[top - 1] = std::bit_cast<int64_t>(value);
                break;
            }
            case Opcode::STORE_64: {
                if (!need(2)) {
                    break;
                }
                const uint64_t value = std::bit_cast<uint64_t>(stack[--top]);
                const uint64_t address = std::bit_cast<uint64_t>(stack[--top]);
                if (!linear_memory::write_le(ctx->memory, ctx->memory_size, address, 8, value)) {
                    fail(ErrorCode::InvalidLocalIndex);
                }
                break;
            }
            case Opcode::LOAD_8:
            case Opcode::LOAD_I8:
            case Opcode::LOAD_U8:
            case Opcode::LOAD_I16:
            case Opcode::LOAD_U16:
            case Opcode::LOAD_32: {
                if (!need(1)) {
                    break;
                }
                const uint32_t size =
                    op == Opcode::LOAD_32 ? 4 : (op == Opcode::LOAD_I16 || op == Opcode::LOAD_U16 ? 2 : 1);
                const uint64_t address = std::bit_cast<uint64_t>(stack[top - 1]);
                if (!memory(address, size)) {
                    break;
                }
                uint32_t value = read(address, size);
                if (op == Opcode::LOAD_I8 && (value & 0x80u)) {
                    value |= 0xffffff00u;
                }
                if (op == Opcode::LOAD_I16 && (value & 0x8000u)) {
                    value |= 0xffff0000u;
                }
                stack[top - 1] = std::bit_cast<int32_t>(value);
                break;
            }
            case Opcode::STORE_8:
            case Opcode::STORE_16:
            case Opcode::STORE_32: {
                if (!need(2)) {
                    break;
                }
                const uint32_t value = static_cast<uint32_t>(stack[--top]);
                const uint64_t address = std::bit_cast<uint64_t>(stack[--top]);
                const uint32_t size = op == Opcode::STORE_8 ? 1 : op == Opcode::STORE_16 ? 2 : 4;
                if (memory(address, size)) {
                    write(address, size, value);
                }
                break;
            }
            case Opcode::LOAD_LOCAL_32:
            case Opcode::STORE_LOCAL_32:
            case Opcode::INC_LOCAL: {
                if (op == Opcode::STORE_LOCAL_32 && !need(1)) {
                    break;
                }
                const uint64_t offset = static_cast<uint64_t>(operand);
                if (offset > UINT64_MAX - frame.base_pointer) {
                    fail(ErrorCode::InvalidLocalIndex);
                    break;
                }
                const uint64_t address = frame.base_pointer + offset;
                if (!memory(address, 4)) {
                    break;
                }
                if (op == Opcode::STORE_LOCAL_32) {
                    write(address, 4, static_cast<uint32_t>(stack[--top]));
                }
                else {
                    uint32_t value = read(address, 4);
                    if (op == Opcode::INC_LOCAL) {
                        ++value;
                        write(address, 4, value);
                    }
                    push(std::bit_cast<int32_t>(value));
                }
                break;
            }
            default:
                fail(ErrorCode::InvalidOpcode);
                break;
            }
        }
    }
} // namespace runtime
