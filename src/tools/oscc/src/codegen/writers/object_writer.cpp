#include <oscc/codegen/object_writer.h>
#include <oscc/codegen/object_format.h>

#include <runtime/image.h>

#include <cstring>
#include <unordered_map>

namespace oscc::codegen {

    std::vector<uint8_t> ObjectWriter::write_object(
        const oscc::vm::BytecodeModule& module,
        const oscc::frontend::Program& program,
        const std::vector<std::string>& string_table
    ) {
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
        std::unordered_map<std::string, uint16_t> function_payload_indices;
        uint16_t payload_index = 0;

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
            symbol.object_index = static_cast<uint16_t>(i);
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
            symbol.object_index = static_cast<uint16_t>(i);
            symbol.payload_index = INVALID_SYMBOL_INDEX;
            symbol.reserved = 0;
            symbol.parameter_count = 0;

            if (global->is_extern) {
                symbol.binding = static_cast<uint8_t>(SymbolBinding::IMPORT);
            }
            else {
                symbol.binding = static_cast<uint8_t>(SymbolBinding::EXPORT);
            }

            symbols.push_back(symbol);
        }

        // ==================== FUNCTIONS ====================

        std::vector<ObjectFunctionEntry> function_entries;
        std::vector<runtime::Instruction> all_instructions;

        uint32_t instruction_offset = 0;

        for (const auto& bytecode_function : module.functions) {
            ObjectFunctionEntry entry{};
            entry.instruction_offset = instruction_offset;
            entry.instruction_count = static_cast<uint32_t>(bytecode_function.instructions.size());
            entry.parameter_count = bytecode_function.parameter_count;
            entry.frame_size = bytecode_function.frame_size;

            function_entries.push_back(entry);

            for (const auto& instruction : bytecode_function.instructions) {
                runtime::Instruction out{};
                out.opcode = static_cast<uint8_t>(instruction.opcode);
                out.operand = instruction.operand;
                all_instructions.push_back(out);
            }

            instruction_offset += static_cast<uint32_t>(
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
            ? static_cast<uint16_t>(module.init_function_index)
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