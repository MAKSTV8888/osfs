#include <runtime/api.h>
#include <runtime/vm.h>
#include <runtime/exec_context.h>
#include <runtime/image.h>
#include <shared/opcode.h>

#include <bit>
#include <vector>
#include <cstring>
#include <memory>
#include <limits>

static_assert(sizeof(int64_t) == 8);
static_assert(sizeof(runtime::Frame) == 32);
static_assert(offsetof(runtime::Frame, base_pointer) == 8);
static_assert(offsetof(runtime::Frame, saved_sp) == 16);
static_assert(offsetof(runtime::Frame, stack_base) == 24);
static_assert(sizeof(runtime::Function) == 24);
static_assert(offsetof(runtime::Function, instructions) == 0);
static_assert(offsetof(runtime::Function, instruction_count) == 8);
static_assert(offsetof(runtime::Function, parameter_count) == 12);
static_assert(offsetof(runtime::Function, frame_size) == 16);
static_assert(sizeof(runtime::Instruction) == 9);
static_assert(offsetof(runtime::Instruction, operand) == 1);
static_assert(static_cast<int>(shared::vm::Opcode::ADD_I64) == 61);
static_assert(static_cast<int>(shared::vm::Opcode::SUB_I64) == 62);
static_assert(static_cast<int>(shared::vm::Opcode::MUL_I64) == 63);
static_assert(static_cast<int>(shared::vm::Opcode::CMP_LT_I64) == 64);
static_assert(static_cast<int>(shared::vm::Opcode::LOAD_64) == 65);
static_assert(static_cast<int>(shared::vm::Opcode::STORE_64) == 66);
static_assert(static_cast<int>(shared::vm::Opcode::DIV_I64) == 67);
static_assert(static_cast<int>(shared::vm::Opcode::MOD_I64) == 68);
static_assert(static_cast<int>(shared::vm::Opcode::UDIV_I64) == 69);
static_assert(static_cast<int>(shared::vm::Opcode::UMOD_I64) == 70);
static_assert(static_cast<int>(shared::vm::Opcode::NEG_I64) == 71);
static_assert(static_cast<int>(shared::vm::Opcode::CMP_EQ_I64) == 72);
static_assert(static_cast<int>(shared::vm::Opcode::CMP_NE_I64) == 73);
static_assert(static_cast<int>(shared::vm::Opcode::CMP_GT_I64) == 74);
static_assert(static_cast<int>(shared::vm::Opcode::CMP_LE_I64) == 75);
static_assert(static_cast<int>(shared::vm::Opcode::CMP_GE_I64) == 76);
static_assert(static_cast<int>(shared::vm::Opcode::UCMP_LT_I64) == 77);
static_assert(static_cast<int>(shared::vm::Opcode::UCMP_GT_I64) == 78);
static_assert(static_cast<int>(shared::vm::Opcode::UCMP_LE_I64) == 79);
static_assert(static_cast<int>(shared::vm::Opcode::UCMP_GE_I64) == 80);
static_assert(static_cast<int>(shared::vm::Opcode::I32_TO_I64) == 81);
static_assert(static_cast<int>(shared::vm::Opcode::U32_TO_I64) == 82);
static_assert(static_cast<int>(shared::vm::Opcode::F64_ADD) == 83);
static_assert(static_cast<int>(shared::vm::Opcode::F64_SUB) == 84);
static_assert(static_cast<int>(shared::vm::Opcode::F64_MUL) == 85);
static_assert(static_cast<int>(shared::vm::Opcode::F64_DIV) == 86);
static_assert(static_cast<int>(shared::vm::Opcode::F64_NEG) == 87);
static_assert(static_cast<int>(shared::vm::Opcode::F64_CMP_EQ) == 88);
static_assert(static_cast<int>(shared::vm::Opcode::F64_CMP_NE) == 89);
static_assert(static_cast<int>(shared::vm::Opcode::F64_CMP_LT) == 90);
static_assert(static_cast<int>(shared::vm::Opcode::F64_CMP_GT) == 91);
static_assert(static_cast<int>(shared::vm::Opcode::F64_CMP_LE) == 92);
static_assert(static_cast<int>(shared::vm::Opcode::F64_CMP_GE) == 93);
static_assert(static_cast<int>(shared::vm::Opcode::I64_TO_F64) == 94);
static_assert(static_cast<int>(shared::vm::Opcode::F64_TO_I64) == 95);
static_assert(static_cast<int>(shared::vm::Opcode::F32_TO_F64) == 96);
static_assert(static_cast<int>(shared::vm::Opcode::F64_TO_F32) == 97);
static_assert(static_cast<int>(shared::vm::Opcode::ALLOCA_64) == 98);
static_assert(static_cast<int>(shared::vm::Opcode::U64_TO_F64) == 99);
static_assert(static_cast<int>(shared::vm::Opcode::F64_TO_U64) == 100);
static_assert(static_cast<int>(shared::vm::Opcode::I64_TO_F32) == 101);
static_assert(static_cast<int>(shared::vm::Opcode::F32_TO_I64) == 102);
static_assert(static_cast<int>(shared::vm::Opcode::U64_TO_F32) == 103);
static_assert(static_cast<int>(shared::vm::Opcode::F32_TO_U64) == 104);
static_assert(static_cast<int>(shared::vm::Opcode::LOAD_GLOBAL_ADDR) == 105);
static_assert(static_cast<int>(shared::vm::Opcode::BIT_AND_32) == 106);
static_assert(static_cast<int>(shared::vm::Opcode::SHR_U64) == 119);
static_assert(offsetof(runtime::ExecContext, stack) == 0);
static_assert(offsetof(runtime::ExecContext, stack_top) == 8);
static_assert(offsetof(runtime::ExecContext, frames) == 16);
static_assert(offsetof(runtime::ExecContext, frame_count) == 24);
static_assert(offsetof(runtime::ExecContext, globals) == 32);
static_assert(offsetof(runtime::ExecContext, memory) == 40);
static_assert(offsetof(runtime::ExecContext, memory_size) == 48);
static_assert(offsetof(runtime::ExecContext, heap_top) == 56);
static_assert(offsetof(runtime::ExecContext, sp) == 64);
static_assert(offsetof(runtime::ExecContext, functions) == 72);
static_assert(offsetof(runtime::ExecContext, function_count) == 80);
static_assert(offsetof(runtime::ExecContext, string_addresses) == 88);
static_assert(offsetof(runtime::ExecContext, string_count) == 96);
static_assert(offsetof(runtime::ExecContext, syscall_handler) == 104);
static_assert(offsetof(runtime::ExecContext, user_data) == 112);
static_assert(offsetof(runtime::ExecContext, exit_code) == 120);
static_assert(offsetof(runtime::ExecContext, error_code) == 124);
static_assert(offsetof(runtime::ExecContext, return_value) == 128);
static_assert(offsetof(runtime::ExecContext, max_stack_size) == 136);
static_assert(offsetof(runtime::ExecContext, max_call_depth) == 140);
static_assert(offsetof(runtime::ExecContext, global_base) == 144);

namespace runtime {

    extern "C" void execute_internal(ExecContext* ctx);

    extern "C" void syscall_bridge(ExecContext* ctx, int32_t syscall_id) {
        int64_t* stack = ctx->stack;
        int32_t sp = ctx->stack_top;

        if (ctx->syscall_handler == nullptr || ctx->memory_size > UINT32_MAX) {
            ctx->error_code = static_cast<int32_t>(ErrorCode::SyscallFailed);
            return;
        }

        const int32_t base = ctx->frame_count > 0 ? ctx->frames[ctx->frame_count - 1].stack_base : 0;
        if (sp - base < 1) {
            ctx->error_code = static_cast<int32_t>(ErrorCode::StackUnderflow);
            return;
        }

        const int32_t arg_count = std::bit_cast<int32_t>(static_cast<uint32_t>(stack[--sp]));

        if (arg_count < 0 || sp - base < arg_count) {
            ctx->error_code = static_cast<int32_t>(ErrorCode::StackUnderflow);
            return;
        }

        sp -= arg_count;

        auto handler = reinterpret_cast<int32_t (*)(int32_t, int32_t*, uint32_t, void*, uint8_t*, uint32_t)>(
            ctx->syscall_handler
        );

        // The current host callback is still 32-bit. Adapt its arguments only
        // at this temporary boundary; it is not the future host-call ABI.
        std::vector<int32_t> args;
        try {
            args.resize(static_cast<size_t>(arg_count) + 1);
        }
        catch (const std::bad_alloc&) {
            ctx->error_code = static_cast<int32_t>(ErrorCode::SyscallFailed);
            return;
        }
        for (int32_t i = 0; i < arg_count; ++i) {
            args[static_cast<size_t>(i)] = std::bit_cast<int32_t>(static_cast<uint32_t>(stack[sp + i]));
        }

        int32_t result = handler(
            syscall_id,
            args.data(),
            static_cast<uint32_t>(arg_count),
            ctx->user_data,
            ctx->memory,
            static_cast<uint32_t>(ctx->memory_size)
        );

        stack[sp++] = result;
        ctx->stack_top = sp;
    }

    namespace {

        ExecResult make_fail(int32_t error_code) {
            ExecResult result{};
            result.exit_code = 0;
            result.success = false;
            result.error_code = error_code;
            return result;
        }

        ExecResult make_success(int64_t value) {
            ExecResult result{};
            result.exit_code = std::bit_cast<int32_t>(static_cast<uint32_t>(value));
            result.return_value = value;
            result.success = true;
            result.error_code = static_cast<int32_t>(ErrorCode::None);
            return result;
        }

    } // namespace

    VM::VM(const VMConfig& config)
        : _config(config),
          _stack(std::make_unique<int64_t[]>(MAX_STACK)),
          _frames(std::make_unique<Frame[]>(MAX_FRAMES)),
          _globals(std::make_unique<int64_t[]>(MAX_GLOBALS)) {
    }

    void VM::set_string_addresses(std::vector<uint64_t> addresses) {
        _string_addresses = std::move(addresses);
    }

    ExecResult VM::fail(ErrorCode error_code) {
        return make_fail(static_cast<int32_t>(error_code));
    }

    ExecResult VM::execute(const Module& module) {
        std::memset(_stack.get(), 0, sizeof(int64_t) * MAX_STACK);
        std::memset(_frames.get(), 0, sizeof(Frame) * MAX_FRAMES);
        std::memset(_globals.get(), 0, sizeof(int64_t) * MAX_GLOBALS);

        if (_config.memory_size > (std::numeric_limits<size_t>::max)() ||
            _config.heap_start > _config.memory_size || _config.max_stack_size > MAX_STACK ||
            _config.max_call_depth > MAX_FRAMES) {
            return make_fail(static_cast<int32_t>(ErrorCode::InvalidBytecode));
        }

        if (module.functions == nullptr || module.function_count == 0) {
            return make_fail(static_cast<int32_t>(ErrorCode::InvalidBytecode));
        }

        if (module.entry_function >= module.function_count) {
            return make_fail(static_cast<int32_t>(ErrorCode::InvalidFunction));
        }

        ExecContext ctx{};
        ctx.stack = _stack.get();
        ctx.stack_top = 0;
        ctx.frames = _frames.get();
        ctx.frame_count = 0;
        ctx.globals = _globals.get();
        ctx.memory = _config.memory_base;
        ctx.memory_size = _config.memory_size;
        ctx.heap_top = _config.heap_start;
        ctx.sp = _config.memory_size;
        ctx.functions = module.functions;
        ctx.function_count = module.function_count;
        ctx.string_addresses = _string_addresses.data();
        ctx.string_count = static_cast<uint32_t>(_string_addresses.size());
        ctx.syscall_handler = reinterpret_cast<void*>(_config.syscall_handler);
        ctx.user_data = _config.user_data;
        ctx.exit_code = 0;
        ctx.error_code = static_cast<int32_t>(ErrorCode::None);
        ctx.max_stack_size = _config.max_stack_size ? _config.max_stack_size : MAX_STACK;
        ctx.max_call_depth = _config.max_call_depth ? _config.max_call_depth : MAX_FRAMES;
        ctx.global_base = UINT64_MAX;

        // Existing global opcodes continue to use the same slots. If any
        // function can take an address, back all slots with guest memory so
        // loads/stores and pointer dereferences observe the same bytes.
        bool addressable_globals = false;
        for (uint32_t i = 0; i < module.function_count && !addressable_globals; ++i) {
            const Function& f = module.functions[i];
            if (!f.instructions) {
                continue;
            }
            for (uint32_t j = 0; j < f.instruction_count; ++j) {
                if (f.instructions[j].opcode == static_cast<uint8_t>(shared::vm::Opcode::LOAD_GLOBAL_ADDR)) {
                    addressable_globals = true;
                    break;
                }
            }
        }
        if (addressable_globals) {
            constexpr uint64_t bytes = uint64_t{ MAX_GLOBALS } * 8;
            const uint64_t start = ctx.heap_top < 8 ? 8 : ctx.heap_top;
            if (!ctx.memory || start > UINT64_MAX - 7) {
                return fail(ErrorCode::StackOverflow);
            }
            const uint64_t base = (start + 7) & ~uint64_t{ 7 };
            if (base > ctx.memory_size || bytes > ctx.memory_size - base || base > ctx.sp ||
                bytes > ctx.sp - base) {
                return fail(ErrorCode::StackOverflow);
            }
            ctx.global_base = base;
            ctx.globals = reinterpret_cast<int64_t*>(ctx.memory + base);
            std::memset(ctx.memory + base, 0, static_cast<size_t>(bytes));
            ctx.heap_top = base + bytes;
        }

        const Function& entry = module.functions[module.entry_function];
        if (entry.parameter_count != 0) {
            return make_fail(static_cast<int32_t>(ErrorCode::InvalidBytecode));
        }

        Frame& frame = ctx.frames[0];
        frame.function_index = module.entry_function;
        frame.instruction_pointer = 0;
        frame.saved_sp = ctx.sp;
        frame.stack_base = 0;

        if (entry.frame_size > 0) {
            if (ctx.memory == nullptr || ctx.sp < entry.frame_size) {
                return make_fail(static_cast<int32_t>(ErrorCode::StackOverflow));
            }

            const uint64_t new_sp = ctx.sp - entry.frame_size;
            if (new_sp < ctx.heap_top) {
                return make_fail(static_cast<int32_t>(ErrorCode::StackOverflow));
            }

            frame.base_pointer = new_sp;
            ctx.sp = new_sp;

            std::memset(ctx.memory + frame.base_pointer, 0, entry.frame_size);
        }
        else {
            frame.base_pointer = ctx.sp;
        }

        ctx.frame_count = 1;

        execute_internal(&ctx);

        if (ctx.error_code != static_cast<int32_t>(ErrorCode::None)) {
            return make_fail(ctx.error_code);
        }

        return make_success(ctx.return_value);
    }

    VMConfig create_default_config() {
        VMConfig config{};
        config.max_stack_size = DEFAULT_MAX_STACK_SIZE;
        config.max_call_depth = DEFAULT_MAX_CALL_DEPTH;
        config.syscall_handler = nullptr;
        config.user_data = nullptr;
        config.memory_base = nullptr;
        config.memory_size = 0;
        config.heap_start = 0;
        return config;
    }

    ExecResult execute_image(const void* data, uint64_t size, const VMConfig& config) {
        if (config.memory_size > (std::numeric_limits<size_t>::max)() || data == nullptr ||
            size > (std::numeric_limits<size_t>::max)() || size < sizeof(ImageHeader)) {
            return make_fail(static_cast<int32_t>(ErrorCode::InvalidBytecode));
        }

        const auto* image_data = static_cast<const uint8_t*>(data);
        const auto* header = reinterpret_cast<const ImageHeader*>(image_data);

        if (!validate_header(*header, size)) {
            return make_fail(static_cast<int32_t>(ErrorCode::InvalidBytecode));
        }

        const auto* function_headers =
            reinterpret_cast<const FunctionHeader*>(image_data + header->functions_offset);

        std::vector<Function> functions;
        functions.resize(header->function_count);

        for (uint32_t i = 0; i < header->function_count; ++i) {
            const FunctionHeader& fh = function_headers[i];

            const uint64_t instruction_bytes = header->strings_offset - header->instructions_offset;
            const uint64_t byte_count = uint64_t{ fh.instruction_count } * sizeof(Instruction);
            if (fh.instruction_offset % sizeof(Instruction) != 0 ||
                fh.instruction_offset > instruction_bytes ||
                byte_count > instruction_bytes - fh.instruction_offset ||
                uint64_t{ fh.parameter_count } * 8 > fh.frame_size) {
                return make_fail(static_cast<int32_t>(ErrorCode::InvalidBytecode));
            }
            const uint64_t abs_offset = header->instructions_offset + fh.instruction_offset;

            functions[i].instructions = reinterpret_cast<const Instruction*>(image_data + abs_offset);
            functions[i].instruction_count = fh.instruction_count;
            functions[i].parameter_count = fh.parameter_count;
            functions[i].frame_size = fh.frame_size;
        }

        Module module{};
        module.functions = functions.data();
        module.function_count = static_cast<uint32_t>(functions.size());
        module.entry_function = header->entry_function;

        std::vector<uint64_t> string_addresses;
        // Guest zero represents nullptr. Strings must not start at zero.
        uint64_t string_cursor = header->strings_size ? 8 : 0;

        if (header->strings_size > 0) {
            if (config.memory_base == nullptr) {
                return make_fail(static_cast<int32_t>(ErrorCode::StackOverflow));
            }
            const uint8_t* str_ptr = image_data + header->strings_offset;
            const uint8_t* str_end = str_ptr + header->strings_size;

            while (str_ptr != str_end) {
                const size_t remaining = static_cast<size_t>(str_end - str_ptr);
                if (remaining < sizeof(uint32_t)) {
                    return make_fail(static_cast<int32_t>(ErrorCode::InvalidBytecode));
                }
                uint32_t len = 0;
                std::memcpy(&len, str_ptr, sizeof(len));
                str_ptr += sizeof(len);

                if (len > static_cast<size_t>(str_end - str_ptr)) {
                    return make_fail(static_cast<int32_t>(ErrorCode::InvalidBytecode));
                }

                // One additional byte is required for the guest NUL terminator.
                if (string_cursor > config.memory_size || len >= config.memory_size - string_cursor) {
                    return make_fail(static_cast<int32_t>(ErrorCode::StackOverflow));
                }

                std::memcpy(config.memory_base + string_cursor, str_ptr, len);
                config.memory_base[string_cursor + len] = '\0';

                if (string_addresses.size() >= INT32_MAX) {
                    return make_fail(static_cast<int32_t>(ErrorCode::InvalidBytecode));
                }
                string_addresses.push_back(string_cursor);
                string_cursor += static_cast<uint64_t>(len) + 1;
                str_ptr += len;
            }
        }

        const uint64_t aligned_cursor = (string_cursor + 3) & ~uint64_t{ 3 };
        uint64_t aligned_heap_start = aligned_cursor;

        if (aligned_heap_start < config.heap_start) {
            aligned_heap_start = config.heap_start;
        }

        VMConfig final_config = config;
        final_config.heap_start = aligned_heap_start;

        auto vm = std::make_unique<VM>(final_config);
        vm->set_string_addresses(std::move(string_addresses));
        return vm->execute(module);
    }

} // namespace runtime