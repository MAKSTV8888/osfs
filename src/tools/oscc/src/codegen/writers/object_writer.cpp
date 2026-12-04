#include <oscc/codegen/object_writer.h>
#include <oscc/codegen/object_format.h>

#include <runtime/image.h>
#include <runtime/exec_context.h>

#include <cstring>
#include <unordered_map>

namespace oscc::codegen {
    namespace {
        // Deterministic, collision-free ABI description, not a hash. By-value
        // aggregates include their complete field trees; pointers retain the
        // pointee tag without requiring its definition in every module.
        bool abi_type(
            const frontend::Program& program, const frontend::Type& t, std::string& out, unsigned depth = 0
        ) {
            using frontend::TypeKind;
            if (depth > 128 || out.size() > 1024 * 1024) {
                return false;
            }
            auto number = [&](uint64_t n) {
                out += std::to_string(n);
                out += ':';
            };
            out += 'T';
            number(static_cast<unsigned>(t.kind));
            number(t.pointer_depth);
            number(t.array_pointer_depth);
            number(t.array_extents.size());
            for (uint32_t extent : t.array_extents) {
                number(extent);
            }
            bool has_gaps = false;
            for (size_t i = 0; i + 1 < t.array_extents.size(); ++i)
                has_gaps = has_gaps || frontend::array_pointer_gap(t, i) != 0;
            if (has_gaps) {
                out += 'G';
                for (size_t i = 0; i + 1 < t.array_extents.size(); ++i)
                    number(frontend::array_pointer_gap(t, i));
            }
            number(t.is_unsigned ? 1 : 0);
            number(t.is_const ? 1 : 0);
            number(t.is_pointee_const ? 1 : 0);
            number(t.is_volatile ? 1 : 0);
            number(t.is_pointee_volatile ? 1 : 0);
            for (uint32_t i = 0; i + 1 < t.pointer_depth; ++i) {
                number(i < t.deeper_const.size() && t.deeper_const[i] ? 1 : 0);
                number(i < t.deeper_volatile.size() && t.deeper_volatile[i] ? 1 : 0);
            }
            number(t.struct_name.size());
            out += t.struct_name;
            if (t.kind == TypeKind::FUNCTION_POINTER) {
                if (!t.fn_return_type) {
                    return false;
                }
                frontend::Type return_type = *t.fn_return_type;
                return_type.is_const = false;
                return_type.is_volatile = false;
                if (!abi_type(program, return_type, out, depth + 1)) {
                    return false;
                }
                if (t.fn_is_variadic) out += 'V';
                number(t.fn_param_types.size());
                for (auto p : t.fn_param_types) {
                    p.is_const = false; // Top-level parameter qualifiers do not affect function type.
                    p.is_volatile = false;
                    if (!abi_type(program, p, out, depth + 1)) {
                        return false;
                    }
                }
            }
            if (!t.pointer_depth && (t.kind == TypeKind::STRUCT || t.kind == TypeKind::UNION)) {
                const std::vector<frontend::StructField>* fields = nullptr;
                uint8_t packing = 8;
                if (t.kind == TypeKind::STRUCT) {
                    for (const auto& def : program.structs) {
                        if (def && def->name == t.struct_name) {
                            fields = &def->fields;
                            packing = def->packing;
                            break;
                        }
                    }
                }
                else {
                    for (const auto& def : program.unions) {
                        if (def && def->name == t.struct_name) {
                            fields = &def->fields;
                            packing = def->packing;
                            break;
                        }
                    }
                }
                if (!fields) {
                    return false;
                }
                if (packing != 8) {
                    out += 'P';
                    number(packing);
                }
                number(fields->size());
                for (const auto& field : *fields) {
                    number(field.name.size());
                    out += field.name;
                    number(field.array_size);
                    if (field.is_flexible_array) out += 'F';
                    if (field.bit_width >= 0) {
                        out += 'B';
                        number(static_cast<uint32_t>(field.bit_width));
                    }
                    if (!abi_type(program, field.type, out, depth + 1)) {
                        return false;
                    }
                }
            }
            return out.size() <= 1024 * 1024;
        }
        bool abi_function(const frontend::Program& program, const frontend::Function& f, std::string& out) {
            out = f.is_variadic ? "FV" : "F";
            frontend::Type return_type = f.return_type;
            return_type.is_const = false;
            return_type.is_volatile = false;
            if (!abi_type(program, return_type, out)) {
                return false;
            }
            out += std::to_string(f.parameters.size()) + ':';
            for (const auto& p : f.parameters) {
                frontend::Type parameter_type = p.type;
                parameter_type.is_const = false;
                parameter_type.is_volatile = false;
                if (!abi_type(program, parameter_type, out)) {
                    return false;
                }
            }
            return true;
        }
        bool abi_global(const frontend::Program& program, const frontend::GlobalVar& g, std::string& out) {
            out = g.is_incomplete_array ? "G?:" : "G" + std::to_string(g.array_size) + ':';
            return abi_type(program, g.type, out);
        }
    } // namespace

    std::vector<uint8_t> ObjectWriter::write_object(
        const oscc::vm::BytecodeModule& module,
        const oscc::frontend::Program& program,
        const std::vector<std::string>& string_table
    ) {
        // Current writer limits output to 4 GiB even though CPOB fields are wider.
        // Reject oversized modules rather than silently truncating references.
        if (!module.valid || program.functions.size() > INVALID_SYMBOL_INDEX ||
            program.globals.size() > INVALID_SYMBOL_INDEX || module.functions.size() > INVALID_SYMBOL_INDEX ||
            string_table.size() > INT32_MAX || module.global_indices.size() != program.globals.size() ||
            module.global_sizes.size() != program.globals.size() ||
            module.global_byte_sizes.size() != program.globals.size() ||
            module.named_global_slot_count > module.global_slot_count ||
            module.global_slot_count > runtime::MAX_GLOBALS ||
            (module.init_function_index >= 0 &&
             static_cast<size_t>(module.init_function_index) >= module.functions.size())) {
            return {};
        }
        std::vector<std::string> function_signatures(program.functions.size());
        std::vector<std::string> global_signatures(program.globals.size());
        uint64_t signature_bytes = 0;
        for (size_t i = 0; i < program.functions.size(); ++i) {
            if (!program.functions[i] ||
                !abi_function(program, *program.functions[i], function_signatures[i])) {
                return {};
            }
            signature_bytes += function_signatures[i].size();
        }
        for (size_t i = 0; i < program.globals.size(); ++i) {
            if (!program.globals[i] || !abi_global(program, *program.globals[i], global_signatures[i])) {
                return {};
            }
            signature_bytes += global_signatures[i].size();
        }
        if (signature_bytes > UINT32_MAX) {
            return {};
        }
        // Reserve a conservative upper bound for generated local slot names.
        uint64_t names_size =
            uint64_t{ module.global_slot_count - module.named_global_slot_count } * 32 + signature_bytes;
        for (const auto& f : program.functions) {
            if (!f || f->name.size() > UINT32_MAX || f->parameters.size() > UINT32_MAX) {
                return {};
            }
            names_size += f->name.size();
            if (names_size > UINT32_MAX) {
                return {};
            }
        }
        for (const auto& g : program.globals) {
            if (!g || g->name.size() > UINT32_MAX) {
                return {};
            }
            names_size += g->name.size();
            if (names_size > UINT32_MAX) {
                return {};
            }
        }
        uint64_t instruction_count = 0;
        for (const auto& f : module.functions) {
            instruction_count += f.instructions.size();
            if (instruction_count > UINT32_MAX / sizeof(runtime::Instruction)) {
                return {};
            }
            for (const auto& instruction : f.instructions) {
                if (instruction.function_relocation && instruction.opcode != shared::vm::Opcode::PUSH_CONST) {
                    return {};
                }
            }
        }
        uint64_t strings_size = 0;
        for (const auto& str : string_table) {
            if (str.size() > UINT32_MAX) {
                return {};
            }
            strings_size += sizeof(uint32_t) + str.size();
            if (strings_size > UINT32_MAX) {
                return {};
            }
        }
        const uint64_t upper_size =
            sizeof(ObjectHeader) +
            (program.functions.size() + module.global_slot_count) * sizeof(SymbolEntry) +
            module.functions.size() * sizeof(ObjectFunctionEntry) +
            instruction_count * sizeof(runtime::Instruction) + strings_size + names_size;
        if (upper_size > UINT32_MAX) {
            return {};
        }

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

        // Compiler-only builtins are checked declarations, not linkable imports.
        // Add function symbols
        for (size_t i = 0; i < program.functions.size(); ++i) {
            const auto& function = program.functions[i];
            if (!function || function->name == "__builtin_va_start") {
                continue;
            }

            SymbolEntry symbol{};
            symbol.name_offset = intern_name(function->name);
            symbol.name_length = static_cast<uint32_t>(function->name.size());
            symbol.kind = static_cast<uint8_t>(SymbolKind::FUNCTION);
            if (i >= module.function_indices.size()) {
                return {};
            }
            symbol.object_index = module.function_indices[i];
            symbol.reserved = 0;
            const bool aggregate_return = function->return_type.pointer_depth == 0 &&
                                          (function->return_type.kind == frontend::TypeKind::STRUCT ||
                                           function->return_type.kind == frontend::TypeKind::UNION);
            symbol.parameter_count =
                static_cast<uint32_t>(function->parameters.size()) + (aggregate_return ? 1u : 0u) +
                (function->is_variadic ? 1u : 0u);
            symbol.signature_offset = intern_name(function_signatures[i]);
            symbol.signature_length = function_signatures[i].size();

            if (function->is_extern) {
                symbol.binding = static_cast<uint8_t>(SymbolBinding::IMPORT);
                symbol.payload_index = INVALID_SYMBOL_INDEX;
            }
            else {
                symbol.binding =
                    static_cast<uint8_t>(function->is_static ? SymbolBinding::LOCAL : SymbolBinding::EXPORT);
                if (function->is_static) {
                    symbol.signature_offset = 0;
                    symbol.signature_length = 0;
                }

                auto it = function_payload_indices.find(function->name);
                symbol.payload_index =
                    (it != function_payload_indices.end()) ? it->second : INVALID_SYMBOL_INDEX;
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
            if (global->is_incomplete_array && !global->is_extern) return {};
            symbol.object_index = module.global_indices[i];
            symbol.payload_index = INVALID_SYMBOL_INDEX;
            symbol.reserved = module.global_byte_sizes[i];
            symbol.parameter_count = module.global_sizes[i];
            symbol.signature_offset = intern_name(global_signatures[i]);
            symbol.signature_length = global_signatures[i].size();
            if (!symbol.reserved || uint64_t{ symbol.reserved } > uint64_t{ symbol.parameter_count } * 8 ||
                symbol.parameter_count != (uint64_t{ symbol.reserved } + 7) / 8 || !symbol.parameter_count ||
                symbol.object_index >= module.named_global_slot_count ||
                symbol.parameter_count > module.named_global_slot_count - symbol.object_index) {
                return {};
            }

            if (global->is_extern) {
                symbol.binding = static_cast<uint8_t>(SymbolBinding::IMPORT);
            }
            else {
                symbol.binding =
                    static_cast<uint8_t>(global->is_static ? SymbolBinding::LOCAL : SymbolBinding::EXPORT);
                if (global->is_static) {
                    symbol.signature_offset = 0;
                    symbol.signature_length = 0;
                }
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
                out.opcode = instruction.function_relocation ? OBJECT_FUNCTION_ADDRESS
                                                             : static_cast<uint8_t>(instruction.opcode);
                out.operand = instruction.operand;
                all_instructions.push_back(out);
            }

            instruction_offset +=
                static_cast<uint64_t>(bytecode_function.instructions.size() * sizeof(runtime::Instruction));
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

            string_blob.insert(string_blob.end(), str.begin(), str.end());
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
            header.symbols_offset + static_cast<uint32_t>(symbols.size() * sizeof(SymbolEntry));

        header.instructions_offset =
            header.functions_offset +
            static_cast<uint32_t>(function_entries.size() * sizeof(ObjectFunctionEntry));

        header.strings_offset = header.instructions_offset +
                                static_cast<uint32_t>(all_instructions.size() * sizeof(runtime::Instruction));

        header.strings_size = static_cast<uint32_t>(string_blob.size());

        header.names_offset = header.strings_offset + header.strings_size;

        header.names_size = static_cast<uint32_t>(name_blob.size());

        header.init_function_payload_index = (module.init_function_index >= 0)
                                                 ? static_cast<uint32_t>(module.init_function_index)
                                                 : INVALID_SYMBOL_INDEX;

        header.reserved = 0;

        const uint32_t total_size = header.names_offset + header.names_size;

        // ==================== SERIALIZE ====================

        std::vector<uint8_t> output(total_size, 0);

        std::memcpy(output.data(), &header, sizeof(header));

        if (!symbols.empty()) {
            std::memcpy(
                output.data() + header.symbols_offset, symbols.data(), symbols.size() * sizeof(SymbolEntry)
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
            std::memcpy(output.data() + header.strings_offset, string_blob.data(), string_blob.size());
        }

        if (!name_blob.empty()) {
            std::memcpy(output.data() + header.names_offset, name_blob.data(), name_blob.size());
        }

        return output;
    }

} // namespace oscc::codegen