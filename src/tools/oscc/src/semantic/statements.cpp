#include <oscc/semantic/semantic_analyzer.h>
#include <runtime/exec_context.h>
#include <unordered_set>
#include <functional>

namespace oscc::semantic {

    // Materialize omitted braces for positional subobjects. Explicit
    // designators at the enclosing level terminate an implicit sub-list.
    void SemanticAnalyzer::normalize_initializer_braces(
        oscc::frontend::InitializerListExpr& list, oscc::frontend::Type type, uint32_t count
    ) {
        using namespace oscc::frontend;
        auto fields_for = [&](Type object) {
            std::vector<StructField> fields;
            if (object.kind == TypeKind::STRUCT) {
                StructSymbol symbol{};
                if (lookup_struct(object.struct_name, symbol)) fields = symbol.fields;
            } else if (object.kind == TypeKind::UNION) {
                UnionSymbol symbol{};
                if (lookup_union(object.struct_name, symbol)) fields = symbol.fields;
            }
            return fields;
        };
        auto array_element = [](Type value, uint32_t& child_count) {
            child_count = 0;
            if (!value.array_extents.empty() && value.array_pointer_depth == 0) {
                child_count = value.array_extents.front();
                value.array_extents.erase(value.array_extents.begin());
            }
            return value;
        };
        auto compound = [&](const Type& value, uint32_t child_count) {
            return child_count != 0 || is_aggregate_type(value);
        };
        auto needs_braces = [&](const InitializerEntry& entry, Type target, uint32_t child_count) {
            if (!entry.value || entry.value->kind == ExprKind::INITIALIZER_LIST) return false;
            if (child_count && target.kind == TypeKind::CHAR && !target.pointer_depth &&
                target.array_extents.empty() && entry.value->kind == ExprKind::STRING_LITERAL) return false;
            if (!child_count && is_aggregate_type(target)) {
                // A whole-aggregate expression is not brace elision.
                const Type expression_type = analyze_expression(*entry.value);
                if (is_aggregate_type(expression_type) && is_same_type(target, expression_type)) return false;
            }
            return compound(target, child_count);
        };
        auto source = std::move(list.entries);
        std::vector<InitializerEntry> normalized;
        normalized.reserve(source.size());
        // A seed lets a designated scalar start an elided aggregate while
        // the remaining elements are drawn from the enclosing source list.
        std::function<std::unique_ptr<InitializerListExpr>(Type, uint32_t, size_t&, InitializerEntry*&)> gather;
        gather = [&](Type object, uint32_t object_count, size_t& cursor, InitializerEntry*& seed) {
            auto result = std::make_unique<InitializerListExpr>(list.line, list.column);
            const bool aggregate = !object_count && is_aggregate_type(object);
            const auto fields = aggregate ? fields_for(object) : std::vector<StructField>{};
            uint64_t element = 0;
            while (seed || cursor < source.size()) {
                const auto& current = seed ? *seed : source[cursor];
                if (!current.member.empty() || current.index >= 0) break;
                Type child{};
                uint32_t child_count = 0;
                if (object_count) {
                    if (element >= object_count) break;
                    child = array_element(object, child_count);
                } else if (aggregate) {
                    while (element < fields.size() && fields[element].name.empty()) ++element;
                    if (element >= fields.size() || fields[element].is_flexible_array) break;
                    child = fields[element].type;
                    child_count = fields[element].array_size;
                } else break;
                InitializerEntry child_entry;
                if (needs_braces(current, child, child_count)) {
                    const size_t start = cursor;
                    const auto* old_seed = seed;
                    child_entry.value = gather(child, child_count, cursor, seed);
                    if (cursor == start && seed == old_seed) break;
                } else if (seed) {
                    child_entry = std::move(*seed);
                    seed = nullptr;
                } else {
                    child_entry = std::move(source[cursor++]);
                }
                result->entries.push_back(std::move(child_entry));
                ++element;
                if (aggregate && object.kind == TypeKind::UNION) break;
            }
            return result;
        };

        // Walk back out of a multi-step designator. Positional entries first
        // fill the remaining siblings in its innermost aggregate, then resume
        // at each enclosing level. Another explicit designator belongs to the
        // enclosing source list and stops the walk.
        std::function<void(InitializerListExpr&, Type, uint32_t, size_t&)> resume;
        resume = [&](InitializerListExpr& path, Type object, uint32_t object_count, size_t& cursor) {
            if (!path.is_designator_path || path.entries.size() != 1) return;
            auto& designated = path.entries.front();
            const bool aggregate = !object_count && is_aggregate_type(object);
            const auto fields = aggregate ? fields_for(object) : std::vector<StructField>{};
            uint64_t selected = 0;
            Type selected_type{};
            uint32_t selected_count = 0;
            bool valid = true;
            if (object_count) {
                if (!designated.member.empty() || designated.index < 0 ||
                    static_cast<uint64_t>(designated.index) >= object_count) valid = false;
                else selected = static_cast<uint64_t>(designated.index);
                selected_type = array_element(object, selected_count);
            } else if (aggregate) {
                if (designated.index >= 0 || designated.member.empty()) valid = false;
                else {
                    while (selected < fields.size() && fields[selected].name != designated.member) ++selected;
                    if (selected >= fields.size() || fields[selected].is_flexible_array) valid = false;
                    else { selected_type = fields[selected].type; selected_count = fields[selected].array_size; }
                }
            } else valid = false;
            if (!valid) {
                path.is_designator_path = false;
                return; // ordinary initializer analysis emits the diagnostic
            }
            if (designated.value && designated.value->kind == ExprKind::INITIALIZER_LIST &&
                static_cast<InitializerListExpr&>(*designated.value).is_designator_path) {
                resume(static_cast<InitializerListExpr&>(*designated.value), selected_type, selected_count, cursor);
            } else if (needs_braces(designated, selected_type, selected_count)) {
                InitializerEntry first;
                first.value = std::move(designated.value);
                InitializerEntry* seed = &first;
                auto nested = gather(selected_type, selected_count, cursor, seed);
                if (seed) designated.value = std::move(first.value);
                else designated.value = std::move(nested);
            }
            uint64_t next = selected + 1;
            if (aggregate && object.kind == TypeKind::UNION) next = fields.size();
            while (cursor < source.size() && source[cursor].member.empty() && source[cursor].index < 0) {
                Type child{};
                uint32_t child_count = 0;
                if (object_count) {
                    if (next >= object_count) break;
                    child = array_element(object, child_count);
                } else {
                    while (next < fields.size() && fields[next].name.empty()) ++next;
                    if (next >= fields.size() || fields[next].is_flexible_array) break;
                    child = fields[next].type;
                    child_count = fields[next].array_size;
                }
                InitializerEntry following;
                if (needs_braces(source[cursor], child, child_count)) {
                    const size_t start = cursor;
                    InitializerEntry* seed = nullptr;
                    following.value = gather(child, child_count, cursor, seed);
                    if (cursor == start) break;
                } else following = std::move(source[cursor++]);
                path.entries.push_back(std::move(following));
                ++next;
                if (aggregate && object.kind == TypeKind::UNION) break;
            }
            path.is_designator_path = false;
        };

        const bool aggregate = !count && is_aggregate_type(type);
        const auto fields = aggregate ? fields_for(type) : std::vector<StructField>{};
        uint64_t next = 0;
        size_t cursor = 0;
        while (cursor < source.size()) {
            auto& entry = source[cursor];
            Type child{};
            uint32_t child_count = 0;
            bool valid_target = true;
            if (count) {
                if (!entry.member.empty()) valid_target = false;
                if (entry.index >= 0) next = static_cast<uint64_t>(entry.index);
                if (next >= count) valid_target = false;
                child = array_element(type, child_count);
            } else if (aggregate) {
                if (entry.index >= 0) valid_target = false;
                if (!entry.member.empty()) {
                    size_t index = 0;
                    while (index < fields.size() && fields[index].name != entry.member) ++index;
                    next = index;
                }
                while (next < fields.size() && fields[next].name.empty()) ++next;
                if (next >= fields.size() || fields[next].is_flexible_array) valid_target = false;
                if (valid_target) {
                    child = fields[next].type;
                    child_count = fields[next].array_size;
                }
            } else valid_target = false;
            if (valid_target && entry.value && entry.value->kind == ExprKind::INITIALIZER_LIST &&
                static_cast<InitializerListExpr&>(*entry.value).is_designator_path) {
                const size_t original = cursor++;
                resume(static_cast<InitializerListExpr&>(*source[original].value), child, child_count, cursor);
                normalized.push_back(std::move(source[original]));
            } else if (valid_target && needs_braces(entry, child, child_count)) {
                std::string member = std::move(entry.member);
                const int64_t index = entry.index;
                entry.member.clear();
                entry.index = -1;
                const size_t start = cursor;
                InitializerEntry* seed = nullptr;
                auto nested = gather(child, child_count, cursor, seed);
                if (cursor > start) {
                    InitializerEntry replacement;
                    replacement.member = std::move(member);
                    replacement.index = index;
                    replacement.value = std::move(nested);
                    normalized.push_back(std::move(replacement));
                } else {
                    entry.member = std::move(member);
                    entry.index = index;
                    normalized.push_back(std::move(entry));
                    ++cursor;
                }
            } else {
                normalized.push_back(std::move(entry));
                ++cursor;
            }
            if (valid_target) {
                ++next;
                if (aggregate && type.kind == TypeKind::UNION) next = fields.size();
            }
        }
        list.entries = std::move(normalized);
    }

    void SemanticAnalyzer::analyze_initializer(
        const oscc::frontend::Expression& initializer,
        oscc::frontend::Type type,
        uint32_t count,
        uint32_t base_offset
    ) {
        using namespace oscc::frontend;
        if (count && initializer.kind == ExprKind::STRING_LITERAL) {
            const auto& string = static_cast<const StringLiteralExpr&>(initializer).value;
            if (type.kind != TypeKind::CHAR || type.pointer_depth != 0 ||
                !type.array_extents.empty() || string.size() > count) {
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
        auto& list = const_cast<InitializerListExpr&>(static_cast<const InitializerListExpr&>(initializer));
        normalize_initializer_braces(list, type, count);
        if (count && type.kind == TypeKind::CHAR && type.pointer_depth == 0 && type.array_extents.empty() &&
            list.entries.size() == 1 &&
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
                if (fields[next].is_flexible_array) {
                    report_error("flexible array member cannot be initialized", initializer.line, initializer.column);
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
        _labels.clear();
        _gotos.clear();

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
        for (const auto* jump : _gotos) {
            if (_labels.find(jump->label) == _labels.end()) {
                report_error("unknown goto label '" + jump->label + "'", jump->line, jump->column);
            }
        }
        _gotos.clear();
        _labels.clear();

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

            if ((node.array_size || (!node.type.array_extents.empty() && !node.type.array_pointer_depth)) &&
                has_flexible_array(node.type)) {
                report_error("array element cannot contain a flexible array member", node.line, node.column);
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
                const bool previous = _in_static_initializer;
                _in_static_initializer = node.is_static;
                analyze_initializer(*node.initializer, node.type, node.array_size);
                _in_static_initializer = previous;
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
            if (_loop_depth == 0 && _switch_depth == 0) {
                report_error("break used outside of a loop or switch", statement.line, statement.column);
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

        case StmtKind::GOTO: {
            _gotos.push_back(&static_cast<const GotoStmt&>(statement));
            break;
        }
        case StmtKind::LABEL: {
            const auto& label = static_cast<const LabelStmt&>(statement);
            if (!_labels.insert(label.label).second) {
                report_error("duplicate label '" + label.label + "'", label.line, label.column);
            }
            if (label.statement) analyze_statement(*label.statement);
            break;
        }

        case StmtKind::CASE_LABEL: {
            const auto& label = static_cast<const CaseLabelStmt&>(statement);
            if (_switch_labels.empty()) {
                report_error("case or default outside switch", label.line, label.column);
            } else if (!label.value) {
                if (_switch_labels.back().has_default)
                    report_error("duplicate default label", label.line, label.column);
                _switch_labels.back().has_default = true;
            } else {
                analyze_expression(*label.value);
                const uint64_t value = _switch_labels.back().wide ? static_cast<uint64_t>(label.constant_value)
                    : static_cast<uint32_t>(label.constant_value);
                if (!_switch_labels.back().values.insert(value).second)
                    report_error("duplicate case value after conversion", label.line, label.column);
            }
            if (label.statement) analyze_statement(*label.statement);
            break;
        }

        case StmtKind::SWITCH: {
            const auto& node = static_cast<const SwitchStmt&>(statement);
            Type cond_type{ TypeKind::INT, 0 };
            if (node.condition) {
                cond_type = analyze_expression(*node.condition);
                if ((!is_integer_like(cond_type) && cond_type.kind != TypeKind::ENUM) ||
                    cond_type.pointer_depth != 0) {
                    report_error("switch condition must be integer or enum type", node.line, node.column);
                }
            }
            SwitchLabels labels{};
            labels.wide = cond_type.kind == TypeKind::LONG_LONG;
            _switch_labels.push_back(std::move(labels));
            ++_switch_depth;
            if (node.body) analyze_statement(*node.body);
            --_switch_depth;
            _switch_labels.pop_back();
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