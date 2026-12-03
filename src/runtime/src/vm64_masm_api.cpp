#include <runtime/vm64_api.h>
#include <runtime/vm64_image.h>

#include <cstddef>
#include <limits>
#include <new>
#include <span>
#include <stdexcept>
#include <vector>

#if defined(OSFS_VM64_MASM)
#include "vm64_masm_context.h"
extern "C" void vm64_masm_execute(runtime::vm64::MasmContext* context);
#endif

namespace runtime {
#if defined(OSFS_VM64_MASM)
    namespace {
        bool supported(vm64::Opcode op) {
            using vm64::Opcode;
            switch (op) {
            case Opcode::PUSH_I32: case Opcode::PUSH_U32: case Opcode::PUSH_POOL64:
            case Opcode::POP: case Opcode::DUP: case Opcode::SWAP:
            case Opcode::ADD_I32: case Opcode::SUB_I32: case Opcode::MUL_I32:
            case Opcode::ADD_I64: case Opcode::SUB_I64: case Opcode::MUL_I64:
            case Opcode::CMP_EQ: case Opcode::CMP_NE: case Opcode::CMP_LT_I32: case Opcode::CMP_LT_U32:
            case Opcode::CMP_LT_I64: case Opcode::CMP_LT_U64: case Opcode::NOT:
            case Opcode::JMP: case Opcode::JMP_IF_FALSE: case Opcode::JMP_IF_TRUE:
            case Opcode::RET: case Opcode::HALT:
                return true;
            default: return false;
            }
        }
    }
#endif

    VM64Result execute_experimental_vm64_masm(const void* data, uint64_t size, const VM64Config& config) noexcept {
#if !defined(OSFS_VM64_MASM)
        (void)data; (void)size; (void)config;
        return { VM64Status::BackendUnavailable, 0, 0 };
#else
        if (!data || !config.memory_base || size > (std::numeric_limits<size_t>::max)() ||
            config.memory_size > (std::numeric_limits<size_t>::max)())
            return { VM64Status::InvalidArgument, 0, 0 };
        if (size > config.max_image_bytes) return { VM64Status::ImageLimitExceeded, 0, 0 };
        try {
            vm64::ImageLimits image_limits{};
            image_limits.max_bytes = config.max_image_bytes;
            image_limits.max_required_heap_end = config.memory_size;
            vm64::OwnedProgram program;
            const auto image = std::span(static_cast<const uint8_t*>(data), static_cast<size_t>(size));
            const auto decoded = vm64::decode_test_image(image, program, image_limits);
            if (decoded != vm64::ImageError::None) {
                const auto status = decoded == vm64::ImageError::LimitExceeded ? VM64Status::ImageLimitExceeded : VM64Status::InvalidImage;
                return { status, 0, 0 };
            }
            if (config.max_frames == 0)
                return { VM64Status::ExecutionFailed, static_cast<int32_t>(vm64::Error::InvalidProgram), 0 };
            if (program.functions.size() != 1 || program.entry_function != 0 || program.functions[0].frame_size != 0)
                return { VM64Status::UnsupportedProgram, 0, 0 };
            const auto& code = program.functions[0].instructions;
            for (const auto& instruction : code) {
                if (!supported(instruction.opcode)) return { VM64Status::UnsupportedProgram, 0, 0 };
            }
            // The reference core aligns the initial stack pointer before
            // checking whether it overlaps the reserved heap, even for a
            // zero-sized frame.
            if ((config.memory_size & ~uint64_t{7}) < program.required_heap_end)
                return { VM64Status::ExecutionFailed, static_cast<int32_t>(vm64::Error::StackOverflow), 0 };
            std::vector<vm64::Value> stack(config.max_values);
            vm64::MasmContext context{ code.data(), code.size(), program.constants.data(), program.constants.size(),
                stack.data(), stack.size(), config.max_steps, 0, 0 };
            vm64_masm_execute(&context);
            if (context.error != 0) return { VM64Status::ExecutionFailed, context.error, 0 };
            return { VM64Status::Success, 0, context.result };
        }
        catch (const std::bad_alloc&) { return { VM64Status::ResourceFailure, 0, 0 }; }
        catch (const std::length_error&) { return { VM64Status::ResourceFailure, 0, 0 }; }
#endif
    }
}
