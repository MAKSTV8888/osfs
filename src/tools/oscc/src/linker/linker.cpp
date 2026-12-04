#include <oscc/linker/linker.h>
#include <oscc/codegen/object_format.h>
#include <oscc/codegen/abi_signature.h>

#include <runtime/image.h>
#include <runtime/exec_context.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>
#include <unordered_map>
#include <unordered_set>

#include <shared/opcode.h>

namespace oscc::linker {

    namespace {

        // Loaded object file in memory
        struct ObjectFile {
            std::string path;
            std::vector<uint8_t> data;
            const oscc::codegen::ObjectHeader* header;
        };

        // Resolved symbol info
        struct ResolvedSymbol {
            // Which object file defines this symbol
            uint32_t object_file_index;

            // New global function/global index in the final image
            int32_t final_index;

            // Original payload_index in the defining object
            uint32_t payload_index;

            // Symbol kind and serialized parameter count (not a full type signature).
            oscc::codegen::SymbolKind kind;
            uint32_t parameter_count;
            uint32_t global_bytes;
            std::string signature;
        };

        std::string read_symbol_name(
            const ObjectFile& object,
            const oscc::codegen::SymbolEntry& symbol
        ) {
            const uint8_t* names_base = object.data.data() + object.header->names_offset;
            return std::string(
                reinterpret_cast<const char*>(names_base + symbol.name_offset),
                symbol.name_length
            );
        }

        std::string read_symbol_signature(
            const ObjectFile& object,
            const oscc::codegen::SymbolEntry& symbol
        ) {
            const uint8_t* names_base = object.data.data() + object.header->names_offset;
            return std::string(
                reinterpret_cast<const char*>(names_base + symbol.signature_offset),
                symbol.signature_length
            );
        }

        const oscc::codegen::SymbolEntry* get_symbols(const ObjectFile& object) {
            return reinterpret_cast<const oscc::codegen::SymbolEntry*>(
                object.data.data() + object.header->symbols_offset
            );
        }

        const oscc::codegen::ObjectFunctionEntry* get_functions(const ObjectFile& object) {
            return reinterpret_cast<const oscc::codegen::ObjectFunctionEntry*>(
                object.data.data() + object.header->functions_offset
            );
        }

        const runtime::Instruction* get_instructions(const ObjectFile& object) {
            return reinterpret_cast<const runtime::Instruction*>(
                object.data.data() + object.header->instructions_offset
            );
        }

        // Validate CPOB before interpreting any table entry. This checks the
        // serialized structure, not the safety of the bytecode it contains.
        bool validate_object(const ObjectFile& object) {
            using namespace oscc::codegen;

            const ObjectHeader& header = *object.header;
            const uint64_t file_size = object.data.size();

            if (header.reserved != 0 || header.string_count > INT32_MAX) {
                return false;
            }

            const auto fits_in_file = [file_size](uint64_t offset, uint64_t length) {
                return offset <= file_size && length <= file_size - offset;
            };

            const uint64_t symbol_bytes = uint64_t{ header.symbol_count } * sizeof(SymbolEntry);
            const uint64_t function_bytes = uint64_t{ header.function_count } * sizeof(ObjectFunctionEntry);

            // Validate the individual ranges before adding offsets and sizes.
            if (header.symbols_offset < sizeof(ObjectHeader) ||
                !fits_in_file(header.symbols_offset, symbol_bytes) ||
                !fits_in_file(header.functions_offset, function_bytes) ||
                !fits_in_file(header.strings_offset, header.strings_size) ||
                !fits_in_file(header.names_offset, header.names_size)) {
                return false;
            }

            // Sections must be ordered and cannot overlap.
            if (header.symbols_offset + symbol_bytes > header.functions_offset ||
                header.functions_offset + function_bytes > header.instructions_offset ||
                header.instructions_offset > header.strings_offset ||
                header.strings_offset + header.strings_size > header.names_offset) {
                return false;
            }

            const uint64_t strings_end = header.strings_offset + header.strings_size;
            const uint64_t instruction_bytes = header.strings_offset - header.instructions_offset;

            if (instruction_bytes % sizeof(runtime::Instruction) != 0) {
                return false;
            }

            // Strings are stored consecutively as a length followed by bytes.
            uint64_t cursor = header.strings_offset;

            for (uint32_t i = 0; i < header.string_count; ++i) {
                if (strings_end - cursor < sizeof(uint32_t)) {
                    return false;
                }

                uint32_t length = 0;
                std::memcpy(&length, object.data.data() + cursor, sizeof(length));
                cursor += sizeof(length);

                if (length > strings_end - cursor) {
                    return false;
                }

                cursor += length;
            }

            if (cursor != strings_end) {
                return false;
            }

            // Every function payload must fit in the instruction section and
            // leave sufficient frame space for its parameters.
            const ObjectFunctionEntry* functions = get_functions(object);

            for (uint32_t i = 0; i < header.function_count; ++i) {
                const ObjectFunctionEntry& function = functions[i];
                const uint64_t count_bytes =
                    uint64_t{ function.instruction_count } * sizeof(runtime::Instruction);

                if (function.instruction_offset % sizeof(runtime::Instruction) != 0 ||
                    function.instruction_offset > instruction_bytes ||
                    count_bytes > instruction_bytes - function.instruction_offset ||
                    uint64_t{ function.parameter_count } * 8 > function.frame_size) {
                    return false;
                }
            }

            std::vector<bool> payloads(header.function_count, false);
            std::unordered_set<uint32_t> function_indices;
            std::unordered_set<uint32_t> global_indices;

            if (header.init_function_payload_index != INVALID_SYMBOL_INDEX) {
                const uint32_t init_index = header.init_function_payload_index;

                if (init_index >= header.function_count ||
                    functions[init_index].parameter_count != 0) {
                    return false;
                }

                payloads[init_index] = true;
            }

            const SymbolEntry* symbols = get_symbols(object);

            for (uint32_t i = 0; i < header.symbol_count; ++i) {
                const SymbolEntry& symbol = symbols[i];
                const bool is_function = symbol.kind == static_cast<uint8_t>(SymbolKind::FUNCTION);
                const bool is_global = symbol.kind == static_cast<uint8_t>(SymbolKind::GLOBAL);
                const bool is_local = symbol.binding == static_cast<uint8_t>(SymbolBinding::LOCAL);
                const bool is_export = symbol.binding == static_cast<uint8_t>(SymbolBinding::EXPORT);
                const bool is_import = symbol.binding == static_cast<uint8_t>(SymbolBinding::IMPORT);

                if (symbol.name_length == 0 ||
                    symbol.name_offset > header.names_size ||
                    symbol.name_length > header.names_size - symbol.name_offset ||
                    symbol.object_index == INVALID_SYMBOL_INDEX ||
                    (!is_function && !is_global) ||
                    (!is_local && !is_export && !is_import)) {
                    return false;
                }

                if (is_local) {
                    if (symbol.signature_offset != 0 || symbol.signature_length != 0) {
                        return false;
                    }
                }
                else if (symbol.signature_length == 0 ||
                    symbol.signature_offset > header.names_size ||
                    symbol.signature_length > header.names_size - symbol.signature_offset) {
                    return false;
                }

                if (is_global && is_export && read_symbol_signature(object, symbol).starts_with("G?:")) {
                    return false; // an incomplete array is only valid as an import
                }
                if (is_function) {
                    const uint32_t index = symbol.object_index;

                    if (symbol.reserved != 0 || !function_indices.insert(index).second) {
                        return false;
                    }
                }
                else {
                    const uint32_t start = symbol.object_index;
                    const uint32_t count = symbol.parameter_count;
                    const uint64_t expected_slots = (uint64_t{ symbol.reserved } + 7) / 8;

                    if (symbol.reserved == 0 || count == 0 || count != expected_slots ||
                        start >= runtime::MAX_GLOBALS || count > runtime::MAX_GLOBALS - start) {
                        return false;
                    }

                    for (uint32_t slot = 0; slot < count; ++slot) {
                        if (!global_indices.insert(start + slot).second) {
                            return false;
                        }
                    }
                }

                if (is_function && (is_export || is_local)) {
                    const uint32_t payload_index = symbol.payload_index;

                    if (payload_index >= header.function_count || payloads[payload_index] ||
                        functions[payload_index].parameter_count != symbol.parameter_count) {
                        return false;
                    }

                    payloads[payload_index] = true;
                }
                else if (symbol.payload_index != INVALID_SYMBOL_INDEX) {
                    return false;
                }
            }

            for (bool mapped : payloads) {
                if (!mapped) {
                    return false;
                }
            }

            return true;
        }

    } // namespace

    bool Linker::has_errors() const {
        return !_errors.empty();
    }

    const std::vector<std::string>& Linker::get_errors() const {
        return _errors;
    }

    void Linker::add_error(const std::string& message) {
        _errors.push_back(message);
    }

    std::vector<uint8_t> Linker::link(const std::vector<std::string>& object_paths) {
        _errors.clear();

        // ==================== LOAD ====================

        std::vector<ObjectFile> objects;

        for (const auto& path : object_paths) {
            std::ifstream file(path, std::ios::binary | std::ios::ate);
            if (!file.is_open()) {
                add_error("cannot open object file: " + path);
                return {};
            }

            const std::streampos end = file.tellg();
            if (end < std::streampos(0) || static_cast<uint64_t>(end) > UINT32_MAX ||
                static_cast<uint64_t>(end) > static_cast<uint64_t>(std::numeric_limits<std::streamsize>::max())) {
                add_error("invalid object file size: " + path);
                return {};
            }
            const size_t file_size = static_cast<size_t>(end);
            file.seekg(0);

            if (file_size < sizeof(oscc::codegen::ObjectHeader)) {
                add_error("object file too small: " + path);
                return {};
            }

            ObjectFile object;
            object.path = path;
            object.data.resize(file_size);
            if (!file.read(reinterpret_cast<char*>(object.data.data()), static_cast<std::streamsize>(file_size))) {
                add_error("cannot read object file: " + path);
                return {};
            }

            object.header = reinterpret_cast<const oscc::codegen::ObjectHeader*>(
                object.data.data()
                );

            if (object.header->magic != oscc::codegen::OBJECT_MAGIC) {
                add_error("invalid object file magic: " + path);
                return {};
            }

            if (object.header->version != oscc::codegen::OBJECT_VERSION) {
                add_error("unsupported object file version (recompile the source): " + path);
                return {};
            }
            if (!validate_object(object)) {
                add_error("invalid object file structure: " + path);
                return {};
            }

            objects.push_back(std::move(object));
        }

        // Check serialized output bounds before narrowing offsets or indices.
        uint64_t function_count = 1; // synthetic entry
        uint64_t global_count = 0;
        uint64_t instruction_count = 2; // CALL main, RET
        uint64_t string_bytes = 0;
        for (const auto& object : objects) {
            const auto& h = *object.header;
            const auto* symbols = get_symbols(object);
            const auto* functions = get_functions(object);
            for (uint32_t i = 0; i < h.symbol_count; ++i) {
                if (symbols[i].binding == static_cast<uint8_t>(oscc::codegen::SymbolBinding::LOCAL)) {
                    if (symbols[i].kind == static_cast<uint8_t>(oscc::codegen::SymbolKind::FUNCTION)) {
                        ++function_count;
                    }
                    else {
                        global_count += symbols[i].parameter_count;
                    }
                }
                else if (symbols[i].binding == static_cast<uint8_t>(oscc::codegen::SymbolBinding::EXPORT)) {
                    if (symbols[i].kind == static_cast<uint8_t>(oscc::codegen::SymbolKind::FUNCTION)) {
                        ++function_count;
                    }
                    else {
                        global_count += symbols[i].parameter_count;
                    }
                }
            }
            if (h.init_function_payload_index != oscc::codegen::INVALID_SYMBOL_INDEX) {
                ++function_count;
                instruction_count += 2;
            }
            for (uint32_t i = 0; i < h.function_count; ++i) {
                instruction_count += functions[i].instruction_count;
            }
            string_bytes += h.strings_size;
            if (function_count > INT32_MAX || global_count > runtime::MAX_GLOBALS ||
                instruction_count > UINT32_MAX || string_bytes > UINT32_MAX ||
                sizeof(runtime::ImageHeader) + function_count * sizeof(runtime::FunctionHeader) +
                    instruction_count * sizeof(runtime::Instruction) + string_bytes > UINT32_MAX) {
                add_error("linked image exceeds implementation limits");
                return {};
            }
        }

        // ==================== COLLECT EXPORTS ====================

        // Map from symbol name to resolved info
        std::unordered_map<std::string, ResolvedSymbol> global_symbols;

        int32_t next_function_index = 0;
        int32_t next_global_index = 0;

        std::vector<int32_t> object_init_final_indices(objects.size(), -1);

        for (uint32_t obj_idx = 0; obj_idx < objects.size(); ++obj_idx) {
            const auto& object = objects[obj_idx];
            const auto* symbols = get_symbols(object);

            for (uint32_t sym_idx = 0; sym_idx < object.header->symbol_count; ++sym_idx) {
                const auto& symbol = symbols[sym_idx];
                const auto binding = static_cast<oscc::codegen::SymbolBinding>(symbol.binding);

                if (binding != oscc::codegen::SymbolBinding::EXPORT) {
                    continue;
                }

                const std::string name = read_symbol_name(object, symbol);
                const auto kind = static_cast<oscc::codegen::SymbolKind>(symbol.kind);

                if (global_symbols.find(name) != global_symbols.end()) {
                    add_error("duplicate symbol: " + name);
                    return {};
                }

                ResolvedSymbol resolved{};
                resolved.object_file_index = obj_idx;
                resolved.payload_index = symbol.payload_index;
                resolved.kind = kind;
                resolved.parameter_count = symbol.parameter_count;
                resolved.global_bytes = symbol.reserved;
                resolved.signature = read_symbol_signature(object, symbol);

                if (kind == oscc::codegen::SymbolKind::FUNCTION) {
                    resolved.final_index = next_function_index++;
                }
                else {
                    resolved.final_index = next_global_index;
                    next_global_index += symbol.parameter_count;
                }

                global_symbols.emplace(name, resolved);
            }
        }

        // ==================== CHECK MAIN ====================

        auto main_it = global_symbols.find("main");
        if (main_it == global_symbols.end() ||
            main_it->second.kind != oscc::codegen::SymbolKind::FUNCTION) {
            add_error("entry function 'main' is not defined");
            return {};
        }

        // Reserve image indices for private functions before synthetic entries.
        std::vector<std::unordered_map<uint32_t, int32_t>> private_functions(objects.size());
        for (uint32_t obj_idx = 0; obj_idx < objects.size(); ++obj_idx) {
            const auto* symbols = get_symbols(objects[obj_idx]);
            for (uint32_t i = 0; i < objects[obj_idx].header->symbol_count; ++i) {
                if (symbols[i].kind == static_cast<uint8_t>(oscc::codegen::SymbolKind::FUNCTION) &&
                    symbols[i].binding == static_cast<uint8_t>(oscc::codegen::SymbolBinding::LOCAL)) {
                    const uint32_t index = symbols[i].object_index;
                    private_functions[obj_idx][index] = next_function_index++;
                }
            }
        }

        // Assign private slots in object-index order, independent of symbol-table
        // order. Adjacent slots must remain adjacent for array/aggregate access.
        std::vector<std::unordered_map<uint32_t, int32_t>> private_globals(objects.size());
        for (uint32_t obj_idx = 0; obj_idx < objects.size(); ++obj_idx) {
            const auto* symbols = get_symbols(objects[obj_idx]);
            std::vector<std::pair<uint32_t, uint32_t>> ranges;
            for (uint32_t i = 0; i < objects[obj_idx].header->symbol_count; ++i) {
                if (symbols[i].kind == static_cast<uint8_t>(oscc::codegen::SymbolKind::GLOBAL) &&
                    symbols[i].binding == static_cast<uint8_t>(oscc::codegen::SymbolBinding::LOCAL)) {
                    ranges.emplace_back(
                        static_cast<uint32_t>(symbols[i].object_index),
                        static_cast<uint32_t>(symbols[i].parameter_count)
                    );
                }
            }
            std::sort(ranges.begin(), ranges.end());
            for (const auto& range : ranges) {
                for (uint32_t n = 0; n < range.second; ++n) {
                    private_globals[obj_idx].emplace(range.first + n, next_global_index++);
                }
            }
        }

        for (uint32_t obj_idx = 0; obj_idx < objects.size(); ++obj_idx) {
            const auto& object = objects[obj_idx];

            if (object.header->init_function_payload_index != oscc::codegen::INVALID_SYMBOL_INDEX) {
                object_init_final_indices[obj_idx] = next_function_index++;
            }
        }

        const int32_t invoke_main_index = next_function_index++;

        // ==================== RESOLVE IMPORTS ====================

        // Per-object remap tables
        // For each object: old object_index -> new final_index
        struct RemapTable {
            std::unordered_map<uint32_t, int32_t> function_remap;
            std::unordered_map<uint32_t, int32_t> global_remap;
        };

        std::vector<RemapTable> remap_tables(objects.size());
        // Compare all declarations pairwise, not just against the definition:
        // an incomplete bound is compatible with two conflicting full bounds.
        std::unordered_map<std::string, std::vector<std::string>> seen_signatures;

        for (uint32_t obj_idx = 0; obj_idx < objects.size(); ++obj_idx) {
            const auto& object = objects[obj_idx];
            const auto* symbols = get_symbols(object);
            auto& remap = remap_tables[obj_idx];

            for (uint32_t sym_idx = 0; sym_idx < object.header->symbol_count; ++sym_idx) {
                const auto& symbol = symbols[sym_idx];
                const auto binding = static_cast<oscc::codegen::SymbolBinding>(symbol.binding);
                const auto kind = static_cast<oscc::codegen::SymbolKind>(symbol.kind);
                if (binding == oscc::codegen::SymbolBinding::LOCAL) {
                    if (kind == oscc::codegen::SymbolKind::FUNCTION) {
                        const uint32_t index = symbol.object_index;
                        remap.function_remap[index] = private_functions[obj_idx].at(index);
                    }
                    else {
                        const uint32_t first = symbol.object_index;
                        for (uint32_t n = 0; n < symbol.parameter_count; ++n) {
                            remap.global_remap[first + n] = private_globals[obj_idx].at(first + n);
                        }
                    }
                    continue;
                }
                const std::string name = read_symbol_name(object, symbol);

                auto resolved_it = global_symbols.find(name);
                if (resolved_it == global_symbols.end()) {
                    if (binding == oscc::codegen::SymbolBinding::IMPORT) {
                        add_error("undefined symbol: " + name);
                        return {};
                    }

                    continue;
                }

                const auto& resolved = resolved_it->second;
                if (resolved.kind != kind) {
                    add_error("symbol kind mismatch: " + name);
                    return {};
                }
                const std::string signature = read_symbol_signature(object, symbol);
                const bool incomplete_import = kind == oscc::codegen::SymbolKind::GLOBAL &&
                    binding == oscc::codegen::SymbolBinding::IMPORT && signature.starts_with("G?:");
                if (!incomplete_import && (symbol.parameter_count != resolved.parameter_count ||
                    (kind == oscc::codegen::SymbolKind::GLOBAL && symbol.reserved != resolved.global_bytes))) {
                    add_error(kind == oscc::codegen::SymbolKind::FUNCTION
                        ? "function parameter count mismatch: " + name
                        : "global storage size mismatch: " + name);
                    return {};
                }
                if (incomplete_import && (symbol.parameter_count > resolved.parameter_count ||
                    symbol.reserved > resolved.global_bytes || resolved.global_bytes % symbol.reserved != 0)) {
                    add_error("global storage size mismatch: " + name);
                    return {};
                }
                if (!oscc::codegen::compatible_abi_signatures(signature, resolved.signature)) {
                    add_error("symbol ABI signature mismatch: " + name);
                    return {};
                }
                auto& seen = seen_signatures[name];
                for (const auto& prior : seen) {
                    if (!oscc::codegen::compatible_abi_signatures(signature, prior)) {
                        add_error("symbol ABI signature mismatch: " + name);
                        return {};
                    }
                }
                seen.push_back(signature);

                if (kind == oscc::codegen::SymbolKind::FUNCTION) {
                    remap.function_remap[static_cast<uint32_t>(symbol.object_index)] = resolved.final_index;
                }
                else {
                    const uint32_t first = symbol.object_index;
                    for (uint32_t n = 0; n < symbol.parameter_count; ++n) {
                        remap.global_remap[first + n] = resolved.final_index + n;
                    }
                }
            }
        }

        if (has_errors()) {
            return {};
        }

        // ==================== ASSEMBLE IMAGE ====================

        std::vector<runtime::FunctionHeader> final_functions;
        std::vector<runtime::Instruction> final_instructions;
        std::vector<uint8_t> final_string_blob;

        final_functions.resize(next_function_index);

        uint64_t string_count = 0;

        for (uint32_t obj_idx = 0; obj_idx < objects.size(); ++obj_idx) {
            const auto& object = objects[obj_idx];
            const auto* symbols = get_symbols(object);
            const auto* functions = get_functions(object);
            const auto* instructions = get_instructions(object);
            const auto& remap = remap_tables[obj_idx];

            // LOAD_STRING uses a table index, not a byte offset.
            const uint64_t string_base_index = string_count;
            string_count += object.header->string_count;
            if (string_count > static_cast<uint64_t>(std::numeric_limits<int32_t>::max())) {
                add_error("too many strings");
                return {};
            }

            // Copy string blob
            if (object.header->strings_size > 0) {
                const uint8_t* src = object.data.data() + object.header->strings_offset;
                final_string_blob.insert(
                    final_string_blob.end(),
                    src,
                    src + object.header->strings_size
                );
            }

            // Copy functions
            for (uint32_t func_idx = 0; func_idx < object.header->function_count; ++func_idx) {
                const auto& src_func = functions[func_idx];

                // Map exported functions by symbol and hidden @init by header field
                int32_t final_func_index = -1;

                if (object.header->init_function_payload_index != oscc::codegen::INVALID_SYMBOL_INDEX &&
                    object.header->init_function_payload_index == func_idx) {
                    final_func_index = object_init_final_indices[obj_idx];
                }
                else {
                    for (uint32_t sym_idx = 0; sym_idx < object.header->symbol_count; ++sym_idx) {
                        const auto& symbol = symbols[sym_idx];
                        const auto kind = static_cast<oscc::codegen::SymbolKind>(symbol.kind);
                        const auto binding = static_cast<oscc::codegen::SymbolBinding>(symbol.binding);

                        if (kind == oscc::codegen::SymbolKind::FUNCTION &&
                            (binding == oscc::codegen::SymbolBinding::EXPORT || binding == oscc::codegen::SymbolBinding::LOCAL) &&
                            symbol.payload_index == func_idx) {
                            auto remap_it = remap.function_remap.find(static_cast<uint32_t>(symbol.object_index));
                            if (remap_it != remap.function_remap.end()) {
                                final_func_index = remap_it->second;
                            }

                            break;
                        }
                    }
                }

                if (final_func_index < 0) {
                    add_error("internal error: cannot map function in " + object.path);
                    return {};
                }

                // Copy and patch instructions
                const uint32_t inst_start = src_func.instruction_offset / sizeof(runtime::Instruction);
                const uint32_t inst_count = src_func.instruction_count;
                const uint32_t new_inst_offset =
                    static_cast<uint32_t>(final_instructions.size()) * sizeof(runtime::Instruction);

                for (uint32_t i = 0; i < inst_count; ++i) {
                    runtime::Instruction inst = instructions[inst_start + i];

                    const auto opcode = static_cast<shared::vm::Opcode>(inst.opcode);

                    // Direct calls and function-address constants both refer
                    // to module-local function indices in an object file.
                    if (opcode == shared::vm::Opcode::CALL || inst.opcode == oscc::codegen::OBJECT_FUNCTION_ADDRESS) {
                        if (inst.operand < 0 || inst.operand >= oscc::codegen::INVALID_SYMBOL_INDEX) {
                            add_error("invalid function index in " + object.path);
                            return {};
                        }
                        const uint32_t old_index = static_cast<uint32_t>(inst.operand);
                        auto it = remap.function_remap.find(old_index);
                        if (it == remap.function_remap.end()) {
                            add_error("unresolved function reference in " + object.path);
                            return {};
                        }
                        inst.operand = it->second;
                        if (inst.opcode == oscc::codegen::OBJECT_FUNCTION_ADDRESS) {
                            inst.operand += 1; // zero is the null function pointer
                            inst.opcode = static_cast<uint8_t>(shared::vm::Opcode::PUSH_CONST);
                        }
                    }
                    if (opcode == shared::vm::Opcode::LOAD_STRING) {
                        if (inst.operand < 0 || static_cast<uint64_t>(inst.operand) >= object.header->string_count) {
                            add_error("invalid string index in " + object.path);
                            return {};
                        }
                        inst.operand = static_cast<int32_t>(string_base_index + static_cast<uint32_t>(inst.operand));
                    }

                    // Patch LOAD_GLOBAL / STORE_GLOBAL operands
                    if (opcode == shared::vm::Opcode::LOAD_GLOBAL ||
                        opcode == shared::vm::Opcode::STORE_GLOBAL ||
                        opcode == shared::vm::Opcode::LOAD_GLOBAL_ADDR) {
                        if (inst.operand < 0 || inst.operand >= oscc::codegen::INVALID_SYMBOL_INDEX) {
                            add_error("invalid global index in " + object.path);
                            return {};
                        }
                        const uint32_t old_index = static_cast<uint32_t>(inst.operand);
                        auto it = remap.global_remap.find(old_index);
                        if (it == remap.global_remap.end()) {
                            add_error("unresolved global reference in " + object.path);
                            return {};
                        }
                        inst.operand = it->second;
                    }

                    final_instructions.push_back(inst);
                }

                // Write function header
                runtime::FunctionHeader& fh = final_functions[final_func_index];
                fh.instruction_offset = new_inst_offset;
                fh.instruction_count = inst_count;
                fh.parameter_count = src_func.parameter_count;
                fh.frame_size = src_func.frame_size;
            }
        }

        // ==================== SYNTHETIC ENTRY ====================

        {
            const uint32_t new_inst_offset =
                static_cast<uint32_t>(final_instructions.size()) * sizeof(runtime::Instruction);

            std::vector<runtime::Instruction> invoke_main_instructions;
            invoke_main_instructions.reserve(objects.size() * 2 + 2);

            for (int32_t init_index : object_init_final_indices) {
                if (init_index < 0) {
                    continue;
                }

                runtime::Instruction call_init{};
                call_init.opcode = static_cast<uint8_t>(shared::vm::Opcode::CALL);
                call_init.operand = init_index;
                invoke_main_instructions.push_back(call_init);

                runtime::Instruction pop_init_result{};
                pop_init_result.opcode = static_cast<uint8_t>(shared::vm::Opcode::POP);
                pop_init_result.operand = 0;
                invoke_main_instructions.push_back(pop_init_result);
            }

            runtime::Instruction call_main{};
            call_main.opcode = static_cast<uint8_t>(shared::vm::Opcode::CALL);
            call_main.operand = main_it->second.final_index;
            invoke_main_instructions.push_back(call_main);

            runtime::Instruction ret{};
            ret.opcode = static_cast<uint8_t>(shared::vm::Opcode::RET);
            ret.operand = 0;
            invoke_main_instructions.push_back(ret);

            runtime::FunctionHeader& entry = final_functions[invoke_main_index];
            entry.instruction_offset = new_inst_offset;
            entry.instruction_count = static_cast<uint32_t>(invoke_main_instructions.size());
            entry.parameter_count = 0;
            entry.frame_size = 0;

            final_instructions.insert(
                final_instructions.end(),
                invoke_main_instructions.begin(),
                invoke_main_instructions.end()
            );
        }

        // ==================== BUILD IMAGE ====================

        const uint32_t entry_function = static_cast<uint32_t>(invoke_main_index);

        runtime::ImageHeader image_header{};
        image_header.magic = runtime::IMAGE_MAGIC;
        image_header.version = runtime::IMAGE_VERSION;
        image_header.function_count = static_cast<uint32_t>(final_functions.size());
        image_header.entry_function = entry_function;
        image_header.functions_offset = sizeof(runtime::ImageHeader);
        image_header.instructions_offset =
            image_header.functions_offset +
            static_cast<uint32_t>(final_functions.size() * sizeof(runtime::FunctionHeader));
        image_header.strings_offset =
            image_header.instructions_offset +
            static_cast<uint32_t>(final_instructions.size() * sizeof(runtime::Instruction));
        image_header.strings_size = static_cast<uint32_t>(final_string_blob.size());

        const uint32_t image_size = image_header.strings_offset + image_header.strings_size;

        std::vector<uint8_t> image(image_size, 0);

        std::memcpy(image.data(), &image_header, sizeof(image_header));

        if (!final_functions.empty()) {
            std::memcpy(
                image.data() + image_header.functions_offset,
                final_functions.data(),
                final_functions.size() * sizeof(runtime::FunctionHeader)
            );
        }

        if (!final_instructions.empty()) {
            std::memcpy(
                image.data() + image_header.instructions_offset,
                final_instructions.data(),
                final_instructions.size() * sizeof(runtime::Instruction)
            );
        }

        if (!final_string_blob.empty()) {
            std::memcpy(
                image.data() + image_header.strings_offset,
                final_string_blob.data(),
                final_string_blob.size()
            );
        }

        return image;
    }

} // namespace oscc::linker