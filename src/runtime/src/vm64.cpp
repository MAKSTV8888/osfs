#include <runtime/vm64.h>
#include <runtime/linear_memory.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

namespace runtime::vm64 {
    namespace {
        static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
        static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);

        struct Frame {
            uint32_t function_index;
            uint64_t ip;
            uint64_t base;
            uint64_t saved_sp;
            size_t stack_base;
        };

        int32_t signed32(Value value) {
            return std::bit_cast<int32_t>(static_cast<uint32_t>(value));
        }

        int64_t signed64(Value value) {
            return std::bit_cast<int64_t>(value);
        }

        Value extend32(uint32_t value) {
            return static_cast<Value>(static_cast<int64_t>(std::bit_cast<int32_t>(value)));
        }

        // Check after truncation: e.g. -0.5 converts to unsigned zero. The
        // exclusive power-of-two upper bound avoids rounding MAX to 2^N.
        bool float_to_integer(double input, bool is_signed, unsigned bits, Value& result) {
            if (!std::isfinite(input)) {
                return false;
            }
            const double truncated = std::trunc(input);
            const double limit = std::ldexp(1.0, static_cast<int>(bits - (is_signed ? 1 : 0)));
            if (truncated < (is_signed ? -limit : 0.0) || truncated >= limit) {
                return false;
            }
            if (is_signed) {
                const int64_t signed_value = static_cast<int64_t>(truncated);
                result = static_cast<Value>(signed_value);
            }
            else {
                result = static_cast<Value>(truncated);
            }
            return true;
        }
    } // namespace

    Result execute(const Program& program, std::span<uint8_t> memory, const Limits& limits) {
        if (program.functions.empty() || program.entry_function >= program.functions.size() ||
            program.required_heap_end < 8 || program.required_heap_end % 8 != 0 || limits.max_frames == 0 ||
            limits.heap_end < program.required_heap_end || limits.heap_end > memory.size()) {
            return { Error::InvalidProgram, 0 };
        }

        std::vector<Value> stack;
        std::vector<Frame> frames;
        uint64_t sp = static_cast<uint64_t>(memory.size()) & ~uint64_t{ 7 };
        uint64_t steps = 0;
        Error error = Error::None;

        auto fail = [&](Error value) {
            error = value;
        };
        auto push = [&](Value value) {
            if (stack.size() >= limits.max_values) {
                fail(Error::StackOverflow);
                return;
            }
            stack.push_back(value);
        };
        auto need = [&](size_t count) {
            if (stack.size() - frames.back().stack_base < count) {
                fail(Error::StackUnderflow);
                return false;
            }
            return true;
        };
        auto valid_address = [&](Address address, uint64_t width) {
            // Null is not a valid dereference, even if host memory starts there.
            if (address == 0 || !linear_memory::contains(memory.data(), memory.size(), address, width)) {
                fail(Error::InvalidMemory);
                return false;
            }
            return true;
        };
        auto enter = [&](uint32_t index) {
            if (index >= program.functions.size()) {
                fail(Error::InvalidFunction);
                return;
            }
            const Function& callee = program.functions[index];
            if (callee.parameter_count > stack.size()) {
                fail(Error::StackUnderflow);
                return;
            }
            if (frames.size() >= limits.max_frames) {
                fail(Error::StackOverflow);
                return;
            }
            const uint64_t param_bytes = static_cast<uint64_t>(callee.parameter_count) * 8;
            if (callee.frame_size % 8 || callee.frame_size < param_bytes || callee.instructions.empty()) {
                fail(Error::InvalidProgram);
                return;
            }
            if (callee.frame_size > sp || sp - callee.frame_size < limits.heap_end) {
                fail(Error::StackOverflow);
                return;
            }
            const uint64_t base = sp - callee.frame_size;
            if (callee.frame_size && !valid_address(base, callee.frame_size)) {
                return;
            }
            const size_t stack_base = stack.size() - callee.parameter_count;
            frames.push_back({ index, 0, base, sp, stack_base });
            sp = base;
            if (callee.frame_size) {
                std::memset(
                    memory.data() + static_cast<size_t>(base), 0, static_cast<size_t>(callee.frame_size)
                );
            }
            for (uint32_t i = 0; i < callee.parameter_count; ++i) {
                if (!linear_memory::write_le(
                        memory.data(), memory.size(), base + uint64_t{ i } * 8, 8, stack[stack_base + i]
                    )) {
                    fail(Error::InvalidMemory);
                    return;
                }
            }
            stack.resize(stack_base);
        };

        if (program.functions[program.entry_function].parameter_count != 0) {
            return { Error::InvalidProgram, 0 };
        }
        enter(program.entry_function);

        while (error == Error::None && !frames.empty()) {
            if (limits.max_steps && steps >= limits.max_steps) {
                fail(Error::StepLimit);
                break;
            }
            ++steps;
            Frame& frame = frames.back();
            const Function& function = program.functions[frame.function_index];
            if (frame.ip >= function.instructions.size()) {
                fail(Error::InvalidInstruction);
                break;
            }
            const Instruction instruction = function.instructions[static_cast<size_t>(frame.ip++)];
            const Opcode op = instruction.opcode;
            const int32_t operand = instruction.operand;

            switch (op) {
            case Opcode::PUSH_I32:
                push(static_cast<Value>(static_cast<int64_t>(operand)));
                break;
            case Opcode::PUSH_U32:
                push(static_cast<uint32_t>(operand));
                break;
            case Opcode::PUSH_POOL64:
                if (operand < 0 || static_cast<size_t>(operand) >= program.constants.size()) {
                    fail(Error::InvalidConstant);
                }
                else {
                    push(program.constants[static_cast<size_t>(operand)]);
                }
                break;
            case Opcode::POP:
                if (need(1)) {
                    stack.pop_back();
                }
                break;
            case Opcode::DUP:
                if (need(1)) {
                    push(stack.back());
                }
                break;
            case Opcode::SWAP:
                if (need(2)) {
                    Value temp = stack.back();
                    stack.back() = stack[stack.size() - 2];
                    stack[stack.size() - 2] = temp;
                }
                break;
            case Opcode::NOT:
                if (need(1)) {
                    stack.back() = stack.back() == 0;
                }
                break;
            case Opcode::BIT_NOT_I32:
            case Opcode::BIT_NOT_U32:
            case Opcode::BIT_NOT_64:
                if (need(1)) {
                    if (op == Opcode::BIT_NOT_64) {
                        stack.back() = ~stack.back();
                    }
                    else {
                        const uint32_t bits = ~static_cast<uint32_t>(stack.back());
                        stack.back() = op == Opcode::BIT_NOT_I32 ? extend32(bits) : bits;
                    }
                }
                break;
            case Opcode::BIT_AND_I32:
            case Opcode::BIT_OR_I32:
            case Opcode::BIT_XOR_I32:
            case Opcode::BIT_AND_U32:
            case Opcode::BIT_OR_U32:
            case Opcode::BIT_XOR_U32:
            case Opcode::BIT_AND_64:
            case Opcode::BIT_OR_64:
            case Opcode::BIT_XOR_64:
            case Opcode::SHL_I32:
            case Opcode::SHL_U32:
            case Opcode::SHR_I32:
            case Opcode::SHR_U32:
            case Opcode::SHL_64:
            case Opcode::SHR_I64:
            case Opcode::SHR_U64: {
                if (!need(2)) {
                    break;
                }
                const Value b = stack.back();
                stack.pop_back();
                const Value a = stack.back();
                const uint32_t x = static_cast<uint32_t>(a), y = static_cast<uint32_t>(b);
                Value result = 0;
                switch (op) {
                case Opcode::BIT_AND_I32:
                    result = extend32(x & y);
                    break;
                case Opcode::BIT_OR_I32:
                    result = extend32(x | y);
                    break;
                case Opcode::BIT_XOR_I32:
                    result = extend32(x ^ y);
                    break;
                case Opcode::BIT_AND_U32:
                    result = x & y;
                    break;
                case Opcode::BIT_OR_U32:
                    result = x | y;
                    break;
                case Opcode::BIT_XOR_U32:
                    result = x ^ y;
                    break;
                case Opcode::BIT_AND_64:
                    result = a & b;
                    break;
                case Opcode::BIT_OR_64:
                    result = a | b;
                    break;
                case Opcode::BIT_XOR_64:
                    result = a ^ b;
                    break;
                case Opcode::SHL_I32:
                case Opcode::SHL_U32:
                case Opcode::SHR_I32:
                case Opcode::SHR_U32:
                    if (b >= 32) {
                        fail(Error::InvalidShift);
                        break;
                    }
                    if (op == Opcode::SHL_I32) {
                        result = extend32(x << b);
                    }
                    else if (op == Opcode::SHL_U32) {
                        result = x << b;
                    }
                    else if (op == Opcode::SHR_U32) {
                        result = x >> b;
                    }
                    else {
                        // Explicit sign fill avoids relying on host signed shifts.
                        const uint32_t fill = (x & 0x80000000u) && b ? (~uint32_t{ 0 } << (32 - b)) : 0;
                        result = extend32((x >> b) | fill);
                    }
                    break;
                case Opcode::SHL_64:
                case Opcode::SHR_I64:
                case Opcode::SHR_U64:
                    if (b >= 64) {
                        fail(Error::InvalidShift);
                        break;
                    }
                    if (op == Opcode::SHL_64) {
                        result = a << b;
                    }
                    else if (op == Opcode::SHR_U64) {
                        result = a >> b;
                    }
                    else {
                        const uint64_t fill =
                            (a & 0x8000000000000000ULL) && b ? (~uint64_t{ 0 } << (64 - b)) : 0;
                        result = (a >> b) | fill;
                    }
                    break;
                default:
                    fail(Error::InvalidInstruction);
                    break;
                }
                if (error == Error::None) {
                    stack.back() = result;
                }
                break;
            }
            case Opcode::ADD_I32:
            case Opcode::SUB_I32:
            case Opcode::MUL_I32:
            case Opcode::DIV_I32:
            case Opcode::MOD_I32:
            case Opcode::ADD_U32:
            case Opcode::SUB_U32:
            case Opcode::MUL_U32:
            case Opcode::DIV_U32:
            case Opcode::MOD_U32:
            case Opcode::ADD_I64:
            case Opcode::SUB_I64:
            case Opcode::MUL_I64:
            case Opcode::DIV_I64:
            case Opcode::MOD_I64:
            case Opcode::DIV_U64:
            case Opcode::MOD_U64:
            case Opcode::CMP_EQ:
            case Opcode::CMP_NE:
            case Opcode::CMP_LT_I32:
            case Opcode::CMP_LT_U32:
            case Opcode::CMP_LT_I64:
            case Opcode::CMP_LT_U64:
            case Opcode::ADD_F32:
            case Opcode::SUB_F32:
            case Opcode::MUL_F32:
            case Opcode::DIV_F32:
            case Opcode::CMP_EQ_F32:
            case Opcode::CMP_NE_F32:
            case Opcode::CMP_LT_F32:
            case Opcode::CMP_LE_F32:
            case Opcode::ADD_F64:
            case Opcode::SUB_F64:
            case Opcode::MUL_F64:
            case Opcode::DIV_F64:
            case Opcode::CMP_EQ_F64:
            case Opcode::CMP_NE_F64:
            case Opcode::CMP_LT_F64:
            case Opcode::CMP_LE_F64: {
                if (!need(2)) {
                    break;
                }
                const Value b = stack.back();
                stack.pop_back();
                const Value a = stack.back();
                const uint32_t ua = static_cast<uint32_t>(a), ub = static_cast<uint32_t>(b);
                Value result = 0;
                switch (op) {
                case Opcode::ADD_I32:
                    result = extend32(ua + ub);
                    break;
                case Opcode::SUB_I32:
                    result = extend32(ua - ub);
                    break;
                case Opcode::MUL_I32:
                    result = extend32(ua * ub);
                    break;
                case Opcode::ADD_U32:
                    result = ua + ub;
                    break;
                case Opcode::SUB_U32:
                    result = ua - ub;
                    break;
                case Opcode::MUL_U32:
                    result = ua * ub;
                    break;
                case Opcode::DIV_I32:
                case Opcode::MOD_I32: {
                    int32_t x = signed32(a), y = signed32(b);
                    if (y == 0) {
                        fail(Error::DivisionByZero);
                        break;
                    }
                    if (x == std::numeric_limits<int32_t>::min() && y == -1) {
                        fail(Error::DivisionOverflow);
                        break;
                    }
                    result = static_cast<Value>(static_cast<int64_t>(op == Opcode::DIV_I32 ? x / y : x % y));
                    break;
                }
                case Opcode::DIV_U32:
                case Opcode::MOD_U32:
                    if (!ub) {
                        fail(Error::DivisionByZero);
                        break;
                    }
                    result = op == Opcode::DIV_U32 ? ua / ub : ua % ub;
                    break;
                case Opcode::ADD_I64:
                    result = a + b;
                    break;
                case Opcode::SUB_I64:
                    result = a - b;
                    break;
                case Opcode::MUL_I64:
                    result = a * b;
                    break;
                case Opcode::DIV_I64:
                case Opcode::MOD_I64: {
                    int64_t x = signed64(a), y = signed64(b);
                    if (y == 0) {
                        fail(Error::DivisionByZero);
                        break;
                    }
                    if (x == std::numeric_limits<int64_t>::min() && y == -1) {
                        fail(Error::DivisionOverflow);
                        break;
                    }
                    result = static_cast<Value>(op == Opcode::DIV_I64 ? x / y : x % y);
                    break;
                }
                case Opcode::DIV_U64:
                case Opcode::MOD_U64:
                    if (!b) {
                        fail(Error::DivisionByZero);
                        break;
                    }
                    result = op == Opcode::DIV_U64 ? a / b : a % b;
                    break;
                case Opcode::CMP_EQ:
                    result = a == b;
                    break;
                case Opcode::CMP_NE:
                    result = a != b;
                    break;
                case Opcode::CMP_LT_I32:
                    result = signed32(a) < signed32(b);
                    break;
                case Opcode::CMP_LT_U32:
                    result = ua < ub;
                    break;
                case Opcode::CMP_LT_I64:
                    result = signed64(a) < signed64(b);
                    break;
                case Opcode::CMP_LT_U64:
                    result = a < b;
                    break;
                case Opcode::ADD_F32:
                    result = std::bit_cast<uint32_t>(std::bit_cast<float>(ua) + std::bit_cast<float>(ub));
                    break;
                case Opcode::SUB_F32:
                    result = std::bit_cast<uint32_t>(std::bit_cast<float>(ua) - std::bit_cast<float>(ub));
                    break;
                case Opcode::MUL_F32:
                    result = std::bit_cast<uint32_t>(std::bit_cast<float>(ua) * std::bit_cast<float>(ub));
                    break;
                case Opcode::DIV_F32:
                    result = std::bit_cast<uint32_t>(std::bit_cast<float>(ua) / std::bit_cast<float>(ub));
                    break;
                case Opcode::CMP_EQ_F32:
                    result = std::bit_cast<float>(ua) == std::bit_cast<float>(ub);
                    break;
                case Opcode::CMP_NE_F32:
                    result = std::bit_cast<float>(ua) != std::bit_cast<float>(ub);
                    break;
                case Opcode::CMP_LT_F32:
                    result = std::bit_cast<float>(ua) < std::bit_cast<float>(ub);
                    break;
                case Opcode::CMP_LE_F32:
                    result = std::bit_cast<float>(ua) <= std::bit_cast<float>(ub);
                    break;
                case Opcode::ADD_F64:
                    result = std::bit_cast<Value>(std::bit_cast<double>(a) + std::bit_cast<double>(b));
                    break;
                case Opcode::SUB_F64:
                    result = std::bit_cast<Value>(std::bit_cast<double>(a) - std::bit_cast<double>(b));
                    break;
                case Opcode::MUL_F64:
                    result = std::bit_cast<Value>(std::bit_cast<double>(a) * std::bit_cast<double>(b));
                    break;
                case Opcode::DIV_F64:
                    result = std::bit_cast<Value>(std::bit_cast<double>(a) / std::bit_cast<double>(b));
                    break;
                case Opcode::CMP_EQ_F64:
                    result = std::bit_cast<double>(a) == std::bit_cast<double>(b);
                    break;
                case Opcode::CMP_NE_F64:
                    result = std::bit_cast<double>(a) != std::bit_cast<double>(b);
                    break;
                case Opcode::CMP_LT_F64:
                    result = std::bit_cast<double>(a) < std::bit_cast<double>(b);
                    break;
                case Opcode::CMP_LE_F64:
                    result = std::bit_cast<double>(a) <= std::bit_cast<double>(b);
                    break;
                default:
                    fail(Error::InvalidInstruction);
                    break;
                }
                stack.back() = result;
                break;
            }
            case Opcode::I32_TO_F32:
            case Opcode::U32_TO_F32:
            case Opcode::I64_TO_F32:
            case Opcode::U64_TO_F32:
            case Opcode::I32_TO_F64:
            case Opcode::U32_TO_F64:
            case Opcode::I64_TO_F64:
            case Opcode::U64_TO_F64: {
                if (!need(1)) {
                    break;
                }
                const Value input = stack.back();
                switch (op) {
                case Opcode::I32_TO_F32:
                    stack.back() = std::bit_cast<uint32_t>(static_cast<float>(signed32(input)));
                    break;
                case Opcode::U32_TO_F32:
                    stack.back() = std::bit_cast<uint32_t>(static_cast<float>(static_cast<uint32_t>(input)));
                    break;
                case Opcode::I64_TO_F32:
                    stack.back() = std::bit_cast<uint32_t>(static_cast<float>(signed64(input)));
                    break;
                case Opcode::U64_TO_F32:
                    stack.back() = std::bit_cast<uint32_t>(static_cast<float>(input));
                    break;
                case Opcode::I32_TO_F64:
                    stack.back() = std::bit_cast<Value>(static_cast<double>(signed32(input)));
                    break;
                case Opcode::U32_TO_F64:
                    stack.back() = std::bit_cast<Value>(static_cast<double>(static_cast<uint32_t>(input)));
                    break;
                case Opcode::I64_TO_F64:
                    stack.back() = std::bit_cast<Value>(static_cast<double>(signed64(input)));
                    break;
                case Opcode::U64_TO_F64:
                    stack.back() = std::bit_cast<Value>(static_cast<double>(input));
                    break;
                default:
                    fail(Error::InvalidInstruction);
                    break;
                }
                break;
            }
            case Opcode::F32_TO_I32:
            case Opcode::F32_TO_U32:
            case Opcode::F32_TO_I64:
            case Opcode::F32_TO_U64:
            case Opcode::F64_TO_I32:
            case Opcode::F64_TO_U32:
            case Opcode::F64_TO_I64:
            case Opcode::F64_TO_U64: {
                if (!need(1)) {
                    break;
                }
                const bool f32 = op == Opcode::F32_TO_I32 || op == Opcode::F32_TO_U32 ||
                                 op == Opcode::F32_TO_I64 || op == Opcode::F32_TO_U64;
                const bool is_signed = op == Opcode::F32_TO_I32 || op == Opcode::F32_TO_I64 ||
                                       op == Opcode::F64_TO_I32 || op == Opcode::F64_TO_I64;
                const bool i32 = op == Opcode::F32_TO_I32 || op == Opcode::F32_TO_U32 ||
                                 op == Opcode::F64_TO_I32 || op == Opcode::F64_TO_U32;
                const double input =
                    f32 ? static_cast<double>(std::bit_cast<float>(static_cast<uint32_t>(stack.back())))
                        : std::bit_cast<double>(stack.back());
                Value converted = 0;
                if (!float_to_integer(input, is_signed, i32 ? 32 : 64, converted)) {
                    fail(Error::InvalidConversion);
                }
                else {
                    stack.back() = converted;
                }
                break;
            }
            case Opcode::JMP:
            case Opcode::JMP_IF_FALSE:
            case Opcode::JMP_IF_TRUE: {
                bool take = true;
                if (op != Opcode::JMP) {
                    if (!need(1)) {
                        break;
                    }
                    const bool condition = stack.back() != 0;
                    stack.pop_back();
                    take = condition == (op == Opcode::JMP_IF_TRUE);
                }
                if (take) {
                    if (operand < 0 || static_cast<size_t>(operand) >= function.instructions.size()) {
                        fail(Error::InvalidJump);
                    }
                    else {
                        frame.ip = static_cast<uint32_t>(operand);
                    }
                }
                break;
            }
            case Opcode::FUNCTION_ADDR:
                if (operand < 0 || static_cast<size_t>(operand) >= program.functions.size()) {
                    fail(Error::InvalidFunction);
                }
                else {
                    push(static_cast<Value>(static_cast<uint32_t>(operand)) + 1);
                }
                break;
            case Opcode::CALL:
            case Opcode::CALL_INDIRECT: {
                Value index = static_cast<uint32_t>(operand);
                if (op == Opcode::CALL_INDIRECT) {
                    if (!need(1)) {
                        break;
                    }
                    const Value function_pointer = stack.back();
                    stack.pop_back();
                    if (function_pointer == 0) {
                        fail(Error::InvalidFunction);
                        break;
                    }
                    index = function_pointer - 1;
                }
                if (index >= program.functions.size()) {
                    fail(Error::InvalidFunction);
                    break;
                }
                if (program.functions[static_cast<size_t>(index)].parameter_count >
                    stack.size() - frame.stack_base) {
                    fail(Error::StackUnderflow);
                    break;
                }
                enter(static_cast<uint32_t>(index));
                break;
            }
            case Opcode::RET: {
                if (!need(1)) {
                    break;
                }
                const Value value = stack.back();
                const size_t base = frame.stack_base;
                sp = frame.saved_sp;
                frames.pop_back();
                stack.resize(base);
                if (frames.empty()) {
                    return { Error::None, value };
                }
                push(value);
                break;
            }
            case Opcode::HALT:
                if (need(1)) {
                    return { Error::None, stack.back() };
                }
                break;
            case Opcode::LOCAL_ADDR:
                if (operand < 0 || static_cast<uint64_t>(operand) > function.frame_size) {
                    fail(Error::InvalidMemory);
                }
                else {
                    push(frame.base + static_cast<uint32_t>(operand));
                }
                break;
            case Opcode::LOAD_I8:
            case Opcode::LOAD_U8:
            case Opcode::LOAD_I16:
            case Opcode::LOAD_U16:
            case Opcode::LOAD_I32:
            case Opcode::LOAD_U32:
            case Opcode::LOAD_64: {
                if (!need(1)) {
                    break;
                }
                const uint32_t width =
                    op == Opcode::LOAD_64
                        ? 8
                        : (op == Opcode::LOAD_I32 || op == Opcode::LOAD_U32
                               ? 4
                               : (op == Opcode::LOAD_I16 || op == Opcode::LOAD_U16 ? 2 : 1));
                const Address address = stack.back();
                if (!valid_address(address, width)) {
                    break;
                }
                uint64_t value = 0;
                if (!linear_memory::read_le(memory.data(), memory.size(), address, width, value)) {
                    fail(Error::InvalidMemory);
                    break;
                }
                if (op == Opcode::LOAD_I8 && (value & 0x80)) {
                    value |= ~uint64_t{ 0xff };
                }
                if (op == Opcode::LOAD_I16 && (value & 0x8000)) {
                    value |= ~uint64_t{ 0xffff };
                }
                if (op == Opcode::LOAD_I32) {
                    value = extend32(static_cast<uint32_t>(value));
                }
                stack.back() = value;
                break;
            }
            case Opcode::STORE_8:
            case Opcode::STORE_16:
            case Opcode::STORE_32:
            case Opcode::STORE_64: {
                if (!need(2)) {
                    break;
                }
                const Value value = stack.back();
                stack.pop_back();
                const Address address = stack.back();
                stack.pop_back();
                const uint32_t width = op == Opcode::STORE_8    ? 1
                                       : op == Opcode::STORE_16 ? 2
                                       : op == Opcode::STORE_32 ? 4
                                                                : 8;
                if (valid_address(address, width) &&
                    !linear_memory::write_le(memory.data(), memory.size(), address, width, value)) {
                    fail(Error::InvalidMemory);
                }
                break;
            }
            default:
                fail(Error::InvalidInstruction);
                break;
            }
        }
        return { error == Error::None ? Error::InvalidProgram : error, 0 };
    }
} // namespace runtime::vm64
