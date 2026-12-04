#include <oscc/semantic/semantic_analyzer.h>
#include <oscc/target_model/aggregate_resolver.h>
#include <limits>

namespace oscc::semantic {

    // ==================== COLLECTION ====================

    bool SemanticAnalyzer::collect_functions(const oscc::frontend::Program& program) {
        bool success = true;

        for (const auto& function : program.functions) {
            if (!function) {
                continue;
            }

            if (_functions.find(function->name) != _functions.end()) {
                report_error(
                    "function '" + function->name + "' is already defined",
                    function->line,
                    function->column
                );
                success = false;
                continue;
            }

            FunctionSymbol symbol;
            symbol.return_type = function->return_type;
            symbol.is_variadic = function->is_variadic;

            for (const auto& parameter : function->parameters) {
                symbol.parameter_types.push_back(parameter.type);
            }

            _functions.emplace(function->name, std::move(symbol));
        }

        return success;
    }

    void SemanticAnalyzer::collect_structs(const oscc::frontend::Program& program) {
        for (const auto& struct_def : program.structs) {
            if (!struct_def) {
                continue;
            }

            if (_structs.find(struct_def->name) != _structs.end()) {
                report_error(
                    "struct '" + struct_def->name + "' is already defined",
                    struct_def->line,
                    struct_def->column
                );
                continue;
            }

            StructSymbol symbol{};
            symbol.name = struct_def->name;
            symbol.fields = struct_def->fields;
            symbol.total_size = 0;

            target::AggregateLayout layout;
            std::string error;
            if (!target::resolve_aggregate_layout(program, oscc::frontend::TypeKind::STRUCT, symbol.name, layout, error) ||
                layout.size > (std::numeric_limits<uint32_t>::max)()) {
                report_error("invalid layout for struct '" + symbol.name + "': " + error, struct_def->line, struct_def->column);
            } else {
                symbol.total_size = static_cast<uint32_t>(layout.size);
                for (const auto offset : layout.offsets) symbol.offsets.push_back(static_cast<uint32_t>(offset));
                symbol.bit_offsets = layout.bit_offsets;
            }

            _structs.emplace(struct_def->name, std::move(symbol));
        }
    }

    void SemanticAnalyzer::collect_enums(const oscc::frontend::Program& program) {
        for (const auto& enum_def : program.enums) {
            if (!enum_def) {
                continue;
            }

            if (_enums.find(enum_def->name) != _enums.end()) {
                report_error(
                    "enum '" + enum_def->name + "' is already defined",
                    enum_def->line,
                    enum_def->column
                );
                continue;
            }

            EnumSymbol symbol{};
            symbol.name = enum_def->name;
            symbol.is_class = enum_def->is_class;

            for (const auto& val : enum_def->values) {
                symbol.values.emplace(val.name, val.value);
            }

            _enums.emplace(enum_def->name, std::move(symbol));

            if (!enum_def->is_class) {
                for (const auto& val : enum_def->values) {
                    oscc::frontend::Type enum_type{
                        oscc::frontend::TypeKind::ENUM,
                        0,
                        enum_def->name
                    };

                    if (_globals.find(val.name) != _globals.end()) {
                        report_error(
                            "enum value '" + val.name + "' conflicts with existing symbol",
                            enum_def->line,
                            enum_def->column
                        );
                        continue;
                    }

                    _globals.emplace(val.name, VariableSymbol{ enum_type, false, 0, false, true });
                }
            }
        }
    }

    void SemanticAnalyzer::collect_unions(const oscc::frontend::Program& program) {
        for (const auto& union_def : program.unions) {
            if (!union_def) {
                continue;
            }

            if (_unions.find(union_def->name) != _unions.end()) {
                report_error(
                    "union '" + union_def->name + "' is already defined",
                    union_def->line,
                    union_def->column
                );
                continue;
            }

            UnionSymbol symbol{};
            symbol.name = union_def->name;
            symbol.fields = union_def->fields;
            symbol.total_size = 0;

            target::AggregateLayout layout;
            std::string error;
            if (!target::resolve_aggregate_layout(program, oscc::frontend::TypeKind::UNION, symbol.name, layout, error) ||
                layout.size > (std::numeric_limits<uint32_t>::max)()) {
                report_error("invalid layout for union '" + symbol.name + "': " + error, union_def->line, union_def->column);
            } else {
                symbol.total_size = static_cast<uint32_t>(layout.size);
                for (const auto offset : layout.offsets) symbol.offsets.push_back(static_cast<uint32_t>(offset));
                symbol.bit_offsets = layout.bit_offsets;
            }

            _unions.emplace(union_def->name, std::move(symbol));
        }
    }

    // ==================== LOOKUP ====================

    bool SemanticAnalyzer::declare_variable(
        const std::string& name,
        oscc::frontend::Type type,
        bool is_array,
        uint32_t array_size,
        bool static_storage
    ) {
        if (_scopes.empty()) {
            push_scope();
        }

        auto& scope = _scopes.back();

        if (scope.find(name) != scope.end()) {
            return false;
        }

        scope.emplace(name, VariableSymbol{ type, is_array, array_size, static_storage });
        return true;
    }

    bool SemanticAnalyzer::lookup_variable_symbol(const std::string& name, VariableSymbol& out_symbol) const {
        for (auto it = _scopes.rbegin(); it != _scopes.rend(); ++it) {
            auto found = it->find(name);
            if (found != it->end()) {
                out_symbol = found->second;
                return true;
            }
        }

        auto global_found = _globals.find(name);
        if (global_found != _globals.end()) {
            out_symbol = global_found->second;
            const size_t visible_order = _current_function ? _current_function->source_order : _global_initializer_order;
            if (visible_order && _program && !out_symbol.is_enum_constant) {
                for (const auto& global : _program->globals) {
                    if (!global || global->name != name || global->declarations.empty()) continue;
                    const oscc::frontend::GlobalDeclarationType* visible = nullptr;
                    for (const auto& declaration : global->declarations) {
                        if (declaration.source_order <= visible_order) visible = &declaration;
                    }
                    if (!visible) return false;
                    out_symbol.type = visible->type;
                    out_symbol.is_array = visible->array_size || visible->is_incomplete_array;
                    out_symbol.array_size = visible->array_size;
                    break;
                }
            }
            return true;
        }

        return false;
    }

    bool SemanticAnalyzer::lookup_variable(const std::string& name, oscc::frontend::Type& out_type) const {
        VariableSymbol symbol{};
        if (!lookup_variable_symbol(name, symbol)) {
            return false;
        }

        out_type = symbol.type;

        if (symbol.is_array) {
            oscc::frontend::add_pointer(out_type);
            if (!out_type.array_extents.empty()) ++out_type.array_pointer_depth;
        }

        return true;
    }

    bool SemanticAnalyzer::lookup_function(const std::string& name, FunctionSymbol& out_symbol) const {
        auto found = _functions.find(name);
        if (found == _functions.end()) {
            return false;
        }

        out_symbol = found->second;
        return true;
    }

    bool SemanticAnalyzer::lookup_struct(const std::string& name, StructSymbol& out_symbol) const {
        auto found = _structs.find(name);
        if (found == _structs.end()) {
            return false;
        }

        out_symbol = found->second;
        return true;
    }

    bool SemanticAnalyzer::lookup_enum(const std::string& name, EnumSymbol& out_symbol) const {
        auto found = _enums.find(name);
        if (found == _enums.end()) {
            return false;
        }

        out_symbol = found->second;
        return true;
    }

    bool SemanticAnalyzer::lookup_union(const std::string& name, UnionSymbol& out_symbol) const {
        auto found = _unions.find(name);
        if (found == _unions.end()) {
            return false;
        }

        out_symbol = found->second;
        return true;
    }

} // namespace oscc::semantic