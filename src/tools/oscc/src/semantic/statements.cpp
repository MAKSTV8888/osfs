#include <oscc/semantic/semantic_analyzer.h>
#include <runtime/exec_context.h>

namespace oscc::semantic {

    void SemanticAnalyzer::analyze_initializer(
        const oscc::frontend::Expression& initializer,
        oscc::frontend::Type type,
        uint32_t count,
        uint32_t base_offset
    ) {
        using namespace oscc::frontend;
        if (count && initializer.kind == ExprKind::STRING_LITERAL) {
            const auto& string = static_cast<const StringLiteralExpr&>(initializer).value;
            if (type.kind != TypeKind::CHAR || type.pointer_depth != 0 || string.size() > count) {
                report_error(
                    "string initializer does not fit character array", initializer.line, initializer.column
                );
            }
            return;
        }
        if (initializer.kind != ExprKind::INITIALIZER_LIST) {
            if (count) {
                report_error(
                    "array initializer requires braces or a character string",
                    initializer.line,
                    initializer.column
                );
                return;
            }
            const Type value = analyze_expression(initializer);
            if (!is_assignable(type, value)) {
                report_error("incompatible initializer type", initializer.line, initializer.column);
            }
            return;
        }
        const auto& list = static_cast<const InitializerListExpr&>(initializer);
        if (count && type.kind == TypeKind::CHAR && type.pointer_depth == 0 && list.entries.size() == 1 &&
            list.entries[0].value && list.entries[0].value->kind == ExprKind::STRING_LITERAL &&
            list.entries[0].index < 0 && list.entries[0].member.empty()) {
            auto& entry = const_cast<InitializerEntry&>(list.entries[0]);
            entry.offset = base_offset;
            entry.target_type = type;
            entry.target_count = count;
            analyze_initializer(*entry.value, type, count, base_offset);
            return;
        }
        std::vector<StructField> fields;
        std::vector<uint32_t> offsets;
        std::vector<uint32_t> bit_offsets;
        const bool aggregate = !count && is_aggregate_type(type);
        if (aggregate) {
            if (type.kind == TypeKind::STRUCT) {
                StructSymbol symbol{};
                if (!lookup_struct(type.struct_name, symbol)) {
                    report_error("unknown initializer type", initializer.line, initializer.column);
                    return;
                }
                fields = symbol.fields;
                offsets = symbol.offsets;
                bit_offsets = symbol.bit_offsets;
            }
            else {
                UnionSymbol symbol{};
                if (!lookup_union(type.struct_name, symbol)) {
                    report_error("unknown initializer type", initializer.line, initializer.column);
                    return;
                }
                fields = symbol.fields;
                offsets = symbol.offsets;
                bit_offsets = symbol.bit_offsets;
            }
        }
        uint64_t next = 0;
        for (const auto& original : list.entries) {
            auto& entry = const_cast<InitializerEntry&>(original);
            if (count) {
                if (!entry.member.empty()) {
                    report_error("field designator on array", initializer.line, initializer.column);
                    continue;
                }
                if (entry.index >= 0) {
                    next = static_cast<uint64_t>(entry.index);
                }
                if (next >= count) {
                    report_error(
                        "array initializer index out of bounds", initializer.line, initializer.column
                    );
                    continue;
                }
                const uint64_t offset = uint64_t{ base_offset } + next * compute_type_size(type);
                if (offset > UINT32_MAX) {
                    report_error("initializer offset too large", initializer.line, initializer.column);
                    continue;
                }
                entry.offset = static_cast<uint32_t>(offset);
                entry.target_type = type;
                entry.target_count = 0;
                if (!entry.target_type.array_extents.empty() && entry.target_type.array_pointer_depth == 0) {
                    entry.target_count = entry.target_type.array_extents.front();
                    entry.target_type.array_extents.erase(entry.target_type.array_extents.begin());
                }
            }
            else if (aggregate) {
                if (entry.index >= 0) {
                    report_error("array designator on aggregate", initializer.line, initializer.column);
                    continue;
                }
                if (!entry.member.empty()) {
                    size_t found = 0;
                    while (found < fields.size() && fields[found].name != entry.member) {
                        ++found;
                    }
                    if (found == fields.size()) {
                        report_error(
                            "unknown initializer field '" + entry.member + "'",
                            initializer.line,
                            initializer.column
                        );
                        continue;
                    }
                    next = found;
                }
                while (next < fields.size() && fields[next].name.empty()) {
                    ++next;
                }
                if (next >= fields.size() || next >= offsets.size()) {
                    report_error("too many aggregate initializers", initializer.line, initializer.column);
                    continue;
                }
                entry.offset = base_offset + offsets[next];
                entry.target_type = fields[next].type;
                entry.target_count = fields[next].array_size;
                entry.bit_width = fields[next].bit_width;
                entry.bit_offset = next < bit_offsets.size() ? bit_offsets[next] : 0;
            }
            else {
                if (next || entry.index >= 0 || !entry.member.empty()) {
                    report_error("too many scalar initializers", initializer.line, initializer.column);
                    continue;
                }
                entry.offset = base_offset;
                entry.target_type = type;
                entry.target_count = 0;
            }
            if (entry.value) {
                analyze_initializer(*entry.value, entry.target_type, entry.target_count, entry.offset);
            }
            ++next;
            if (aggregate && type.kind == TypeKind::UNION) {
                next = fields.size();
            }
        }
    }

    void SemanticAnalyzer::analyze_function(const oscc::frontend::Function& function) {
        _current_return_type = function.return_type;
        _has_current_function = true;
        _current_function = &function;

        push_scope();

        for (const auto& parameter : function.parameters) {
            if (parameter.name.empty()) {
                report_error("function definition parameter requires a name", function.line, function.column);
                continue;
            }
            if (is_void_type(parameter.type)) {
                report_error(
                    "parameter '" + parameter.name + "' cannot have type void", function.line, function.column
                );
                continue;
            }

            if (!declare_variable(parameter.name, parameter.type)) {
                report_error(
                    "parameter '" + parameter.name + "' is already declared", function.line, function.column
                );
            }
        }

        if (function.body) {
            analyze_block(*function.body);
        }

        pop_scope();

        _has_current_function = false;
        _current_function = nullptr;
    }

    void SemanticAnalyzer::analyze_block(const oscc::frontend::BlockStmt& block) {
        push_scope();

        for (const auto& statement : block.statements) {
            if (statement) {
                analyze_statement(*statement);
            }
        }

        pop_scope();
    }

    void SemanticAnalyzer::analyze_statement(const oscc::frontend::Statement& statement) {
        using namespace oscc::frontend;

        switch (statement.kind) {
        case StmtKind::BLOCK: {
            const auto& node = static_cast<const BlockStmt&>(statement);
            analyze_block(node);
            break;
        }

        case StmtKind::DECL_GROUP: {
            const auto& node = static_cast<const DeclGroupStmt&>(statement);
            for (const auto& declaration : node.declarations) {
                if (declaration) {
                    analyze_statement(*declaration);
                }
            }
            break;
        }

        case StmtKind::VAR_DECL: {
            const auto& node = static_cast<const VarDeclStmt&>(statement);

            if (is_void_type(node.type)) {
                report_error("variable '" + node.name + "' cannot have type void", node.line, node.column);
            }

            if (is_aggregate_type(node.type)) {
                if (node.type.kind == TypeKind::STRUCT) {
                    StructSymbol symbol{};
                    if (!lookup_struct(node.type.struct_name, symbol)) {
                        report_error(
                            "unknown struct '" + node.type.struct_name + "'", node.line, node.column
                        );
                    }
                }
                else {
                    UnionSymbol symbol{};
                    if (!lookup_union(node.type.struct_name, symbol)) {
                        report_error("unknown union '" + node.type.struct_name + "'", node.line, node.column);
                    }
                }
            }

            if (!_allow_extended_aggregates && node.is_static &&
                (node.array_size > 0 || is_aggregate_type(node.type))) {
                const uint64_t bytes =
                    uint64_t{ compute_type_size(node.type) } * (node.array_size ? node.array_size : 1);
                if (bytes == 0 || bytes > uint64_t{ runtime::MAX_GLOBALS } * 8) {
                    report_error("static object exceeds available global storage", node.line, node.column);
                }
            }

            if (node.array_size > 0) {
                const uint64_t element_size = compute_type_size(node.type);
                if (!element_size || element_size * node.array_size > INT32_MAX) {
                    report_error("array object exceeds implementation limits", node.line, node.column);
                }
                if (is_void_type(node.type)) {
                    report_error("array element type cannot be void", node.line, node.column);
                }
            }

            if (!declare_variable(
                    node.name, node.type, node.array_size > 0, node.array_size, node.is_static
                )) {
                report_error(
                    "variable '" + node.name + "' is already declared in this scope", node.line, node.column
                );
            }

            if (node.initializer) {
                analyze_initializer(*node.initializer, node.type, node.array_size);
            }

            if (node.type.is_const && !node.initializer) {
                report_error(
                    "const variable '" + node.name + "' must be initialized", node.line, node.column
                );
            }

            break;
        }

        case StmtKind::EXPR_STMT: {
            const auto& node = static_cast<const ExprStmt&>(statement);

            if (node.expression) {
                analyze_expression(*node.expression);
            }

            break;
        }

        case StmtKind::IF: {
            const auto& node = static_cast<const IfStmt&>(statement);

            if (node.condition) {
                Type condition_type = analyze_expression(*node.condition);

                if (!is_condition_type(condition_type)) {
                    report_error("if condition must have a non-void type", node.line, node.column);
                }
            }

            if (node.then_branch) {
                analyze_statement(*node.then_branch);
            }

            if (node.else_branch) {
                analyze_statement(*node.else_branch);
            }

            break;
        }

        case StmtKind::WHILE: {
            const auto& node = static_cast<const WhileStmt&>(statement);

            if (node.condition) {
                Type condition_type = analyze_expression(*node.condition);

                if (!is_condition_type(condition_type)) {
                    report_error("while condition must have a non-void type", node.line, node.column);
                }
            }

            ++_loop_depth;

            if (node.body) {
                analyze_statement(*node.body);
            }

            --_loop_depth;

            break;
        }

        case StmtKind::DO_WHILE: {
            const auto& node = static_cast<const DoWhileStmt&>(statement);

            ++_loop_depth;

            if (node.body) {
                analyze_statement(*node.body);
            }

            --_loop_depth;

            if (node.condition) {
                Type condition_type = analyze_expression(*node.condition);

                if (!is_condition_type(condition_type)) {
                    report_error("do-while condition must have a non-void type", node.line, node.column);
                }
            }

            break;
        }

        case StmtKind::BREAK: {
            if (_loop_depth == 0) {
                report_error("break used outside of a loop", statement.line, statement.column);
            }
            break;
        }

        case StmtKind::CONTINUE: {
            if (_loop_depth == 0) {
                report_error("continue used outside of a loop", statement.line, statement.column);
            }
            break;
        }

        case StmtKind::FOR: {
            const auto& node = static_cast<const ForStmt&>(statement);

            push_scope();

            if (node.init) {
                analyze_statement(*node.init);
            }

            if (node.condition) {
                Type condition_type = analyze_expression(*node.condition);

                if (!is_condition_type(condition_type)) {
                    report_error("for condition must have a non-void type", node.line, node.column);
                }
            }

            if (node.update) {
                analyze_expression(*node.update);
            }

            ++_loop_depth;

            if (node.body) {
                analyze_statement(*node.body);
            }

            --_loop_depth;
            pop_scope();

            break;
        }

        case StmtKind::RETURN: {
            const auto& node = static_cast<const ReturnStmt&>(statement);

            if (!_has_current_function) {
                report_error("return used outside of a function", node.line, node.column);
                break;
            }

            if (is_void_type(_current_return_type)) {
                if (node.value) {
                    analyze_expression(*node.value);
                    report_error("void function must not return a value", node.line, node.column);
                }
            }
            else {
                if (!node.value) {
                    report_error("non-void function must return a value", node.line, node.column);
                }
                else {
                    Type return_value_type = analyze_expression(*node.value);

                    if (!is_assignable(_current_return_type, return_value_type)) {
                        report_error(
                            "returned value type does not match function return type", node.line, node.column
                        );
                    }
                }
            }

            break;
        }

        case StmtKind::SWITCH: {
            const auto& node = static_cast<const SwitchStmt&>(statement);

            if (node.condition) {
                Type cond_type = analyze_expression(*node.condition);

                if ((!is_integer_like(cond_type) && cond_type.kind != TypeKind::ENUM) ||
                    cond_type.pointer_depth != 0) {
                    report_error("switch condition must be integer or enum type", node.line, node.column);
                }
            }

            ++_loop_depth;

            for (const auto& clause : node.cases) {
                if (clause.value) {
                    analyze_expression(*clause.value);
                }

                for (const auto& stmt : clause.body) {
                    if (stmt) {
                        analyze_statement(*stmt);
                    }
                }
            }

            if (node.default_clause) {
                for (const auto& stmt : node.default_clause->body) {
                    if (stmt) {
                        analyze_statement(*stmt);
                    }
                }
            }

            --_loop_depth;
            break;
        }

        default:
            break;
        }
    }

    void SemanticAnalyzer::push_scope() {
        _scopes.emplace_back();
    }

    void SemanticAnalyzer::pop_scope() {
        if (!_scopes.empty()) {
            _scopes.pop_back();
        }
    }

} // namespace oscc::semantic