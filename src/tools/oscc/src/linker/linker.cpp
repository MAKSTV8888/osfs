#include <oscc/linker/linker.h>
#include <oscc/codegen/object_format.h>

#include <runtime/image.h>

#include <cstring>
#include <fstream>
#include <unordered_map>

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
            uint16_t payload_index;

            // Symbol kind
            oscc::codegen::SymbolKind kind;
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

            const size_t file_size = static_cast<size_t>(file.tellg());
            file.seekg(0);

            if (file_size < sizeof(oscc::codegen::ObjectHeader)) {
                add_error("object file too small: " + path);
                return {};
            }

            ObjectFile object;
            object.path = path;
            object.data.resize(file_size);
            file.read(reinterpret_cast<char*>(object.data.data()), file_size);

            object.header = reinterpret_cast<const oscc::codegen::ObjectHeader*>(
                object.data.data()
                );

            if (object.header->magic != oscc::codegen::OBJECT_MAGIC) {
                add_error("invalid object file magic: " + path);
                return {};
            }

            if (object.header->version != oscc::codegen::OBJECT_VERSION) {
                add_error("unsupported object file version: " + path);
                return {};
            }

            objects.push_back(std::move(object));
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

                if (kind == oscc::codegen::SymbolKind::FUNCTION) {
                    resolved.final_index = next_function_index++;
                }
                else {
                    resolved.final_index = next_global_index++;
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
            std::unordered_map<uint16_t, int32_t> function_remap;
            std::unordered_map<uint16_t, int32_t> global_remap;
        };

        std::vector<RemapTable> remap_tables(objects.size());

        for (uint32_t obj_idx = 0; obj_idx < objects.size(); ++obj_idx) {
            const auto& object = objects[obj_idx];
            const auto* symbols = get_symbols(object);
            auto& remap = remap_tables[obj_idx];

            for (uint32_t sym_idx = 0; sym_idx < object.header->symbol_count; ++sym_idx) {
                const auto& symbol = symbols[sym_idx];
                const auto binding = static_cast<oscc::codegen::SymbolBinding>(symbol.binding);
                const auto kind = static_cast<oscc::codegen::SymbolKind>(symbol.kind);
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

                if (kind == oscc::codegen::SymbolKind::FUNCTION) {
                    remap.function_remap[symbol.object_index] = resolved.final_index;
                }
                else {
                    remap.global_remap[symbol.object_index] = resolved.final_index;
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

        uint32_t instruction_offset = 0;
        uint32_t string_offset = 0;

        for (uint32_t obj_idx = 0; obj_idx < objects.size(); ++obj_idx) {
            const auto& object = objects[obj_idx];
            const auto* symbols = get_symbols(object);
            const auto* functions = get_functions(object);
            const auto* instructions = get_instructions(object);
            const auto& remap = remap_tables[obj_idx];

            // String remap: old string index -> new string offset
            const uint32_t string_base_offset = static_cast<uint32_t>(final_string_blob.size());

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
                    object.header->init_function_payload_index == static_cast<uint16_t>(func_idx)) {
                    final_func_index = object_init_final_indices[obj_idx];
                }
                else {
                    for (uint32_t sym_idx = 0; sym_idx < object.header->symbol_count; ++sym_idx) {
                        const auto& symbol = symbols[sym_idx];
                        const auto kind = static_cast<oscc::codegen::SymbolKind>(symbol.kind);
                        const auto binding = static_cast<oscc::codegen::SymbolBinding>(symbol.binding);

                        if (kind == oscc::codegen::SymbolKind::FUNCTION &&
                            binding == oscc::codegen::SymbolBinding::EXPORT &&
                            symbol.payload_index == func_idx) {
                            auto remap_it = remap.function_remap.find(symbol.object_index);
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

                    // Patch CALL operands
                    if (opcode == shared::vm::Opcode::CALL) {
                        const uint16_t old_index = static_cast<uint16_t>(inst.operand);
                        auto it = remap.function_remap.find(old_index);
                        if (it != remap.function_remap.end()) {
                            inst.operand = it->second;
                        }
                        else {
                            add_error("internal error: unresolved CALL in " + object.path);
                            return {};
                        }
                    }

                    // Patch LOAD_GLOBAL / STORE_GLOBAL operands
                    if (opcode == shared::vm::Opcode::LOAD_GLOBAL ||
                        opcode == shared::vm::Opcode::STORE_GLOBAL) {
                        const uint16_t old_index = static_cast<uint16_t>(inst.operand);
                        auto it = remap.global_remap.find(old_index);
                        if (it != remap.global_remap.end()) {
                            inst.operand = it->second;
                        }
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