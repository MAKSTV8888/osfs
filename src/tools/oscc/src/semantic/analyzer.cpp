#include <oscc/semantic/semantic_analyzer.h>
#include <runtime/exec_context.h>

namespace oscc::semantic {

    namespace {

        oscc::frontend::Type make_type(oscc::frontend::TypeKind kind, uint32_t pointer_depth = 0) {
            return oscc::frontend::Type{ kind, pointer_depth };
        }

        oscc::frontend::Type make_int_type() {
            return make_type(oscc::frontend::TypeKind::INT);
        }

    } // namespace

    bool SemanticAnalyzer::analyze(const oscc::frontend::Program& program, const std::string& file) {
        reset();

        _current_file = file;
        _program = &program;

        collect_functions(program);
        collect_structs(program);
        collect_enums(program);
        collect_unions(program);

        for (const auto& global : program.globals) {
            if (!global) {
                continue;
            }

            if (is_void_type(global->type)) {
                report_error(
                    "global variable '" + global->name + "' cannot have type void",
                    global->line,
                    global->column
                );
                continue;
            }

            if (_globals.find(global->name) != _globals.end()) {
                report_error(
                    "global variable '" + global->name + "' is already defined", global->line, global->column
                );
                continue;
            }

            if ((global->array_size || (!global->type.array_extents.empty() && !global->type.array_pointer_depth)) &&
                has_flexible_array(global->type)) {
                report_error("array element cannot contain a flexible array member", global->line, global->column);
            }
            if (!_allow_extended_aggregates && (global->array_size || is_aggregate_type(global->type))) {
                const uint64_t bytes = uint64_t{ compute_type_size(global->type) } *
                                       (global->array_size ? global->array_size : 1);
                if (!bytes || bytes > uint64_t{ runtime::MAX_GLOBALS } * 8) {
                    report_error(
                        "global object exceeds available global storage or has unknown type",
                        global->line,
                        global->column
                    );
                }
            }
            _globals.emplace(
                global->name,
                VariableSymbol{ global->type, global->array_size != 0 || global->is_incomplete_array,
                                global->array_size, true }
            );

            if (global->is_extern) {
                if (global->initializer) {
                    report_error(
                        "extern variable '" + global->name + "' cannot have an initializer",
                        global->line,
                        global->column
                    );
                }

                continue;
            }

        }

        // Register every canonical global before analyzing initializers; source
        // visibility is still checked against each declaration's recorded order.
        for (const auto& global : program.globals) {
            if (global && !global->is_extern && global->initializer) {
                _global_initializer_order = global->source_order;
                const oscc::frontend::GlobalDeclarationType* declared = nullptr;
                for (const auto& entry : global->declarations) {
                    if (entry.source_order == global->source_order) declared = &entry;
                }
                analyze_initializer(*global->initializer, declared ? declared->type : global->type,
                                    declared ? declared->array_size : global->array_size);
                _global_initializer_order = 0;
            }
        }

        for (const auto& function : program.functions) {
            if (!function) {
                continue;
            }
            if (function->name == "__builtin_va_start") {
                const bool valid = function->is_extern && !function->is_static && function->is_variadic &&
                    function->return_type.kind == oscc::frontend::TypeKind::VOID &&
                    function->return_type.pointer_depth == 0 && function->parameters.size() == 1 &&
                    function->parameters[0].type.kind == oscc::frontend::TypeKind::CHAR &&
                    function->parameters[0].type.pointer_depth == 1 &&
                    !function->parameters[0].type.is_pointee_const &&
                    !function->parameters[0].type.is_pointee_volatile;
                if (!valid) {
                    report_error("invalid __builtin_va_start declaration", function->line, function->column);
                }
            }
            if (function->is_static && function->is_extern) {
                report_error("static function declared but not defined", function->line, function->column);
            }
            if (is_aggregate_type(function->return_type) && !compute_type_size(function->return_type)) {
                report_error(
                    "aggregate function return has incomplete or invalid type",
                    function->line,
                    function->column
                );
            }
            for (const auto& parameter : function->parameters) {
                if (is_aggregate_type(parameter.type) && !compute_type_size(parameter.type)) {
                    report_error(
                        "aggregate function parameter has incomplete or invalid type",
                        function->line,
                        function->column
                    );
                }
            }
            if (function->name == "main" && function->is_variadic) {
                report_error("main cannot be variadic", function->line, function->column);
            }
            if (function->name == "main" && is_aggregate_type(function->return_type)) {
                report_error("main cannot return an aggregate", function->line, function->column);
            }
            if (!function->is_extern) {
                analyze_function(*function);
            }
        }

        return _errors.empty();
    }

    const std::vector<oscc::frontend::CompileError>& SemanticAnalyzer::get_errors() const {
        return _errors;
    }

    void SemanticAnalyzer::reset() {
        _current_file.clear();
        _program = nullptr;
        _errors.clear();

        _current_return_type = oscc::frontend::Type{ oscc::frontend::TypeKind::VOID };
        _has_current_function = false;
        _current_function = nullptr;
        _global_initializer_order = 0;
        _in_static_initializer = false;
        _in_unevaluated_operand = false;
        _loop_depth = 0;
        _switch_depth = 0;
        _switch_labels.clear();

        _functions.clear();
        _scopes.clear();
        _globals.clear();
        _structs.clear();
        _enums.clear();
        _unions.clear();
    }

    void SemanticAnalyzer::report_error(const std::string& message, uint32_t line, uint32_t column) {
        _errors.push_back(oscc::frontend::CompileError{ message, _current_file, line, column });
    }

} // namespace oscc::semantic