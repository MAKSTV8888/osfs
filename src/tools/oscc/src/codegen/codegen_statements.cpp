#include <oscc/codegen/bytecode_generator.h>
#include <oscc/target_model/data_model.h>
#include <functional>

namespace oscc::codegen {

    void BytecodeGenerator::generate_statement(const oscc::frontend::Statement& statement) {
        using namespace oscc::frontend;

        switch (statement.kind) {
        case StmtKind::BLOCK: {
            const auto& node = static_cast<const BlockStmt&>(statement);

            push_scope();

            for (const auto& child : node.statements) {
                if (child) {
                    generate_statement(*child);
                }
            }

            pop_scope();
            break;
        }

        case StmtKind::DECL_GROUP: {
            const auto& node = static_cast<const DeclGroupStmt&>(statement);
            for (const auto& declaration : node.declarations) if (declaration) generate_statement(*declaration);
            break;
        }

        case StmtKind::VAR_DECL: {
            const auto& node = static_cast<const VarDeclStmt&>(statement);

            if (node.is_static) {
                const int32_t global_index = _next_global_index;
                const bool object_storage = node.array_size > 0 || is_aggregate_type(node.type);
                const uint64_t bytes = uint64_t{get_type_size(node.type)} * (node.array_size ? node.array_size : 1);
                _next_global_index += object_storage ? static_cast<int32_t>((bytes + 7) / 8) : 1;

                // Only scalar initialization uses a once flag; aggregate and
                // array bytes are zeroed when the VM creates its global region.
                const int32_t init_index = node.initializer ? _next_global_index++ : -1;

                if (_scopes.empty()) push_scope();
                LocalVar local_var{};
                local_var.type = node.type;
                local_var.is_array = node.array_size > 0;
                local_var.array_size = node.array_size;
                local_var.static_index = global_index;
                _scopes.back()[node.name] = local_var;

                if (node.initializer) {
                    // Static initialization must use a dedicated hidden flag.
                    // The value slot itself may legitimately become 0 later.
                    emit(shared::vm::Opcode::LOAD_GLOBAL, init_index);
                    const size_t skip_jump = emit_jump(shared::vm::Opcode::JMP_IF_TRUE);

                    emit(shared::vm::Opcode::LOAD_GLOBAL_ADDR, global_index);
                    generate_initializer(*node.initializer, node.type, node.array_size);

                    emit(shared::vm::Opcode::PUSH_CONST, 1);
                    emit(shared::vm::Opcode::STORE_GLOBAL, init_index);

                    patch_jump(skip_jump, current_offset());
                }

                break;
            }

            if (node.array_size > 0) {
                const uint32_t offset = declare_local(node.name, node.type);
                auto& scope = _scopes.back();
                scope[node.name].is_array = true;
                scope[node.name].array_size = node.array_size;
                scope[node.name].bp_offset = offset;
                reserve_frame(uint64_t{get_type_size(node.type)} * (node.array_size - 1), 1);
                if (node.initializer) {
                    emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, offset);
                    generate_initializer(*node.initializer, node.type, node.array_size);
                }
                break;
            }

            if (is_aggregate_type(node.type)) {
                const uint32_t offset = declare_local(node.name, node.type);
                if (node.initializer) {
                    emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, offset);
                    generate_initializer(*node.initializer, node.type, 0);
                }
                break;
            }

            const uint32_t offset = declare_local(node.name, node.type);

            if (node.initializer && node.initializer->kind == ExprKind::INITIALIZER_LIST) {
                emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, offset);
                generate_initializer(*node.initializer, node.type, 0);
            } else if (node.initializer) {
                generate_expression_as(*node.initializer, node.type);

                if (get_store_opcode(node.type) == shared::vm::Opcode::STORE_32) {
                    emit(shared::vm::Opcode::STORE_LOCAL_32, static_cast<int32_t>(offset));
                }
                else {
                    emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, static_cast<int32_t>(offset));
                    emit(shared::vm::Opcode::SWAP);
                    emit(get_store_opcode(node.type));
                }
            }
            break;
        }

        case StmtKind::EXPR_STMT: {
            const auto& node = static_cast<const ExprStmt&>(statement);

            if (!node.expression) {
                break;
            }

            if (node.expression->kind == ExprKind::ASSIGNMENT) {
                const auto& assignment =
                    static_cast<const AssignmentExpr&>(*node.expression);

                if (!assignment.value || !assignment.target) {
                    break;
                }

                const oscc::frontend::Type target_type =
                    assignment.target->resolved_type;
                const bool bit_field = assignment.target->kind == ExprKind::MEMBER_ACCESS &&
                    static_cast<const MemberAccessExpr&>(*assignment.target).bit_width > 0;
                if (assignment.is_compound || bit_field || is_aggregate_type(target_type)) {
                    generate_expression(*node.expression);
                    emit(shared::vm::Opcode::POP);
                    break;
                }

                if (assignment.target->kind == ExprKind::IDENTIFIER) {
                    const auto& identifier =
                        static_cast<const IdentifierExpr&>(*assignment.target);

                    LocalVar local_var{};
                    const bool is_local = lookup_local(identifier.name, local_var);
                    auto global_found = _global_vars.find(identifier.name);
                    if ((is_local && local_var.static_index >= 0) || (!is_local && global_found != _global_vars.end())) {
                        generate_expression_as(*assignment.value, target_type);
                        emit(shared::vm::Opcode::STORE_GLOBAL, is_local ? local_var.static_index : global_found->second.index);
                        break;
                    }

                    if (is_local && get_store_opcode(target_type) == shared::vm::Opcode::STORE_32) {
                        generate_expression_as(*assignment.value, target_type);
                        emit(shared::vm::Opcode::STORE_LOCAL_32, static_cast<int32_t>(local_var.bp_offset));
                        break;
                    }
                }

                generate_expression_as(*assignment.value, target_type);

                if (!generate_address(*assignment.target)) {
                    emit(shared::vm::Opcode::POP);
                    break;
                }

                emit(shared::vm::Opcode::SWAP);
                emit(get_store_opcode(target_type));
                break;
            }

            if (node.expression->kind == ExprKind::UPDATE) {
                const auto& update = static_cast<const UpdateExpr&>(*node.expression);

                if (update.target && update.target->kind == ExprKind::IDENTIFIER) {
                    const auto& identifier =
                        static_cast<const IdentifierExpr&>(*update.target);

                    const bool is_increment =
                        update.op == UpdateOp::PRE_INCREMENT ||
                        update.op == UpdateOp::POST_INCREMENT;

                    LocalVar local_var{};
                    if (is_increment &&
                        lookup_local(identifier.name, local_var) && local_var.static_index < 0 &&
                        local_var.type.pointer_depth == 0 &&
                        local_var.type.kind != TypeKind::FLOAT &&
                        get_load_opcode(local_var.type) == shared::vm::Opcode::LOAD_32) {
                        emit(shared::vm::Opcode::INC_LOCAL, static_cast<int32_t>(local_var.bp_offset));
                        emit(shared::vm::Opcode::POP);
                        break;
                    }
                }
            }

            generate_expression(*node.expression);
            emit(shared::vm::Opcode::POP);
            break;
        }

        case StmtKind::IF: {
            const auto& node = static_cast<const IfStmt&>(statement);

            if (!node.condition || !node.then_branch) {
                break;
            }

            generate_condition(*node.condition);
            const size_t false_jump = emit_jump(shared::vm::Opcode::JMP_IF_FALSE);

            generate_statement(*node.then_branch);

            if (node.else_branch) {
                const size_t end_jump = emit_jump(shared::vm::Opcode::JMP);
                patch_jump(false_jump, current_offset());
                generate_statement(*node.else_branch);
                patch_jump(end_jump, current_offset());
            }
            else {
                patch_jump(false_jump, current_offset());
            }

            break;
        }

        case StmtKind::WHILE: {
            const auto& node = static_cast<const WhileStmt&>(statement);

            if (!node.condition || !node.body) {
                break;
            }

            const int32_t loop_start = current_offset();

            generate_condition(*node.condition);
            const size_t exit_jump = emit_jump(shared::vm::Opcode::JMP_IF_FALSE);

            LoopContext loop{};
            loop.continue_target = loop_start;
            _loops.push_back(std::move(loop));

            generate_statement(*node.body);
            emit(shared::vm::Opcode::JMP, loop_start);

            const int32_t loop_end = current_offset();

            patch_jump(exit_jump, loop_end);

            for (size_t break_jump : _loops.back().break_jumps) {
                patch_jump(break_jump, loop_end);
            }

            _loops.pop_back();
            break;
        }

        case StmtKind::DO_WHILE: {
            const auto& node = static_cast<const DoWhileStmt&>(statement);

            if (!node.condition || !node.body) {
                break;
            }

            const int32_t loop_start = current_offset();

            LoopContext loop{};
            loop.continue_target = -1;
            _loops.push_back(std::move(loop));

            generate_statement(*node.body);

            const int32_t condition_start = current_offset();

            for (size_t continue_jump : _loops.back().continue_jumps) {
                patch_jump(continue_jump, condition_start);
            }

            generate_condition(*node.condition);
            emit(shared::vm::Opcode::JMP_IF_TRUE, loop_start);

            const int32_t loop_end = current_offset();

            for (size_t break_jump : _loops.back().break_jumps) {
                patch_jump(break_jump, loop_end);
            }

            _loops.pop_back();
            break;
        }

        case StmtKind::BREAK: {
            if (_loops.empty()) {
                break;
            }

            const size_t jump_index = emit_jump(shared::vm::Opcode::JMP);
            _loops.back().break_jumps.push_back(jump_index);
            break;
        }

        case StmtKind::CONTINUE: {
            for (auto it = _loops.rbegin(); it != _loops.rend(); ++it) {
                if (it->is_switch) continue;
                if (it->continue_target >= 0) {
                    emit(shared::vm::Opcode::JMP, it->continue_target);
                }
                else {
                    it->continue_jumps.push_back(emit_jump(shared::vm::Opcode::JMP));
                }
                break;
            }
            break;
        }

        case StmtKind::FOR: {
            const auto& node = static_cast<const ForStmt&>(statement);

            push_scope();

            if (node.init) {
                generate_statement(*node.init);
            }

            const int32_t loop_start = current_offset();

            size_t exit_jump = 0;
            bool has_condition = false;

            if (node.condition) {
                generate_condition(*node.condition);
                exit_jump = emit_jump(shared::vm::Opcode::JMP_IF_FALSE);
                has_condition = true;
            }

            LoopContext loop{};
            loop.continue_target = -1;
            _loops.push_back(std::move(loop));

            if (node.body) {
                generate_statement(*node.body);
            }

            const int32_t update_start = current_offset();

            for (size_t continue_jump : _loops.back().continue_jumps) {
                patch_jump(continue_jump, update_start);
            }

            if (node.update) {
                if (node.update->kind == ExprKind::UPDATE) {
                    const auto& update = static_cast<const UpdateExpr&>(*node.update);

                    if (update.target && update.target->kind == ExprKind::IDENTIFIER) {
                        const auto& identifier =
                            static_cast<const IdentifierExpr&>(*update.target);

                        const bool is_increment =
                            update.op == UpdateOp::PRE_INCREMENT ||
                            update.op == UpdateOp::POST_INCREMENT;

                        LocalVar local_var{};
                        if (is_increment &&
                            lookup_local(identifier.name, local_var) && local_var.static_index < 0 &&
                            local_var.type.pointer_depth == 0 &&
                            local_var.type.kind != TypeKind::FLOAT &&
                            get_load_opcode(local_var.type) == shared::vm::Opcode::LOAD_32) {
                            emit(shared::vm::Opcode::INC_LOCAL, static_cast<int32_t>(local_var.bp_offset));
                            emit(shared::vm::Opcode::POP);
                        }
                        else {
                            generate_expression(*node.update);
                            emit(shared::vm::Opcode::POP);
                        }
                    }
                    else {
                        generate_expression(*node.update);
                        emit(shared::vm::Opcode::POP);
                    }
                }
                else {
                    generate_expression(*node.update);
                    emit(shared::vm::Opcode::POP);
                }
            }

            emit(shared::vm::Opcode::JMP, loop_start);

            const int32_t loop_end = current_offset();

            if (has_condition) {
                patch_jump(exit_jump, loop_end);
            }

            for (size_t break_jump : _loops.back().break_jumps) {
                patch_jump(break_jump, loop_end);
            }

            _loops.pop_back();
            pop_scope();
            break;
        }

        case StmtKind::RETURN: {
            const auto& node = static_cast<const ReturnStmt&>(statement);

            if (node.value && is_aggregate_type(_current_return_type)) {
                generate_expression(*node.value);
                emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, 0);
                emit(shared::vm::Opcode::LOAD_64);
                emit_aggregate_copy(get_type_size(_current_return_type));
            } else if (node.value) {
                generate_expression_as(*node.value, _current_return_type);
            }
            else {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
            }

            emit(shared::vm::Opcode::RET);
            break;
        }

        case StmtKind::GOTO: {
            const auto& jump = static_cast<const GotoStmt&>(statement);
            _goto_jumps.emplace_back(jump.label, emit_jump(shared::vm::Opcode::JMP));
            break;
        }
        case StmtKind::LABEL: {
            const auto& label = static_cast<const LabelStmt&>(statement);
            if (!_labels.emplace(label.label, current_offset()).second) _module.valid = false;
            if (label.statement) generate_statement(*label.statement);
            break;
        }

        case StmtKind::CASE_LABEL: {
            const auto& label = static_cast<const CaseLabelStmt&>(statement);
            if (!_switch_dispatch.empty()) {
                const auto found = _switch_dispatch.back().find(&label);
                if (found != _switch_dispatch.back().end()) patch_jump(found->second, current_offset());
            }
            if (label.statement) generate_statement(*label.statement);
            break;
        }

        case StmtKind::SWITCH: {
            const auto& node = static_cast<const SwitchStmt&>(statement);
            if (!node.condition) break;
            using shared::vm::Opcode;
            Type condition_type = node.condition->resolved_type;
            condition_type = condition_type.kind == TypeKind::ENUM ? Type{ TypeKind::INT, 0 }
                                                                    : target::promote_integer(condition_type);
            const bool wide = condition_type.kind == TypeKind::LONG_LONG;
            const uint32_t cond_local = reserve_frame(wide ? 8 : 4, wide ? 8 : 4);
            generate_expression_as(*node.condition, condition_type);
            if (wide) {
                emit(Opcode::LOAD_LOCAL_ADDR, cond_local);
                emit(Opcode::SWAP);
                emit(Opcode::STORE_64);
            } else emit(Opcode::STORE_LOCAL_32, cond_local);

            // Labels belong to this switch even inside blocks, branches and
            // loops, but not inside another switch.
            std::vector<const CaseLabelStmt*> labels;
            std::function<void(const Statement&)> collect = [&](const Statement& stmt) {
                switch (stmt.kind) {
                case StmtKind::CASE_LABEL: {
                    const auto& label = static_cast<const CaseLabelStmt&>(stmt);
                    labels.push_back(&label);
                    if (label.statement) collect(*label.statement);
                    break;
                }
                case StmtKind::BLOCK:
                    for (const auto& child : static_cast<const BlockStmt&>(stmt).statements)
                        if (child) collect(*child);
                    break;
                case StmtKind::IF: {
                    const auto& branch = static_cast<const IfStmt&>(stmt);
                    if (branch.then_branch) collect(*branch.then_branch);
                    if (branch.else_branch) collect(*branch.else_branch);
                    break;
                }
                case StmtKind::WHILE: {
                    const auto& loop = static_cast<const WhileStmt&>(stmt);
                    if (loop.body) collect(*loop.body);
                    break;
                }
                case StmtKind::DO_WHILE: {
                    const auto& loop = static_cast<const DoWhileStmt&>(stmt);
                    if (loop.body) collect(*loop.body);
                    break;
                }
                case StmtKind::FOR: {
                    const auto& loop = static_cast<const ForStmt&>(stmt);
                    if (loop.body) collect(*loop.body);
                    break;
                }
                case StmtKind::LABEL: {
                    const auto& label = static_cast<const LabelStmt&>(stmt);
                    if (label.statement) collect(*label.statement);
                    break;
                }
                default: break;
                }
            };
            if (node.body) collect(*node.body);
            LoopContext context{};
            context.continue_target = -1;
            context.is_switch = true;
            _loops.push_back(std::move(context));
            _switch_dispatch.emplace_back();
            const CaseLabelStmt* default_label = nullptr;
            for (const auto* label : labels) {
                if (!label->value) { default_label = label; continue; }
                if (wide) {
                    emit(Opcode::LOAD_LOCAL_ADDR, cond_local);
                    emit(Opcode::LOAD_64);
                } else emit(Opcode::LOAD_LOCAL_32, cond_local);
                emit(Opcode::PUSH_CONST, label->constant_value);
                emit(wide ? Opcode::CMP_EQ_I64 : Opcode::CMP_EQ);
                _switch_dispatch.back()[label] = emit_jump(Opcode::JMP_IF_TRUE);
            }
            const size_t no_match = emit_jump(Opcode::JMP);
            if (default_label) _switch_dispatch.back()[default_label] = no_match;
            if (node.body) generate_statement(*node.body);
            const int32_t switch_end = current_offset();
            if (!default_label) patch_jump(no_match, switch_end);
            for (size_t jump : _loops.back().break_jumps) patch_jump(jump, switch_end);
            _switch_dispatch.pop_back();
            _loops.pop_back();
            break;
        }

        default:
            break;
        }
    }

} // namespace oscc::codegen