#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace shared::app {

    // ==================== CONSTANTS ====================

    // Magic signature: "OSAP" (Open System Application)
    constexpr uint32_t MAGIC = 0x5041534F;

    // Current application format version
    constexpr uint32_t VERSION = 3;

    // Maximum number of sections in an application
    constexpr uint32_t MAX_SECTIONS = 16;

    // ==================== SECTION TYPES ====================

    // Describes the purpose of a section in the application file
    enum class SectionType : uint32_t {
        // Contains compiled bytecode instructions
        Code = 1,

        // Contains static data (strings, constants)
        Data = 2,

        // Contains debug information (source maps, symbol names)
        Debug = 3,

        // Contains function table (name -> offset mapping)
        FunctionTable = 4
    };

    // ==================== FILE HEADER ====================

#pragma pack(push, 1)

    // Application file header (appears at the start of every .app file)
    struct Header {
        // Must be MAGIC (0x5041534F)
        uint32_t magic;

        // Must match VERSION
        uint32_t version;

        // Number of sections following the header
        uint32_t section_count;

        // Index of the section containing the entry point bytecode
        uint32_t entry_section;

        // Byte offset inside the entry section to the first instruction
        uint64_t entry_offset;

        // Index of the entry function in the function table
        uint32_t entry_function;

        // Total file size in bytes (for validation)
        uint64_t total_size;

        // Reserved for future use
        uint32_t reserved[4];
    };

    // ==================== SECTION HEADER ====================

    // Describes a single section in the application file
    struct SectionHeader {
        // Section purpose (corresponds to SectionType)
        uint32_t type;

        // Absolute byte offset in the file where section data begins
        uint64_t offset;

        // Size of the section data in bytes
        uint64_t size;

        // Section name (null-terminated, for debugging)
        char name[16];
    };

    // ==================== FUNCTION TABLE ENTRY ====================

    // Describes a single function in the function table section
    struct FunctionEntry {
        // Function name (null-terminated)
        char name[64];

        // Byte offset of the function within the code section
        uint64_t code_offset;

        // Number of bytecode instructions in this function
        uint64_t instruction_count;

        // Number of parameters
        uint32_t parameter_count;

        // Number of local variables (including parameters)
        uint32_t local_count;
    };

#pragma pack(pop)

    static_assert(sizeof(Header) == 52 && sizeof(SectionHeader) == 36);

    // ==================== VALIDATION ====================

    // Validates the basic structure of an application header
    inline bool validate_header(const Header& header) {
        if (header.magic != MAGIC) {
            return false;
        }

        if (header.version != VERSION) {
            return false;
        }

        if (header.section_count == 0) {
            return false;
        }

        if (header.section_count > MAX_SECTIONS) {
            return false;
        }

        if (header.entry_section >= header.section_count) {
            return false;
        }

        return true;
    }

    // Validates a section header against the total file size
    inline bool validate_section(const SectionHeader& section, uint64_t file_size) {
        // Subtraction avoids wrapping offset + size.
        return section.size != 0 && section.offset <= file_size && section.size <= file_size - section.offset;
    }

    // OSAP v3 uses 64-bit offsets and sizes; this does not verify VM bytecode.
    struct CodeRange {
        uint64_t offset;
        uint64_t size;
    };

    // On failure, out is unchanged. Caller owns the byte buffer and must keep
    // it alive. This is structural validation, not a security sandbox.
    inline bool find_code(const uint8_t* data, uint64_t size, CodeRange& out) {
        if (!data || size < sizeof(Header) || size > (std::numeric_limits<std::size_t>::max)()) {
            return false;
        }
        Header header{};
        std::memcpy(&header, data, sizeof(header));
        if (!validate_header(header) || header.total_size != size || header.entry_offset != 0 ||
            header.entry_function != 0) {
            return false;
        }
        uint32_t reserved[4];
        std::memcpy(
            reserved, reinterpret_cast<const uint8_t*>(&header) + offsetof(Header, reserved), sizeof(reserved)
        );
        for (uint32_t value : reserved) {
            if (value != 0) {
                return false;
            }
        }
        const uint64_t table_end = sizeof(Header) + uint64_t{ header.section_count } * sizeof(SectionHeader);
        if (table_end > size) {
            return false;
        }

        SectionHeader sections[MAX_SECTIONS]{};
        for (uint32_t i = 0; i < header.section_count; ++i) {
            const uint64_t at = sizeof(Header) + uint64_t{ i } * sizeof(SectionHeader);
            std::memcpy(&sections[i], data + static_cast<std::size_t>(at), sizeof(SectionHeader));
            if (!validate_section(sections[i], size) || sections[i].offset < table_end) {
                return false;
            }
            const uint64_t start = sections[i].offset;
            const uint64_t end = start + sections[i].size;
            for (uint32_t j = 0; j < i; ++j) {
                const uint64_t previous_start = sections[j].offset;
                const uint64_t previous_end = previous_start + sections[j].size;
                if (start < previous_end && previous_start < end) {
                    return false;
                }
            }
        }
        const SectionHeader& entry = sections[header.entry_section];
        if (entry.type != static_cast<uint32_t>(SectionType::Code)) {
            return false;
        }
        out = { entry.offset, entry.size };
        return true;
    }

} // namespace shared::app