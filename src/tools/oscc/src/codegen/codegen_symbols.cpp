#include <oscc/codegen/bytecode_generator.h>
#include <oscc/target_model/aggregate_resolver.h>

namespace oscc::codegen {

    void BytecodeGenerator::collect_structs(const oscc::frontend::Program& program) {
        for (const auto& struct_def : program.structs) {
            if (!struct_def) {
                continue;
            }

            StructLayout layout{};
            layout.name = struct_def->name;
            target::AggregateLayout resolved;
            std::string error;
            if (!target::resolve_aggregate_layout(program, oscc::frontend::TypeKind::STRUCT, layout.name, resolved, error)) continue;
            layout.total_size = static_cast<uint32_t>(resolved.size);
            layout.alignment = static_cast<uint32_t>(resolved.alignment);
            layout.fields = struct_def->fields;
            for (const auto offset : resolved.offsets) layout.field_offsets.push_back(static_cast<uint32_t>(offset));

            _struct_layouts.emplace(struct_def->name, std::move(layout));
        }
    }

    void BytecodeGenerator::collect_enums(const oscc::frontend::Program& program) {
        for (const auto& enum_def : program.enums) {
            if (!enum_def) {
                continue;
            }

            for (const auto& val : enum_def->values) {
                const std::string scoped_key = enum_def->name + "::" + val.name;
                _enum_constants[scoped_key] = val.value;

                if (!enum_def->is_class) {
                    _enum_constants[val.name] = val.value;
                }
            }
        }
    }

    void BytecodeGenerator::collect_unions(const oscc::frontend::Program& program) {
        for (const auto& union_def : program.unions) {
            if (!union_def) {
                continue;
            }

            StructLayout layout{};
            layout.name = union_def->name;
            target::AggregateLayout resolved;
            std::string error;
            if (!target::resolve_aggregate_layout(program, oscc::frontend::TypeKind::UNION, layout.name, resolved, error)) continue;
            layout.total_size = static_cast<uint32_t>(resolved.size);
            layout.alignment = static_cast<uint32_t>(resolved.alignment);
            layout.fields = union_def->fields;
            for (const auto offset : resolved.offsets) layout.field_offsets.push_back(static_cast<uint32_t>(offset));

            _union_layouts.emplace(union_def->name, std::move(layout));
        }
    }

    bool BytecodeGenerator::lookup_struct(const std::string& name, StructLayout& out_layout) const {
        auto found = _struct_layouts.find(name);
        if (found == _struct_layouts.end()) {
            return false;
        }

        out_layout = found->second;
        return true;
    }

    bool BytecodeGenerator::get_field_offset(
        const std::string& struct_name,
        const std::string& field_name,
        uint32_t& out_offset,
        oscc::frontend::Type& out_type
    ) const {
        auto found = _struct_layouts.find(struct_name);

        if (found == _struct_layouts.end()) {
            auto union_found = _union_layouts.find(struct_name);

            if (union_found == _union_layouts.end()) {
                return false;
            }

            const auto& layout = union_found->second;

            for (size_t i = 0; i < layout.fields.size(); ++i) {
                if (layout.fields[i].name == field_name) {
                    out_offset = 0;
                    out_type = layout.fields[i].type;
                    return true;
                }
            }

            return false;
        }

        const auto& layout = found->second;

        for (size_t i = 0; i < layout.fields.size(); ++i) {
            if (layout.fields[i].name == field_name) {
                out_offset = layout.field_offsets[i];
                out_type = layout.fields[i].type;
                return true;
            }
        }

        return false;
    }

} // namespace oscc::codegen