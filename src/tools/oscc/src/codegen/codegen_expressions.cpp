#include <oscc/codegen/bytecode_generator.h>

#include <cstring>

namespace oscc::codegen {

    void BytecodeGenerator::generate_expression(const oscc::frontend::Expression& expression) {
        using namespace oscc::frontend;

        switch (expression.kind) {
        case ExprKind::ASSIGNMENT: {
            const auto& node = static_cast<const AssignmentExpr&>(expression);

            if (!node.value || !node.target) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            const oscc::frontend::Type target_type = node.target->resolved_type;

            if (node.target->kind == ExprKind::IDENTIFIER) {
                const auto& identifier = static_cast<const IdentifierExpr&>(*node.target);

                LocalVar local_var{};
                auto global_found = _global_vars.find(identifier.name);
                if (!lookup_local(identifier.name, local_var) && global_found != _global_vars.end()) {
                    generate_expression_as(*node.value, target_type);
                    emit(shared::vm::Opcode::DUP);
                    emit(shared::vm::Opcode::STORE_GLOBAL, global_found->second.index);
                    break;
                }
            }

            generate_expression_as(*node.value, target_type);
            emit(shared::vm::Opcode::DUP);

            if (!generate_address(*node.target)) {
                emit(shared::vm::Opcode::POP);
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            emit(shared::vm::Opcode::SWAP);
            emit(get_store_opcode(target_type));
            break;
        }

        case ExprKind::INT_LITERAL: {
            const auto& node = static_cast<const IntLiteralExpr&>(expression);
            emit(shared::vm::Opcode::PUSH_CONST, static_cast<int32_t>(node.value));
            break;
        }

        case ExprKind::FLOAT_LITERAL: {
            const auto& node = static_cast<const FloatLiteralExpr&>(expression);
            emit_float_const(node.value);
            break;
        }

        case ExprKind::CHAR_LITERAL: {
            const auto& node = static_cast<const CharLiteralExpr&>(expression);
            emit(shared::vm::Opcode::PUSH_CONST, static_cast<int32_t>(node.value));
            break;
        }

        case ExprKind::STRING_LITERAL: {
            const auto& node = static_cast<const StringLiteralExpr&>(expression);

            const int32_t string_index = static_cast<int32_t>(_string_table.size());
            _string_table.push_back(node.value);

            emit(shared::vm::Opcode::LOAD_STRING, string_index);
            break;
        }

        case ExprKind::BOOL_LITERAL: {
            const auto& node = static_cast<const BoolLiteralExpr&>(expression);
            emit(shared::vm::Opcode::PUSH_CONST, node.value ? 1 : 0);
            break;
        }

        case ExprKind::NULLPTR_LITERAL: {
            emit(shared::vm::Opcode::PUSH_CONST, 0);
            break;
        }

        case ExprKind::SIZEOF_EXPR: {
            const auto& node = static_cast<const SizeofExpr&>(expression);

            uint32_t size = 0;

            if (node.target_expr) {
                size = get_type_size(node.target_expr->resolved_type);
            }
            else {
                size = get_type_size(node.target_type);
            }

            emit(shared::vm::Opcode::PUSH_CONST, static_cast<int32_t>(size));
            break;
        }

        case ExprKind::IDENTIFIER: {
            const auto& node = static_cast<const IdentifierExpr&>(expression);

            LocalVar local_var{};
            if (lookup_local(node.name, local_var)) {
                if (local_var.is_array || is_aggregate_type(local_var.type)) {
                    emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, static_cast<int32_t>(local_var.bp_offset));
                    break;
                }

                // Use direct local load for 32-bit types to avoid LOAD_LOCAL_ADDR + LOAD_32
                if (get_load_opcode(local_var.type) == shared::vm::Opcode::LOAD_32) {
                    emit(shared::vm::Opcode::LOAD_LOCAL_32, static_cast<int32_t>(local_var.bp_offset));
                    break;
                }

                emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, static_cast<int32_t>(local_var.bp_offset));
                emit(get_load_opcode(local_var.type));
                break;
            }

            auto global_found = _global_vars.find(node.name);
            if (global_found != _global_vars.end()) {
                emit(shared::vm::Opcode::LOAD_GLOBAL, global_found->second.index);
                break;
            }

            if (expression.resolved_type.kind == oscc::frontend::TypeKind::FUNCTION_POINTER &&
                expression.resolved_type.pointer_depth == 0) {
                int32_t function_index = -1;
                if (lookup_function_index(node.name, function_index)) {
                    emit(shared::vm::Opcode::PUSH_CONST, function_index);
                    _current_function->instructions.back().function_relocation = true;
                    break;
                }
            }

            auto enum_found = _enum_constants.find(node.name);
            if (enum_found != _enum_constants.end()) {
                emit(shared::vm::Opcode::PUSH_CONST, static_cast<int32_t>(enum_found->second));
                break;
            }

            emit(shared::vm::Opcode::PUSH_CONST, 0);
            break;
        }

        case ExprKind::INDEX: {
            const auto& node = static_cast<const IndexExpr&>(expression);

            if (!node.base || !node.index) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            if (!generate_address(expression)) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            // Aggregate indexing yields the address of the element
            if (is_aggregate_type(expression.resolved_type)) {
                break;
            }

            emit(get_load_opcode(expression.resolved_type));

            break;
        }

        case ExprKind::MEMBER_ACCESS: {
            const auto& node = static_cast<const MemberAccessExpr&>(expression);

            if (!node.object) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            const oscc::frontend::Type object_type = node.object->resolved_type;

            if (!is_aggregate_type(object_type)) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            uint32_t field_offset = 0;
            oscc::frontend::Type field_type{};

            if (!get_field_offset(object_type.struct_name, node.member, field_offset, field_type)) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            if (!generate_address(*node.object)) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            if (field_offset != 0) {
                emit(shared::vm::Opcode::PUSH_CONST, static_cast<int32_t>(field_offset));
                emit(shared::vm::Opcode::ADD);
            }

            // Nested aggregate member access yields its address
            if (is_aggregate_type(field_type)) {
                break;
            }

            emit(get_load_opcode(expression.resolved_type));

            break;
        }

        case ExprKind::BINARY: {
            const auto& node = static_cast<const BinaryExpr&>(expression);

            if (node.op == BinaryOp::AND) {
                if (!node.left || !node.right) {
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                    break;
                }

                generate_condition(*node.left);
                const size_t left_false = emit_jump(shared::vm::Opcode::JMP_IF_FALSE);

                generate_condition(*node.right);
                const size_t right_false = emit_jump(shared::vm::Opcode::JMP_IF_FALSE);

                emit(shared::vm::Opcode::PUSH_CONST, 1);
                const size_t end_jump = emit_jump(shared::vm::Opcode::JMP);

                patch_jump(left_false, current_offset());
                patch_jump(right_false, current_offset());
                emit(shared::vm::Opcode::PUSH_CONST, 0);

                patch_jump(end_jump, current_offset());
                break;
            }

            if (node.op == BinaryOp::OR) {
                if (!node.left || !node.right) {
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                    break;
                }

                generate_condition(*node.left);
                const size_t left_true = emit_jump(shared::vm::Opcode::JMP_IF_TRUE);

                generate_condition(*node.right);
                const size_t right_true = emit_jump(shared::vm::Opcode::JMP_IF_TRUE);

                emit(shared::vm::Opcode::PUSH_CONST, 0);
                const size_t end_jump = emit_jump(shared::vm::Opcode::JMP);

                patch_jump(left_true, current_offset());
                patch_jump(right_true, current_offset());
                emit(shared::vm::Opcode::PUSH_CONST, 1);

                patch_jump(end_jump, current_offset());
                break;
            }

            if ((node.op == BinaryOp::ADD || node.op == BinaryOp::SUB) &&
                node.left && node.right) {
                const oscc::frontend::Type left_type = node.left->resolved_type;
                const oscc::frontend::Type right_type = node.right->resolved_type;

                const bool left_is_pointer = left_type.pointer_depth > 0;
                const bool right_is_pointer = right_type.pointer_depth > 0;
                const bool left_is_numeric =
                    left_type.pointer_depth == 0 &&
                    (left_type.kind == TypeKind::INT || left_type.kind == TypeKind::CHAR);
                const bool right_is_numeric =
                    right_type.pointer_depth == 0 &&
                    (right_type.kind == TypeKind::INT || right_type.kind == TypeKind::CHAR);

                if (left_is_pointer && right_is_numeric) {
                    generate_expression(*node.left);
                    generate_expression(*node.right);

                    oscc::frontend::Type pointee_type = left_type;
                    --pointee_type.pointer_depth;

                    const uint32_t scale = get_type_size(pointee_type);
                    if (scale != 1) {
                        emit(shared::vm::Opcode::PUSH_CONST, static_cast<int32_t>(scale));
                        emit(shared::vm::Opcode::MUL);
                    }

                    emit(node.op == BinaryOp::ADD ? shared::vm::Opcode::ADD : shared::vm::Opcode::SUB);
                    break;
                }

                if (left_is_numeric && right_is_pointer && node.op == BinaryOp::ADD) {
                    generate_expression(*node.left);

                    oscc::frontend::Type pointee_type = right_type;
                    --pointee_type.pointer_depth;

                    const uint32_t scale = get_type_size(pointee_type);
                    if (scale != 1) {
                        emit(shared::vm::Opcode::PUSH_CONST, static_cast<int32_t>(scale));
                        emit(shared::vm::Opcode::MUL);
                    }

                    generate_expression(*node.right);
                    emit(shared::vm::Opcode::ADD);
                    break;
                }
            }

            if (!node.left || !node.right) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            const bool use_float =
                node.left->resolved_type.pointer_depth == 0 &&
                node.right->resolved_type.pointer_depth == 0 &&
                (node.left->resolved_type.kind == oscc::frontend::TypeKind::FLOAT ||
                    node.right->resolved_type.kind == oscc::frontend::TypeKind::FLOAT);

            if (use_float) {
                generate_expression_as(
                    *node.left,
                    oscc::frontend::Type{ oscc::frontend::TypeKind::FLOAT, 0 }
                );
                generate_expression_as(
                    *node.right,
                    oscc::frontend::Type{ oscc::frontend::TypeKind::FLOAT, 0 }
                );
            }
            else {
                generate_expression(*node.left);
                generate_expression(*node.right);
            }

            const bool use_unsigned =
                !use_float &&
                ((node.left && node.left->resolved_type.is_unsigned) ||
                    (node.right && node.right->resolved_type.is_unsigned));

            switch (node.op) {
            case BinaryOp::ADD:
                emit(use_float ? shared::vm::Opcode::FADD : shared::vm::Opcode::ADD);
                break;

            case BinaryOp::SUB:
                emit(use_float ? shared::vm::Opcode::FSUB : shared::vm::Opcode::SUB);
                break;

            case BinaryOp::MUL:
                emit(use_float ? shared::vm::Opcode::FMUL : shared::vm::Opcode::MUL);
                break;

            case BinaryOp::DIV:
                if (use_float) {
                    emit(shared::vm::Opcode::FDIV);
                }
                else {
                    emit(use_unsigned ? shared::vm::Opcode::UDIV : shared::vm::Opcode::DIV);
                }
                break;

            case BinaryOp::MOD:
                emit(use_unsigned ? shared::vm::Opcode::UMOD : shared::vm::Opcode::MOD);
                break;

            case BinaryOp::EQ:
                emit(use_float ? shared::vm::Opcode::FCMP_EQ : shared::vm::Opcode::CMP_EQ);
                break;

            case BinaryOp::NEQ:
                emit(use_float ? shared::vm::Opcode::FCMP_NE : shared::vm::Opcode::CMP_NE);
                break;

            case BinaryOp::LT:
                if (use_float) {
                    emit(shared::vm::Opcode::FCMP_LT);
                }
                else {
                    emit(use_unsigned ? shared::vm::Opcode::UCMP_LT : shared::vm::Opcode::CMP_LT);
                }
                break;

            case BinaryOp::GT:
                if (use_float) {
                    emit(shared::vm::Opcode::FCMP_GT);
                }
                else {
                    emit(use_unsigned ? shared::vm::Opcode::UCMP_GT : shared::vm::Opcode::CMP_GT);
                }
                break;

            case BinaryOp::LTE:
                if (use_float) {
                    emit(shared::vm::Opcode::FCMP_LE);
                }
                else {
                    emit(use_unsigned ? shared::vm::Opcode::UCMP_LE : shared::vm::Opcode::CMP_LE);
                }
                break;

            case BinaryOp::GTE:
                if (use_float) {
                    emit(shared::vm::Opcode::FCMP_GE);
                }
                else {
                    emit(use_unsigned ? shared::vm::Opcode::UCMP_GE : shared::vm::Opcode::CMP_GE);
                }
                break;

            default:
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            break;
        }

        case ExprKind::UNARY: {
            const auto& node = static_cast<const UnaryExpr&>(expression);

            if (!node.operand) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            switch (node.op) {
            case UnaryOp::NEGATE:
                generate_expression(*node.operand);

                if (expression.resolved_type.pointer_depth == 0 &&
                    expression.resolved_type.kind == oscc::frontend::TypeKind::FLOAT) {
                    emit(shared::vm::Opcode::FNEG);
                }
                else {
                    emit(shared::vm::Opcode::NEG);
                }
                break;

            case UnaryOp::NOT:
                generate_condition(*node.operand);
                emit(shared::vm::Opcode::NOT);
                break;

            case UnaryOp::ADDRESS_OF:
                if (!generate_address(*node.operand)) {
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                }
                break;

            case UnaryOp::DEREFERENCE:
                generate_expression(*node.operand);
                emit(get_load_opcode(expression.resolved_type));
                break;

            default:
                break;
            }

            break;
        }

        case ExprKind::UPDATE: {
            const auto& node = static_cast<const UpdateExpr&>(expression);

            if (!node.target || node.target->kind != ExprKind::IDENTIFIER) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            const auto& target = static_cast<const IdentifierExpr&>(*node.target);

            const bool is_prefix =
                node.op == UpdateOp::PRE_INCREMENT ||
                node.op == UpdateOp::PRE_DECREMENT;

            const bool is_increment =
                node.op == UpdateOp::PRE_INCREMENT ||
                node.op == UpdateOp::POST_INCREMENT;

            LocalVar local_var{};
            if (lookup_local(target.name, local_var)) {
                const bool is_int32 =
                    local_var.type.pointer_depth == 0 &&
                    get_load_opcode(local_var.type) == shared::vm::Opcode::LOAD_32 &&
                    local_var.type.kind != oscc::frontend::TypeKind::FLOAT;

                // Fast path: INC_LOCAL pushes new value, suitable for both
                // prefix (need new value) and statement context (result discarded)
                if (is_int32 && is_increment && is_prefix) {
                    emit(shared::vm::Opcode::INC_LOCAL, static_cast<int32_t>(local_var.bp_offset));
                    break;
                }

                // Postfix int: push old value, then increment in place
                if (is_int32 && is_increment && !is_prefix) {
                    emit(shared::vm::Opcode::LOAD_LOCAL_32, static_cast<int32_t>(local_var.bp_offset));
                    emit(shared::vm::Opcode::INC_LOCAL, static_cast<int32_t>(local_var.bp_offset));
                    emit(shared::vm::Opcode::POP);
                    break;
                }

                const shared::vm::Opcode store_opcode = get_store_opcode(local_var.type);
                const bool use_float =
                    local_var.type.pointer_depth == 0 &&
                    local_var.type.kind == oscc::frontend::TypeKind::FLOAT;

                const shared::vm::Opcode update_opcode =
                    is_increment
                    ? (use_float ? shared::vm::Opcode::FADD : shared::vm::Opcode::ADD)
                    : (use_float ? shared::vm::Opcode::FSUB : shared::vm::Opcode::SUB);

                if (is_prefix) {
                    if (!generate_address(*node.target)) {
                        emit(shared::vm::Opcode::PUSH_CONST, 0);
                        break;
                    }

                    generate_expression(*node.target);

                    if (use_float) {
                        emit_float_const(1.0f);
                    }
                    else {
                        emit(shared::vm::Opcode::PUSH_CONST, 1);
                    }

                    emit(update_opcode);
                    emit(store_opcode);

                    generate_expression(*node.target);
                    break;
                }

                generate_expression(*node.target);

                if (!generate_address(*node.target)) {
                    emit(shared::vm::Opcode::POP);
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                    break;
                }

                generate_expression(*node.target);

                if (use_float) {
                    emit_float_const(1.0f);
                }
                else {
                    emit(shared::vm::Opcode::PUSH_CONST, 1);
                }

                emit(update_opcode);
                emit(store_opcode);
                break;
            }

            auto global_found = _global_vars.find(target.name);
            if (global_found != _global_vars.end()) {
                const bool use_float =
                    global_found->second.type.pointer_depth == 0 &&
                    global_found->second.type.kind == oscc::frontend::TypeKind::FLOAT;

                const shared::vm::Opcode update_opcode =
                    is_increment
                    ? (use_float ? shared::vm::Opcode::FADD : shared::vm::Opcode::ADD)
                    : (use_float ? shared::vm::Opcode::FSUB : shared::vm::Opcode::SUB);

                if (is_prefix) {
                    emit(shared::vm::Opcode::LOAD_GLOBAL, global_found->second.index);

                    if (use_float) {
                        emit_float_const(1.0f);
                    }
                    else {
                        emit(shared::vm::Opcode::PUSH_CONST, 1);
                    }

                    emit(update_opcode);
                    emit_implicit_conversion(
                        use_float ? Type{ TypeKind::FLOAT, 0 } : Type{ TypeKind::INT, 0 },
                        global_found->second.type
                    );
                    emit(shared::vm::Opcode::DUP);
                    emit(shared::vm::Opcode::STORE_GLOBAL, global_found->second.index);
                    break;
                }

                emit(shared::vm::Opcode::LOAD_GLOBAL, global_found->second.index);
                emit(shared::vm::Opcode::DUP);

                if (use_float) {
                    emit_float_const(1.0f);
                }
                else {
                    emit(shared::vm::Opcode::PUSH_CONST, 1);
                }

                emit(update_opcode);
                emit_implicit_conversion(
                    use_float ? Type{ TypeKind::FLOAT, 0 } : Type{ TypeKind::INT, 0 },
                    global_found->second.type
                );
                emit(shared::vm::Opcode::STORE_GLOBAL, global_found->second.index);
                break;
            }

            emit(shared::vm::Opcode::PUSH_CONST, 0);
            break;
        }

        case ExprKind::CALL: {
            const auto& node = static_cast<const CallExpr&>(expression);

            if (node.callee == "__syscall") {
                if (node.arguments.empty()) {
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                    break;
                }

                if (!node.arguments[0] || node.arguments[0]->kind != ExprKind::INT_LITERAL) {
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                    break;
                }

                const auto& syscall_id_expr =
                    static_cast<const IntLiteralExpr&>(*node.arguments[0]);

                const int32_t syscall_id = static_cast<int32_t>(syscall_id_expr.value);
                const uint32_t arg_count = static_cast<uint32_t>(node.arguments.size() - 1);

                for (size_t i = 1; i < node.arguments.size(); ++i) {
                    if (node.arguments[i]) {
                        generate_expression(*node.arguments[i]);
                    }
                    else {
                        emit(shared::vm::Opcode::PUSH_CONST, 0);
                    }
                }

                emit(shared::vm::Opcode::PUSH_CONST, static_cast<int32_t>(arg_count));
                emit(shared::vm::Opcode::SYSCALL, syscall_id);
                break;
            }

            int32_t function_index = -1;
            if (!lookup_function_index(node.callee, function_index)) {
                // Check if callee is a function pointer variable
                auto global_fp = _global_vars.find(node.callee);
                if (global_fp != _global_vars.end() &&
                    global_fp->second.type.kind == oscc::frontend::TypeKind::FUNCTION_POINTER) {

                    for (size_t i = 0; i < node.arguments.size(); ++i) {
                        if (node.arguments[i]) {
                            generate_expression(*node.arguments[i]);
                        }
                        else {
                            emit(shared::vm::Opcode::PUSH_CONST, 0);
                        }
                    }

                    emit(shared::vm::Opcode::LOAD_GLOBAL, global_fp->second.index);
                    emit(shared::vm::Opcode::CALL_INDIRECT);
                    break;
                }

                LocalVar local_fp{};
                if (lookup_local(node.callee, local_fp) &&
                    local_fp.type.kind == oscc::frontend::TypeKind::FUNCTION_POINTER) {

                    for (size_t i = 0; i < node.arguments.size(); ++i) {
                        if (node.arguments[i]) {
                            generate_expression(*node.arguments[i]);
                        }
                        else {
                            emit(shared::vm::Opcode::PUSH_CONST, 0);
                        }
                    }

                    emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, static_cast<int32_t>(local_fp.bp_offset));
                    emit(shared::vm::Opcode::LOAD_32);
                    emit(shared::vm::Opcode::CALL_INDIRECT);
                    break;
                }

                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            const oscc::frontend::Function* target_function = nullptr;

            if (_program != nullptr &&
                function_index >= 0 &&
                static_cast<size_t>(function_index) < _program->functions.size() &&
                _program->functions[function_index]) {
                target_function = _program->functions[function_index].get();
            }

            for (size_t i = 0; i < node.arguments.size(); ++i) {
                if (!node.arguments[i]) {
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                    continue;
                }

                if (target_function != nullptr &&
                    i < target_function->parameters.size()) {
                    generate_expression_as(
                        *node.arguments[i],
                        target_function->parameters[i].type
                    );
                }
                else {
                    generate_expression(*node.arguments[i]);
                }
            }

            emit(shared::vm::Opcode::CALL, function_index);
            break;
        }

        case ExprKind::SCOPE_ACCESS: {
            const auto& node = static_cast<const oscc::frontend::ScopeAccessExpr&>(expression);

            const std::string key = node.scope_name + "::" + node.member_name;

            auto found = _enum_constants.find(key);
            if (found != _enum_constants.end()) {
                emit(shared::vm::Opcode::PUSH_CONST, static_cast<int32_t>(found->second));
            }
            else {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
            }
            break;
        }

        case ExprKind::CAST: {
            const auto& node = static_cast<const oscc::frontend::CastExpr&>(expression);

            if (!node.operand) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            generate_expression(*node.operand);
            emit_implicit_conversion(node.operand->resolved_type, node.target_type);
            break;
        }

        case ExprKind::TERNARY: {
            const auto& node = static_cast<const oscc::frontend::TernaryExpr&>(expression);

            if (!node.condition || !node.then_expr || !node.else_expr) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            generate_condition(*node.condition);
            const size_t false_jump = emit_jump(shared::vm::Opcode::JMP_IF_FALSE);

            generate_expression_as(*node.then_expr, expression.resolved_type);
            const size_t end_jump = emit_jump(shared::vm::Opcode::JMP);

            patch_jump(false_jump, current_offset());
            generate_expression_as(*node.else_expr, expression.resolved_type);

            patch_jump(end_jump, current_offset());
            break;
        }

        default:
            emit(shared::vm::Opcode::PUSH_CONST, 0);
            break;
        }
    }

    void BytecodeGenerator::generate_expression_as(
        const oscc::frontend::Expression& expression,
        oscc::frontend::Type target_type
    ) {
        generate_expression(expression);
        emit_implicit_conversion(expression.resolved_type, target_type);
    }

    // Float conditions are normalized by comparing against 0.0f.
    void BytecodeGenerator::generate_condition(const oscc::frontend::Expression& expression) {
        generate_expression(expression);

        if (expression.resolved_type.pointer_depth == 0 &&
            expression.resolved_type.kind == oscc::frontend::TypeKind::FLOAT) {
            emit_float_const(0.0f);
            emit(shared::vm::Opcode::FCMP_NE);
        }
    }

    bool BytecodeGenerator::generate_address(const oscc::frontend::Expression& expression) {
        using namespace oscc::frontend;

        switch (expression.kind) {
        case ExprKind::IDENTIFIER: {
            const auto& node = static_cast<const IdentifierExpr&>(expression);

            LocalVar local_var{};
            if (lookup_local(node.name, local_var)) {
                emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, static_cast<int32_t>(local_var.bp_offset));
                return true;
            }

            auto global_found = _global_vars.find(node.name);
            if (global_found != _global_vars.end()) {
                emit(shared::vm::Opcode::LOAD_GLOBAL, global_found->second.index);
                return true;
            }

            return false;
        }

        case ExprKind::INDEX: {
            const auto& node = static_cast<const IndexExpr&>(expression);

            if (!node.base || !node.index) {
                return false;
            }

            generate_expression(*node.base);
            generate_expression(*node.index);

            const uint32_t element_size = get_index_element_size(*node.base);

            if (element_size != 1) {
                emit(shared::vm::Opcode::PUSH_CONST, static_cast<int32_t>(element_size));
                emit(shared::vm::Opcode::MUL);
            }

            emit(shared::vm::Opcode::ADD);
            return true;
        }

        case ExprKind::MEMBER_ACCESS: {
            const auto& node = static_cast<const MemberAccessExpr&>(expression);

            if (!node.object) {
                return false;
            }

            const oscc::frontend::Type object_type = node.object->resolved_type;

            uint32_t field_offset = 0;
            oscc::frontend::Type field_type{};

            if (!get_field_offset(object_type.struct_name, node.member, field_offset, field_type)) {
                return false;
            }

            if (!generate_address(*node.object)) {
                return false;
            }

            if (field_offset != 0) {
                emit(shared::vm::Opcode::PUSH_CONST, static_cast<int32_t>(field_offset));
                emit(shared::vm::Opcode::ADD);
            }

            return true;
        }

        case ExprKind::UNARY: {
            const auto& node = static_cast<const UnaryExpr&>(expression);

            if (node.op == UnaryOp::DEREFERENCE && node.operand) {
                generate_expression(*node.operand);
                return true;
            }

            return false;
        }

        default:
            return false;
        }
    }

} // namespace oscc::codegen