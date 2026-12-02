#pragma once

#include <cstdint>

namespace runtime {

    // Serialized VM image magic: "OSVM"
    constexpr uint32_t IMAGE_MAGIC = 0x4D56534F;

    // Serialized VM image format version
    constexpr uint32_t IMAGE_VERSION = 2;

#pragma pack(push, 1)

    // Serialized instruction format stored in bytecode image
    struct Instruction {
        uint8_t opcode;
        int32_t operand;
    };

    // Header of a serialized VM image
    struct ImageHeader {
        // Must be IMAGE_MAGIC
        uint32_t magic;

        // Must be IMAGE_VERSION
        uint32_t version;

        // Number of functions in the image
        uint32_t function_count;

        // Entry function index
        uint32_t entry_function;

        // Absolute byte offset of function table
        uint32_t functions_offset;

        // Absolute byte offset of instruction blob
        uint32_t instructions_offset;

        // Absolute byte offset of string blob
        uint32_t strings_offset;

        // Size of string blob in bytes
        uint32_t strings_size;
    };

    // Function metadata inside the serialized image
    struct FunctionHeader {
        uint32_t instruction_offset;
        uint32_t instruction_count;
        uint32_t parameter_count;
        uint32_t frame_size;
    };

#pragma pack(pop)

    inline bool validate_header(const ImageHeader& header, uint32_t image_size) {
        if (header.magic != IMAGE_MAGIC) {
            return false;
        }

        if (header.version != IMAGE_VERSION) {
            return false;
        }

        if (header.function_count == 0) {
            return false;
        }

        if (header.entry_function >= header.function_count) {
            return false;
        }

        if (header.functions_offset < sizeof(ImageHeader)) {
            return false;
        }

        if (header.functions_offset >= image_size) {
            return false;
        }

        if (header.instructions_offset >= image_size) {
            return false;
        }

        const uint64_t table_end =
            static_cast<uint64_t>(header.functions_offset) +
            static_cast<uint64_t>(header.function_count) * sizeof(FunctionHeader);

        if (table_end > image_size) {
            return false;
        }

        if (header.strings_offset > image_size) {
            return false;
        }

        if (static_cast<uint64_t>(header.strings_offset) + header.strings_size > image_size) {
            return false;
        }

        return true;
    }

} // namespace runtime