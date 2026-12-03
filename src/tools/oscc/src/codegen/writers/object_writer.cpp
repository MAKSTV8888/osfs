#include <oscc/codegen/object_writer.h>
#include <oscc/codegen/object_format.h>

#include <runtime/image.h>
#include <runtime/exec_context.h>

#include <cstring>
#include <unordered_map>

namespace oscc::codegen {

    std::vector<uint8_t> ObjectWriter::write_object(
        const oscc::vm::BytecodeModule& module,
        const oscc::frontend::Program& program,
        const std::vector<std::string>& string_table
    ) {
        // Current writer limits output to 4 GiB even though CPOB v7 fields are wider.
        // Reject oversized modules rather than silently truncating references.
        if (program.functions.size() > INVALID_SYMBOL_INDEX || program.globals.size() > INVALID_SYMBOL_INDEX ||
            module.functions.size() > INVALID_SYMBOL_INDEX || string_table.size() > INT32_MAX ||
            module.global_indices.size() != program.globals.size() || module.global_sizes.size() != program.globals.size() ||
            module.global_byte_sizes.size() != program.globals.size() ||
            module.named_global_slot_count > module.global_slot_count || module.global_slot_count > runtime::MAX_GLOBALS ||
            (module.init_function_index >= 0 && static_cast<size_t>(module.init_function_index) >= module.functions.size())) return {};
        // Reserve a conservative upper bound for generated local slot names.
        uint64_t names_size = uint64_t{module.global_slot_count - module.named_global_slot_count} * 32;
        for (const auto& f : program.functions) {
            if (!f || f->name.size() > UINT32_MAX || f->parameters.size() > UINT32_MAX) return {};
            names_size += f->name.size();
            if (names_size > UINT32_MAX) return {};
        }
        for (const auto& g : program.globals) {
            if (!g || g->name.size() > UINT32_MAX) return {};
            names_size += g->name.size();
            if (names_size > UINT32_MAX) return {};
        }
        uint64_t instruction_count = 0;
        for (const auto& f : module.functions) {
            instruction_count += f.instructions.size();
            if (instruction_count > UINT32_MAX / sizeof(runtime::Instruction)) return {};
            for (const auto& instruction : f.instructions) {
                if (instruction.function_relocation && instruction.opcode != shared::vm::Opcode::PUSH_CONST) return {};
            }
        }
        uint64_t strings_size = 0;
        for (const auto& str : string_table) {
            if (str.size() > UINT32_MAX) return {};
            strings_size += sizeof(uint32_t) + str.size();
            if (strings_size > UINT32_MAX) return {};
        }
        const uint64_t upper_size = sizeof(ObjectHeader) +
            (program.functions.size() + module.global_slot_count) * sizeof(SymbolEntry) +
            module.functions.size() * sizeof(ObjectFunctionEntry) +
            instruction_count * sizeof(runtime::Instruction) + strings_size + names_size;
        if (upper_size > UINT32_MAX) return {};

        // ==================== NAME BLOB ====================

        std::vector<uint8_t> name_blob;
        std::unordered_map<std::string, uint32_t> name_offsets;

        auto intern_name = [&](const std::string& name) -> uint32_t {
            auto it = name_offsets.find(name);
            if (it != name_offsets.end()) {
                return it->second;
            }

            const uint32_t offset = static_cast<uint32_t>(name_blob.size());
            name_blob.insert(name_blob.end(), name.begin(), name.end());
            name_offsets.emplace(name, offset);
            return offset;
            };

        // ==================== SYMBOLS ====================

        std::vector<SymbolEntry> symbols;

        // Map from function name to bytecode function table index
        std::unordered_map<std::string, uint32_t> function_payload_indices;
        uint32_t payload_index = 0;

        for (const auto& function : program.functions) {
            if (!function) {
                continue;
            }

            if (!function->is_extern) {
                function_payload_indices.emplace(function->name, payload_index);
                ++payload_index;
            }
        }

        // Add function symbols
        for (size_t i = 0; i < program.functions.size(); ++i) {
            const auto& function = program.functions[i];
            if (!function) {
                continue;
            }

            SymbolEntry symbol{};
            symbol.name_offset = intern_name(function->name);
            symbol.name_length = static_cast<uint32_t>(function->name.size());
            symbol.kind = static_cast<uint8_t>(SymbolKind::FUNCTION);
            symbol.object_index = static_cast<uint32_t>(i);
            symbol.reserved = 0;
            symbol.parameter_count = static_cast<uint32_t>(function->parameters.size());

            if (function->is_extern) {
                symbol.binding = static_cast<uint8_t>(SymbolBinding::IMPORT);
                symbol.payload_index = INVALID_SYMBOL_INDEX;
            }
            else {
                symbol.binding = static_cast<uint8_t>(SymbolBinding::EXPORT);

                auto it = function_payload_indices.find(function->name);
                symbol.payload_index =
                    (it != function_payload_indices.end())
                    ? it->second
                    : INVALID_SYMBOL_INDEX;
            }

            symbols.push_back(symbol);
        }

        // Add global symbols
        for (size_t i = 0; i < program.globals.size(); ++i) {
            const auto& global = program.globals[i];
            if (!global) {
                continue;
            }

            SymbolEntry symbol{};
            symbol.name_offset = intern_name(global->name);
            symbol.name_length = static_cast<uint32_t>(global->name.size());
            symbol.kind = static_cast<uint8_t>(SymbolKind::GLOBAL);
            symbol.object_index = module.global_indices[i];
            symbol.payload_index = INVALID_SYMBOL_INDEX;
            symbol.reserved = module.global_byte_sizes[i];
            symbol.parameter_count = module.global_sizes[i];
            if (!symbol.reserved || uint64_t{symbol.reserved} > uint64_t{symbol.parameter_count} * 8 ||
                symbol.parameter_count != (uint64_t{symbol.reserved} + 7) / 8 ||
                !symbol.parameter_count || symbol.object_index >= module.named_global_slot_count ||
                symbol.parameter_count > module.named_global_slot_count - symbol.object_index) return {};

            if (global->is_extern) {
                symbol.binding = static_cast<uint8_t>(SymbolBinding::IMPORT);
            }
            else {
                symbol.binding = static_cast<uint8_t>(SymbolBinding::EXPORT);
            }

            symbols.push_back(symbol);
        }

        // Function-local static values and their initialization flags occupy
        // private global slots. They need object-local relocations too.
        for (uint32_t i = module.named_global_slot_count; i < module.global_slot_count; ++i) {
            const std::string name = "@local_global_" + std::to_string(i);
            SymbolEntry symbol{};
            symbol.name_offset = intern_name(name);
            symbol.name_length = static_cast<uint32_t>(name.size());
            symbol.kind = static_cast<uint8_t>(SymbolKind::GLOBAL);
            symbol.binding = static_cast<uint8_t>(SymbolBinding::LOCAL);
            symbol.object_index = static_cast<uint32_t>(i);
            symbol.payload_index = INVALID_SYMBOL_INDEX;
            symbol.reserved = 8;
            symbol.parameter_count = 1;
            symbols.push_back(symbol);
        }

        // ==================== FUNCTIONS ====================

        std::vector<ObjectFunctionEntry> function_entries;
        std::vector<runtime::Instruction> all_instructions;

        uint64_t instruction_offset = 0;

        for (const auto& bytecode_function : module.functions) {
            ObjectFunctionEntry entry{};
            entry.instruction_offset = instruction_offset;
            entry.instruction_count = static_cast<uint32_t>(bytecode_function.instructions.size());
            entry.parameter_count = bytecode_function.parameter_count;
            entry.frame_size = bytecode_function.frame_size;

            function_entries.push_back(entry);

            for (const auto& instruction : bytecode_function.instructions) {
                runtime::Instruction out{};
                out.opcode = instruction.function_relocation
                    ? OBJECT_FUNCTION_ADDRESS
                    : static_cast<uint8_t>(instruction.opcode);
                out.operand = instruction.operand;
                all_instructions.push_back(out);
            }

            instruction_offset += static_cast<uint64_t>(
                bytecode_function.instructions.size() * sizeof(runtime::Instruction)
                );
        }

        // ==================== RUNTIME STRING BLOB ====================

        std::vector<uint8_t> string_blob;

        for (const auto& str : string_table) {
            const uint32_t len = static_cast<uint32_t>(str.size());

            string_blob.insert(
                string_blob.end(),
                reinterpret_cast<const uint8_t*>(&len),
                reinterpret_cast<const uint8_t*>(&len) + sizeof(len)
            );

            string_blob.insert(
                string_blob.end(),
                str.begin(),
                str.end()
            );
        }

        // ==================== HEADER ====================

        ObjectHeader header{};
        header.magic = OBJECT_MAGIC;
        header.version = OBJECT_VERSION;
        header.symbol_count = static_cast<uint32_t>(symbols.size());
        header.function_count = static_cast<uint32_t>(function_entries.size());
        header.string_count = static_cast<uint32_t>(string_table.size());

        header.symbols_offset = sizeof(ObjectHeader);

        header.functions_offset =
            header.symbols_offset +
            static_cast<uint32_t>(symbols.size() * sizeof(SymbolEntry));

        header.instructions_offset =
            header.functions_offset +
            static_cast<uint32_t>(function_entries.size() * sizeof(ObjectFunctionEntry));

        header.strings_offset =
            header.instructions_offset +
            static_cast<uint32_t>(all_instructions.size() * sizeof(runtime::Instruction));

        header.strings_size = static_cast<uint32_t>(string_blob.size());

        header.names_offset =
            header.strings_offset +
            header.strings_size;

        header.names_size = static_cast<uint32_t>(name_blob.size());

        header.init_function_payload_index =
            (module.init_function_index >= 0)
            ? static_cast<uint32_t>(module.init_function_index)
            : INVALID_SYMBOL_INDEX;

        header.reserved = 0;

        const uint32_t total_size =
            header.names_offset +
            header.names_size;

        // ==================== SERIALIZE ====================

        std::vector<uint8_t> output(total_size, 0);

        std::memcpy(
            output.data(),
            &header,
            sizeof(header)
        );

        if (!symbols.empty()) {
            std::memcpy(
                output.data() + header.symbols_offset,
                symbols.data(),
                symbols.size() * sizeof(SymbolEntry)
            );
        }

        if (!function_entries.empty()) {
            std::memcpy(
                output.data() + header.functions_offset,
                function_entries.data(),
                function_entries.size() * sizeof(ObjectFunctionEntry)
            );
        }

        if (!all_instructions.empty()) {
            std::memcpy(
                output.data() + header.instructions_offset,
                all_instructions.data(),
                all_instructions.size() * sizeof(runtime::Instruction)
            );
        }

        if (!string_blob.empty()) {
            std::memcpy(
                output.data() + header.strings_offset,
                string_blob.data(),
                string_blob.size()
            );
        }

        if (!name_blob.empty()) {
            std::memcpy(
                output.data() + header.names_offset,
                name_blob.data(),
                name_blob.size()
            );
        }

        return output;
    }

} // namespace oscc::codegen