#pragma once

#include <cstdint>

namespace oscc::codegen {

    // C+ Object file magic: "CPOB"
    constexpr uint32_t OBJECT_MAGIC = 0x424F5043;

    // C+ Object file format version
    constexpr uint32_t OBJECT_VERSION = 4;

    // Object-only pseudo-instruction: PUSH_CONST whose operand identifies a
    // function symbol. The linker resolves it and emits ordinary PUSH_CONST;
    // it must never reach the OSVM runtime instruction stream.
    constexpr uint8_t OBJECT_FUNCTION_ADDRESS = 61;

    // Invalid local or payload index
    constexpr uint16_t INVALID_SYMBOL_INDEX = 0xFFFF;

    // Symbol binding kinds
    enum class SymbolBinding : uint8_t {
        LOCAL = 0,
        EXPORT = 1,
        IMPORT = 2
    };

    // Symbol kinds
    enum class SymbolKind : uint8_t {
        FUNCTION = 0,
        GLOBAL = 1
    };

#pragma pack(push, 1)

    // Header of a .cpo object file
    struct ObjectHeader {
        // Must be OBJECT_MAGIC
        uint32_t magic;

        // Must be OBJECT_VERSION
        uint32_t version;

        // Number of symbols
        uint32_t symbol_count;

        // Number of functions with bytecode
        uint32_t function_count;

        // Number of runtime strings
        uint32_t string_count;

        // Absolute byte offset of symbol table
        uint32_t symbols_offset;

        // Absolute byte offset of function table
        uint32_t functions_offset;

        // Absolute byte offset of instruction blob
        uint32_t instructions_offset;

        // Absolute byte offset of runtime string blob
        uint32_t strings_offset;

        // Size of runtime string blob in bytes
        uint32_t strings_size;

        // Absolute byte offset of symbol name blob
        uint32_t names_offset;

        // Size of symbol name blob in bytes
        uint32_t names_size;

        // Payload index of the hidden @init function,
        // or INVALID_SYMBOL_INDEX if this object has no initializer
        uint16_t init_function_payload_index;

        // Reserved for future use
        uint16_t reserved;
    };

    // Symbol table entry
    struct SymbolEntry {
        // Offset into name blob for symbol name
        uint32_t name_offset;

        // Length of name in name blob
        uint32_t name_length;

        // SymbolKind
        uint8_t kind;

        // SymbolBinding
        uint8_t binding;

        // Module-local symbol index used by bytecode operands
        // For functions this is the original source function index.
        // For globals this is the original source global index.
        uint16_t object_index;

        // Payload index for defined functions.
        // This is the index into ObjectFunctionEntry table.
        // Unused for imports and globals.
        uint16_t payload_index;

        // Reserved for future use
        uint16_t reserved;

        // Parameter count for functions, 0 for globals
        uint32_t parameter_count;
    };

    // Function entry in object file
    struct ObjectFunctionEntry {
        // Byte offset into instruction blob
        uint32_t instruction_offset;

        // Number of instructions
        uint32_t instruction_count;

        // Number of parameters
        uint32_t parameter_count;

        // Frame size in bytes
        uint32_t frame_size;
    };

#pragma pack(pop)

} // namespace oscc::codegen