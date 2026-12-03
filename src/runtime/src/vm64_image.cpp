#include <runtime/vm64_image.h>
#include <runtime/linear_memory.h>

#include <bit>
#include <limits>
#include <utility>

namespace runtime::vm64 {
    namespace {
        constexpr uint32_t magic = 0x34365654; // "TV64" in little-endian bytes
        constexpr uint32_t version = 3;
        constexpr size_t version1_opcode_count = 82;
        constexpr uint64_t legacy_header_size = 32;
        constexpr uint64_t header_size = 40;
        constexpr uint64_t function_header_size = 16;
        constexpr uint64_t instruction_size = 8;

        // Wire IDs are indices in this table, not underlying enum values.
        // Version 2 appends to the unchanged version 1 prefix.
        constexpr Opcode wire_opcodes[] = {
            Opcode::PUSH_I32,    Opcode::PUSH_U32,      Opcode::PUSH_POOL64, Opcode::POP,
            Opcode::DUP,         Opcode::SWAP,          Opcode::ADD_I32,     Opcode::SUB_I32,
            Opcode::MUL_I32,     Opcode::DIV_I32,       Opcode::MOD_I32,     Opcode::ADD_U32,
            Opcode::SUB_U32,     Opcode::MUL_U32,       Opcode::DIV_U32,     Opcode::MOD_U32,
            Opcode::ADD_I64,     Opcode::SUB_I64,       Opcode::MUL_I64,     Opcode::DIV_I64,
            Opcode::MOD_I64,     Opcode::DIV_U64,       Opcode::MOD_U64,     Opcode::CMP_EQ,
            Opcode::CMP_NE,      Opcode::CMP_LT_I32,    Opcode::CMP_LT_U32,  Opcode::CMP_LT_I64,
            Opcode::CMP_LT_U64,  Opcode::NOT,           Opcode::JMP,         Opcode::JMP_IF_FALSE,
            Opcode::JMP_IF_TRUE, Opcode::FUNCTION_ADDR, Opcode::CALL,        Opcode::CALL_INDIRECT,
            Opcode::RET,         Opcode::HALT,          Opcode::LOCAL_ADDR,  Opcode::LOAD_I8,
            Opcode::LOAD_U8,     Opcode::LOAD_I16,      Opcode::LOAD_U16,    Opcode::LOAD_I32,
            Opcode::LOAD_U32,    Opcode::LOAD_64,       Opcode::STORE_8,     Opcode::STORE_16,
            Opcode::STORE_32,    Opcode::STORE_64,      Opcode::ADD_F32,     Opcode::SUB_F32,
            Opcode::MUL_F32,     Opcode::DIV_F32,       Opcode::CMP_EQ_F32,  Opcode::CMP_NE_F32,
            Opcode::CMP_LT_F32,  Opcode::CMP_LE_F32,    Opcode::ADD_F64,     Opcode::SUB_F64,
            Opcode::MUL_F64,     Opcode::DIV_F64,       Opcode::CMP_EQ_F64,  Opcode::CMP_NE_F64,
            Opcode::CMP_LT_F64,  Opcode::CMP_LE_F64,    Opcode::I32_TO_F32,  Opcode::U32_TO_F32,
            Opcode::I64_TO_F32,  Opcode::U64_TO_F32,    Opcode::I32_TO_F64,  Opcode::U32_TO_F64,
            Opcode::I64_TO_F64,  Opcode::U64_TO_F64,    Opcode::F32_TO_I32,  Opcode::F32_TO_U32,
            Opcode::F32_TO_I64,  Opcode::F32_TO_U64,    Opcode::F64_TO_I32,  Opcode::F64_TO_U32,
            Opcode::F64_TO_I64,  Opcode::F64_TO_U64,    Opcode::BIT_AND_I32, Opcode::BIT_OR_I32,
            Opcode::BIT_XOR_I32, Opcode::BIT_AND_U32,   Opcode::BIT_OR_U32,  Opcode::BIT_XOR_U32,
            Opcode::BIT_AND_64,  Opcode::BIT_OR_64,     Opcode::BIT_XOR_64,  Opcode::BIT_NOT_I32,
            Opcode::BIT_NOT_U32, Opcode::BIT_NOT_64,    Opcode::SHL_I32,     Opcode::SHL_U32,
            Opcode::SHR_I32,     Opcode::SHR_U32,       Opcode::SHL_64,      Opcode::SHR_I64,
            Opcode::SHR_U64,
        };
        static_assert(sizeof(wire_opcodes) / sizeof(wire_opcodes[0]) <= 256);
        static_assert(wire_opcodes[version1_opcode_count - 1] == Opcode::F64_TO_U64);
        static_assert(wire_opcodes[version1_opcode_count] == Opcode::BIT_AND_I32);

        bool wire_id(Opcode opcode, uint8_t& id) {
            for (size_t i = 0; i < sizeof(wire_opcodes) / sizeof(wire_opcodes[0]); ++i) {
                if (wire_opcodes[i] == opcode) {
                    id = static_cast<uint8_t>(i);
                    return true;
                }
            }
            return false;
        }

        bool add_size(uint64_t& size, uint64_t count, uint64_t width, uint64_t limit) {
            if (size > limit || count > (limit - size) / width) {
                return false;
            }
            size += count * width;
            return true;
        }

        ImageError validate(
            const Program& program,
            const ImageLimits& limits,
            uint64_t serialized_header_size,
            uint64_t& size,
            uint64_t& total
        ) {
            if (program.required_heap_end < 8 || program.required_heap_end % 8 != 0) {
                return ImageError::InvalidProgram;
            }
            if (program.required_heap_end > limits.max_required_heap_end) {
                return ImageError::LimitExceeded;
            }
            if (program.functions.empty() || program.entry_function >= program.functions.size() ||
                program.functions[program.entry_function].parameter_count != 0) {
                return ImageError::InvalidProgram;
            }
            if (program.functions.size() > limits.max_functions ||
                program.constants.size() > limits.max_constants || program.functions.size() > UINT32_MAX ||
                program.constants.size() > UINT32_MAX) {
                return ImageError::LimitExceeded;
            }
            size = serialized_header_size;
            total = 0;
            if (!add_size(size, program.constants.size(), 8, limits.max_bytes)) {
                return ImageError::LimitExceeded;
            }
            for (const Function& function : program.functions) {
                if (function.instructions.empty() || function.frame_size % 8 ||
                    function.frame_size < uint64_t{ function.parameter_count } * 8) {
                    return ImageError::InvalidProgram;
                }
                if (function.instructions.size() > UINT32_MAX || total > limits.max_instructions ||
                    function.instructions.size() > limits.max_instructions - total) {
                    return ImageError::LimitExceeded;
                }
                total += function.instructions.size();
                if (!add_size(size, 1, function_header_size, limits.max_bytes) ||
                    !add_size(size, function.instructions.size(), instruction_size, limits.max_bytes)) {
                    return ImageError::LimitExceeded;
                }
                for (const Instruction& instruction : function.instructions) {
                    const int32_t operand = instruction.operand;
                    uint8_t id;
                    if (!wire_id(instruction.opcode, id)) {
                        return ImageError::InvalidProgram;
                    }
                    switch (instruction.opcode) {
                    case Opcode::PUSH_I32:
                    case Opcode::PUSH_U32:
                        break;
                    case Opcode::PUSH_POOL64:
                        if (operand < 0 || static_cast<size_t>(operand) >= program.constants.size()) {
                            return ImageError::InvalidProgram;
                        }
                        break;
                    case Opcode::CALL:
                    case Opcode::FUNCTION_ADDR:
                        if (operand < 0 || static_cast<size_t>(operand) >= program.functions.size()) {
                            return ImageError::InvalidProgram;
                        }
                        break;
                    case Opcode::JMP:
                    case Opcode::JMP_IF_FALSE:
                    case Opcode::JMP_IF_TRUE:
                        if (operand < 0 || static_cast<size_t>(operand) >= function.instructions.size()) {
                            return ImageError::InvalidProgram;
                        }
                        break;
                    case Opcode::LOCAL_ADDR:
                        if (operand < 0 || static_cast<uint64_t>(operand) > function.frame_size) {
                            return ImageError::InvalidProgram;
                        }
                        break;
                    default:
                        if (operand != 0) {
                            return ImageError::InvalidProgram;
                        }
                        break;
                    }
                }
            }
            return ImageError::None;
        }

        void append(std::vector<uint8_t>& bytes, uint64_t value, uint32_t width) {
            for (uint32_t i = 0; i < width; ++i) {
                bytes.push_back(static_cast<uint8_t>(value >> (i * 8)));
            }
        }

        struct Reader {
            std::span<const uint8_t> bytes;
            uint64_t position = 0;
            bool read(uint32_t width, uint64_t& value) {
                if (!linear_memory::read_le(bytes.data(), bytes.size(), position, width, value)) {
                    return false;
                }
                position += width;
                return true;
            }
        };

        std::vector<Function> views(const OwnedProgram& owned) {
            std::vector<Function> result;
            result.reserve(owned.functions.size());
            for (const OwnedFunction& f : owned.functions) {
                result.push_back({ f.instructions, f.parameter_count, f.frame_size });
            }
            return result;
        }
    } // namespace

    Result OwnedProgram::execute(std::span<uint8_t> memory, const Limits& limits) const {
        const std::vector<Function> functions_view = views(*this);
        return vm64::execute(
            { functions_view, constants, entry_function, required_heap_end }, memory, limits
        );
    }

    ImageError encode_test_image(
        const Program& program, std::vector<uint8_t>& output, const ImageLimits& limits
    ) {
        uint64_t size = 0, total = 0;
        const ImageError error = validate(program, limits, header_size, size, total);
        if (error != ImageError::None) {
            return error;
        }
        if (size > std::numeric_limits<size_t>::max()) {
            return ImageError::LimitExceeded;
        }
        std::vector<uint8_t> bytes;
        bytes.reserve(static_cast<size_t>(size));
        append(bytes, magic, 4);
        append(bytes, version, 4);
        append(bytes, program.functions.size(), 4);
        append(bytes, program.constants.size(), 4);
        append(bytes, program.entry_function, 4);
        append(bytes, 0, 4);
        append(bytes, total, 8);
        append(bytes, program.required_heap_end, 8);
        for (Value constant : program.constants) {
            append(bytes, constant, 8);
        }
        for (const Function& function : program.functions) {
            append(bytes, function.frame_size, 8);
            append(bytes, function.parameter_count, 4);
            append(bytes, function.instructions.size(), 4);
            for (const Instruction& instruction : function.instructions) {
                uint8_t id = 0;
                wire_id(instruction.opcode, id); // validated above
                append(bytes, id, 1);
                append(bytes, 0, 3);
                append(bytes, std::bit_cast<uint32_t>(instruction.operand), 4);
            }
        }
        output = std::move(bytes);
        return ImageError::None;
    }

    ImageError decode_test_image(
        std::span<const uint8_t> bytes, OwnedProgram& output, const ImageLimits& limits
    ) {
        if (bytes.size() > limits.max_bytes) {
            return ImageError::LimitExceeded;
        }
        Reader reader{ bytes };
        uint64_t image_magic, image_version, function_count, constant_count, entry, reserved, declared_total;
        if (!reader.read(4, image_magic) || !reader.read(4, image_version) ||
            !reader.read(4, function_count) || !reader.read(4, constant_count) || !reader.read(4, entry) ||
            !reader.read(4, reserved) || !reader.read(8, declared_total) || image_magic != magic ||
            (image_version != 1 && image_version != 2 && image_version != version) || reserved != 0) {
            return ImageError::InvalidFormat;
        }
        uint64_t required_heap_end = 8;
        if (image_version == version && !reader.read(8, required_heap_end)) {
            return ImageError::InvalidFormat;
        }
        if (required_heap_end < 8 || required_heap_end % 8 != 0) {
            return ImageError::InvalidProgram;
        }
        if (required_heap_end > limits.max_required_heap_end) {
            return ImageError::LimitExceeded;
        }
        if (function_count > limits.max_functions || constant_count > limits.max_constants ||
            declared_total > limits.max_instructions) {
            return ImageError::LimitExceeded;
        }
        // Validate the minimum size before allocating vectors from untrusted counts.
        const uint64_t input_header_size = image_version == version ? header_size : legacy_header_size;
        uint64_t minimum = input_header_size;
        if (!add_size(minimum, constant_count, 8, bytes.size()) ||
            !add_size(minimum, function_count, function_header_size, bytes.size()) ||
            !add_size(minimum, declared_total, instruction_size, bytes.size()) || minimum != bytes.size()) {
            return ImageError::InvalidFormat;
        }
        OwnedProgram result;
        result.entry_function = static_cast<uint32_t>(entry);
        result.required_heap_end = required_heap_end;
        result.constants.reserve(static_cast<size_t>(constant_count));
        for (uint64_t i = 0; i < constant_count; ++i) {
            uint64_t value;
            if (!reader.read(8, value)) {
                return ImageError::InvalidFormat;
            }
            result.constants.push_back(value);
        }
        result.functions.reserve(static_cast<size_t>(function_count));
        uint64_t total = 0;
        for (uint64_t i = 0; i < function_count; ++i) {
            uint64_t frame_size, parameters, instruction_count;
            if (!reader.read(8, frame_size) || !reader.read(4, parameters) ||
                !reader.read(4, instruction_count) || total > declared_total ||
                instruction_count > declared_total - total) {
                return ImageError::InvalidFormat;
            }
            total += instruction_count;
            OwnedFunction function;
            function.frame_size = frame_size;
            function.parameter_count = static_cast<uint32_t>(parameters);
            function.instructions.reserve(static_cast<size_t>(instruction_count));
            for (uint64_t j = 0; j < instruction_count; ++j) {
                uint64_t opcode, zero, operand;
                if (!reader.read(1, opcode) || !reader.read(3, zero) || !reader.read(4, operand) ||
                    zero != 0) {
                    return ImageError::InvalidFormat;
                }
                const size_t opcode_count = image_version == 1
                                                ? version1_opcode_count
                                                : sizeof(wire_opcodes) / sizeof(wire_opcodes[0]);
                if (opcode >= opcode_count) {
                    return ImageError::InvalidProgram;
                }
                function.instructions.push_back(
                    { wire_opcodes[opcode], std::bit_cast<int32_t>(static_cast<uint32_t>(operand)) }
                );
            }
            result.functions.push_back(std::move(function));
        }
        if (total != declared_total || reader.position != bytes.size()) {
            return ImageError::InvalidFormat;
        }
        const std::vector<Function> function_views = views(result);
        uint64_t validated_size = 0, validated_total = 0;
        const ImageError error = validate(
            { function_views, result.constants, result.entry_function, result.required_heap_end },
            limits,
            input_header_size,
            validated_size,
            validated_total
        );
        if (error != ImageError::None) {
            return error;
        }
        output = std::move(result);
        return ImageError::None;
    }
} // namespace runtime::vm64
