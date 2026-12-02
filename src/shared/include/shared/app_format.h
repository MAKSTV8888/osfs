#pragma once

#include <cstdint>

namespace shared::app {

    // ==================== CONSTANTS ====================

    // Magic signature: "OSAP" (Open System Application)
    constexpr uint32_t MAGIC = 0x5041534F;

    // Current application format version
    constexpr uint32_t VERSION = 2;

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
        uint32_t entry_offset;

        // Index of the entry function in the function table
        uint32_t entry_function;

        // Total file size in bytes (for validation)
        uint32_t total_size;

        // Reserved for future use
        uint32_t reserved[4];
    };

    // ==================== SECTION HEADER ====================

    // Describes a single section in the application file
    struct SectionHeader {
        // Section purpose (corresponds to SectionType)
        uint32_t type;

        // Absolute byte offset in the file where section data begins
        uint32_t offset;

        // Size of the section data in bytes
        uint32_t size;

        // Section name (null-terminated, for debugging)
        char name[16];
    };

    // ==================== FUNCTION TABLE ENTRY ====================

    // Describes a single function in the function table section
    struct FunctionEntry {
        // Function name (null-terminated)
        char name[64];

        // Byte offset of the function within the code section
        uint32_t code_offset;

        // Number of bytecode instructions in this function
        uint32_t instruction_count;

        // Number of parameters
        uint32_t parameter_count;

        // Number of local variables (including parameters)
        uint32_t local_count;
    };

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
    inline bool validate_section(const SectionHeader& section, uint32_t file_size) {
        if (section.offset + section.size > file_size) {
            return false;
        }

        if (section.size == 0) {
            return false;
        }

        return true;
    }

} // namespace shared::app