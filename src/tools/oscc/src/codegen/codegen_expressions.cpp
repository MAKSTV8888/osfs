#include <oscc/codegen/bytecode_generator.h>
#include <oscc/target_model/data_model.h>

#include <cstring>

namespace oscc::codegen {

    namespace {
        shared::vm::Opcode bitwise_opcode(oscc::frontend::BinaryOp op, bool wide, bool is_unsigned) {
            using oscc::frontend::BinaryOp;
            using shared::vm::Opcode;
            switch (op) {
            case BinaryOp::BIT_AND:
                return wide ? Opcode::BIT_AND_64 : Opcode::BIT_AND_32;
            case BinaryOp::BIT_OR:
                return wide ? Opcode::BIT_OR_64 : Opcode::BIT_OR_32;
            case BinaryOp::BIT_XOR:
                return wide ? Opcode::BIT_XOR_64 : Opcode::BIT_XOR_32;
            case BinaryOp::SHIFT_LEFT:
                return wide ? Opcode::SHL_64 : Opcode::SHL_32;
            case BinaryOp::SHIFT_RIGHT:
                return wide ? (is_unsigned ? Opcode::SHR_U64 : Opcode::SHR_I64)
                            : (is_unsigned ? Opcode::SHR_U32 : Opcode::SHR_I32);
            default:
                return Opcode::HALT; // unreachable after semantic analysis
            }
        }
    } // namespace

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
            const auto* bit_field = node.target->kind == ExprKind::MEMBER_ACCESS
                ? &static_cast<const MemberAccessExpr&>(*node.target) : nullptr;
            if (bit_field && bit_field->bit_width < 0) bit_field = nullptr;
            if (node.is_compound) {
                const uint32_t address_slot = reserve_frame(8, 8);
                if (!generate_address(*node.target)) {
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                    break;
                }
                emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, address_slot);
                emit(shared::vm::Opcode::SWAP);
                emit(shared::vm::Opcode::STORE_64);
                emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, address_slot);
                emit(shared::vm::Opcode::LOAD_64);
                if (bit_field) {
                    emit_bit_field_read(target_type, static_cast<uint32_t>(bit_field->bit_width), bit_field->bit_offset);
                }
                else {
                    emit(get_load_opcode(target_type));
                }
                const bool pointer_arithmetic = target_type.pointer_depth > 0;
                emit_implicit_conversion(target_type, node.operation_type);
                const bool shift =
                    node.compound_op == BinaryOp::SHIFT_LEFT || node.compound_op == BinaryOp::SHIFT_RIGHT;
                if (pointer_arithmetic) {
                    Type offset_type{ TypeKind::LONG_LONG, 0 };
                    offset_type.is_unsigned = node.value->resolved_type.is_unsigned;
                    generate_expression_as(*node.value, offset_type);
                    Type pointee = target_type;
                    remove_pointer(pointee);
                    const uint32_t stride = get_type_size(pointee);
                    if (stride != 1) {
                        emit(shared::vm::Opcode::PUSH_CONST, stride);
                        emit(shared::vm::Opcode::MUL_I64);
                    }
                }
                else {
                    generate_expression_as(
                        *node.value,
                        shift ? target::promote_integer(node.value->resolved_type) : node.operation_type
                    );
                }
                using shared::vm::Opcode;
                const bool wide = pointer_arithmetic || node.operation_type.kind == TypeKind::LONG_LONG;
                const bool single = node.operation_type.kind == TypeKind::FLOAT;
                const bool fp64 = node.operation_type.kind == TypeKind::DOUBLE;
                const bool uns = node.operation_type.is_unsigned;
                switch (node.compound_op) {
                case BinaryOp::ADD:
                    emit(fp64 ? Opcode::F64_ADD : single ? Opcode::FADD : wide ? Opcode::ADD_I64 : Opcode::ADD);
                    break;
                case BinaryOp::SUB:
                    emit(fp64 ? Opcode::F64_SUB : single ? Opcode::FSUB : wide ? Opcode::SUB_I64 : Opcode::SUB);
                    break;
                case BinaryOp::MUL:
                    emit(fp64 ? Opcode::F64_MUL : single ? Opcode::FMUL : wide ? Opcode::MUL_I64 : Opcode::MUL);
                    break;
                case BinaryOp::DIV:
                    emit(fp64 ? Opcode::F64_DIV : single ? Opcode::FDIV :
                         wide ? (uns ? Opcode::UDIV_I64 : Opcode::DIV_I64) : (uns ? Opcode::UDIV : Opcode::DIV));
                    break;
                case BinaryOp::MOD:
                    emit(wide ? (uns ? Opcode::UMOD_I64 : Opcode::MOD_I64) : (uns ? Opcode::UMOD : Opcode::MOD));
                    break;
                default:
                    emit(bitwise_opcode(node.compound_op, wide, uns));
                    break;
                }
                emit_implicit_conversion(node.operation_type, target_type);
                if (!bit_field) emit(shared::vm::Opcode::DUP);
                emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, address_slot);
                emit(shared::vm::Opcode::LOAD_64);
                emit(shared::vm::Opcode::SWAP);
                if (bit_field) {
                    emit_bit_field_write(target_type, static_cast<uint32_t>(bit_field->bit_width), bit_field->bit_offset);
                }
                else {
                    emit(get_store_opcode(target_type));
                }
                break;
            }
            if (bit_field) {
                if (!generate_address(*node.target)) {
                    _module.valid = false;
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                    break;
                }
                generate_expression_as(*node.value, target_type);
                emit_bit_field_write(target_type, static_cast<uint32_t>(bit_field->bit_width), bit_field->bit_offset);
                break;
            }
            if (is_aggregate_type(target_type)) {
                generate_expression(*node.value);
                if (!generate_address(*node.target)) {
                    emit(shared::vm::Opcode::POP);
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                    break;
                }
                emit_aggregate_copy(get_type_size(target_type));
                break;
            }

            if (node.target->kind == ExprKind::IDENTIFIER) {
                const auto& identifier = static_cast<const IdentifierExpr&>(*node.target);

                LocalVar local_var{};
                auto global_found = _global_vars.find(identifier.name);
                const bool is_local = lookup_local(identifier.name, local_var);
                if ((is_local && local_var.static_index >= 0) ||
                    (!is_local && global_found != _global_vars.end())) {
                    generate_expression_as(*node.value, target_type);
                    emit(shared::vm::Opcode::DUP);
                    emit(
                        shared::vm::Opcode::STORE_GLOBAL,
                        is_local ? local_var.static_index : global_found->second.index
                    );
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
            emit(shared::vm::Opcode::PUSH_CONST, node.value);
            break;
        }

        case ExprKind::FLOAT_LITERAL: {
            const auto& node = static_cast<const FloatLiteralExpr&>(expression);
            if (node.is_float) {
                emit_float_const(static_cast<float>(node.value));
            }
            else {
                int64_t bits = 0;
                static_assert(sizeof(bits) == sizeof(node.value));
                std::memcpy(&bits, &node.value, sizeof(bits));
                emit(shared::vm::Opcode::PUSH_CONST, bits);
            }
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

        case ExprKind::COMPOUND_LITERAL: {
            if (!generate_address(expression)) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }
            if (!expression.is_array_object && !is_aggregate_type(expression.resolved_type))
                emit(get_load_opcode(expression.resolved_type));
            break;
        }

        case ExprKind::ALIGNOF_EXPR: {
            const auto& node = static_cast<const AlignofExpr&>(expression);
            emit(shared::vm::Opcode::PUSH_CONST, get_type_alignment(node.target_type));
            break;
        }

        case ExprKind::SIZEOF_EXPR: {
            const auto& node = static_cast<const SizeofExpr&>(expression);

            uint64_t size = 0;
            if (node.target_expr) {
                if (node.target_expr->kind == ExprKind::STRING_LITERAL) {
                    size = static_cast<const StringLiteralExpr&>(*node.target_expr).value.size() + 1;
                }
                else if (node.target_expr->is_array_object) {
                    size = get_type_size(node.target_expr->array_object_type);
                }
                else {
                    size = get_type_size(node.target_expr->resolved_type);
                }
            }
            else {
                size = get_type_size(node.target_type);
            }

            emit(shared::vm::Opcode::PUSH_CONST, static_cast<int64_t>(size));
            break;
        }

        case ExprKind::IDENTIFIER: {
            const auto& node = static_cast<const IdentifierExpr&>(expression);

            LocalVar local_var{};
            if (lookup_local(node.name, local_var)) {
                if (local_var.static_index >= 0) {
                    if (local_var.is_array || is_aggregate_type(local_var.type)) {
                        emit(shared::vm::Opcode::LOAD_GLOBAL_ADDR, local_var.static_index);
                    }
                    else {
                        emit_load_global_value(local_var.static_index, local_var.type);
                    }
                    break;
                }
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
                if (global_found->second.is_array || is_aggregate_type(global_found->second.type)) {
                    emit(shared::vm::Opcode::LOAD_GLOBAL_ADDR, global_found->second.index);
                }
                else {
                    emit_load_global_value(global_found->second.index, global_found->second.type);
                }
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
            if (expression.is_array_object || is_aggregate_type(expression.resolved_type)) {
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

            if (!get_field_offset(
                    object_type.kind, object_type.struct_name, node.member, field_offset, field_type
                )) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            generate_expression(*node.object);

            if (field_offset != 0) {
                emit(shared::vm::Opcode::PUSH_CONST, static_cast<int64_t>(field_offset));
                emit(shared::vm::Opcode::ADD_I64);
            }

            // Array members decay to their first element; aggregate members
            // likewise evaluate to their address.
            if (node.array_size || node.is_flexible_array || is_aggregate_type(field_type)) {
                break;
            }

            if (node.bit_width > 0) {
                emit_bit_field_read(expression.resolved_type, static_cast<uint32_t>(node.bit_width), node.bit_offset);
            }
            else {
                emit(get_load_opcode(expression.resolved_type));
            }

            break;
        }

        case ExprKind::BINARY: {
            const auto& node = static_cast<const BinaryExpr&>(expression);

            if (node.op == BinaryOp::COMMA) {
                if (node.left) {
                    generate_expression(*node.left);
                    emit(shared::vm::Opcode::POP);
                }
                if (node.right) generate_expression(*node.right);
                else emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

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

            if ((node.op == BinaryOp::ADD || node.op == BinaryOp::SUB) && node.left && node.right) {
                const oscc::frontend::Type left_type = node.left->resolved_type;
                const oscc::frontend::Type right_type = node.right->resolved_type;

                const bool left_is_pointer = left_type.pointer_depth > 0;
                const bool right_is_pointer = right_type.pointer_depth > 0;
                const bool left_is_numeric =
                    left_type.pointer_depth == 0 &&
                    (left_type.kind == TypeKind::INT || left_type.kind == TypeKind::CHAR ||
                     left_type.kind == TypeKind::SHORT || left_type.kind == TypeKind::LONG ||
                     left_type.kind == TypeKind::BOOL || left_type.kind == TypeKind::LONG_LONG ||
                     left_type.kind == TypeKind::ENUM);
                const bool right_is_numeric =
                    right_type.pointer_depth == 0 &&
                    (right_type.kind == TypeKind::INT || right_type.kind == TypeKind::CHAR ||
                     right_type.kind == TypeKind::SHORT || right_type.kind == TypeKind::LONG ||
                     right_type.kind == TypeKind::BOOL || right_type.kind == TypeKind::LONG_LONG ||
                     right_type.kind == TypeKind::ENUM);

                if (left_is_pointer && right_is_pointer && node.op == BinaryOp::SUB) {
                    generate_expression(*node.left);
                    generate_expression(*node.right);
                    emit(shared::vm::Opcode::SUB_I64);
                    Type pointee = left_type;
                    remove_pointer(pointee);
                    const uint32_t scale = get_type_size(pointee);
                    if (scale != 1) {
                        emit(shared::vm::Opcode::PUSH_CONST, scale);
                        emit(shared::vm::Opcode::DIV_I64);
                    }
                    break;
                }
                if (left_is_pointer && right_is_numeric) {
                    generate_expression(*node.left);
                    generate_expression(*node.right);
                    if (right_type.kind != TypeKind::LONG_LONG) {
                        emit(
                            right_type.is_unsigned ? shared::vm::Opcode::U32_TO_I64
                                                   : shared::vm::Opcode::I32_TO_I64
                        );
                    }

                    oscc::frontend::Type pointee_type = left_type;
                    remove_pointer(pointee_type);

                    const uint32_t scale = get_type_size(pointee_type);
                    if (scale != 1) {
                        emit(shared::vm::Opcode::PUSH_CONST, static_cast<int64_t>(scale));
                        emit(shared::vm::Opcode::MUL_I64);
                    }

                    emit(
                        node.op == BinaryOp::ADD ? shared::vm::Opcode::ADD_I64 : shared::vm::Opcode::SUB_I64
                    );
                    break;
                }

                if (left_is_numeric && right_is_pointer && node.op == BinaryOp::ADD) {
                    generate_expression(*node.left);
                    if (left_type.kind != TypeKind::LONG_LONG) {
                        emit(
                            left_type.is_unsigned ? shared::vm::Opcode::U32_TO_I64
                                                  : shared::vm::Opcode::I32_TO_I64
                        );
                    }

                    oscc::frontend::Type pointee_type = right_type;
                    remove_pointer(pointee_type);

                    const uint32_t scale = get_type_size(pointee_type);
                    if (scale != 1) {
                        emit(shared::vm::Opcode::PUSH_CONST, static_cast<int64_t>(scale));
                        emit(shared::vm::Opcode::MUL_I64);
                    }

                    generate_expression(*node.right);
                    emit(shared::vm::Opcode::ADD_I64);
                    break;
                }
            }

            if (!node.left || !node.right) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            using shared::vm::Opcode;
            const Type left = node.left->resolved_type;
            const Type right = node.right->resolved_type;
            const bool bitwise = node.op == BinaryOp::BIT_AND || node.op == BinaryOp::BIT_OR ||
                                 node.op == BinaryOp::BIT_XOR || node.op == BinaryOp::SHIFT_LEFT ||
                                 node.op == BinaryOp::SHIFT_RIGHT;
            if (bitwise) {
                const bool shift = node.op == BinaryOp::SHIFT_LEFT || node.op == BinaryOp::SHIFT_RIGHT;
                const Type result = expression.resolved_type;
                generate_expression_as(*node.left, result);
                generate_expression_as(*node.right, shift ? target::promote_integer(right) : result);
                emit(bitwise_opcode(node.op, result.kind == TypeKind::LONG_LONG, result.is_unsigned));
                break;
            }
            const bool use_double = left.pointer_depth == 0 && right.pointer_depth == 0 &&
                                    (left.kind == TypeKind::DOUBLE || right.kind == TypeKind::DOUBLE);
            const bool use_float =
                use_double || (left.pointer_depth == 0 && right.pointer_depth == 0 &&
                               (left.kind == TypeKind::FLOAT || right.kind == TypeKind::FLOAT));
            const bool use_pointer = left.pointer_depth > 0 || right.pointer_depth > 0 ||
                                     left.kind == TypeKind::FUNCTION_POINTER ||
                                     right.kind == TypeKind::FUNCTION_POINTER;
            const bool use_wide = !use_float && (use_pointer || left.kind == TypeKind::LONG_LONG ||
                                                 right.kind == TypeKind::LONG_LONG);
            const bool use_unsigned =
                use_pointer || (!use_float && target::common_integer_type(left, right).is_unsigned);
            if (use_float) {
                const Type fp{ use_double ? TypeKind::DOUBLE : TypeKind::FLOAT, 0 };
                generate_expression_as(*node.left, fp);
                generate_expression_as(*node.right, fp);
            }
            else if (use_wide && !use_pointer) {
                Type common{ TypeKind::LONG_LONG, 0 };
                common.is_unsigned = use_unsigned;
                generate_expression_as(*node.left, common);
                generate_expression_as(*node.right, common);
            }
            else {
                generate_expression(*node.left);
                generate_expression(*node.right);
            }
            switch (node.op) {
            case BinaryOp::ADD:
                emit(
                    use_double  ? Opcode::F64_ADD
                    : use_float ? Opcode::FADD
                    : use_wide  ? Opcode::ADD_I64
                                : Opcode::ADD
                );
                break;
            case BinaryOp::SUB:
                emit(
                    use_double  ? Opcode::F64_SUB
                    : use_float ? Opcode::FSUB
                    : use_wide  ? Opcode::SUB_I64
                                : Opcode::SUB
                );
                break;
            case BinaryOp::MUL:
                emit(
                    use_double  ? Opcode::F64_MUL
                    : use_float ? Opcode::FMUL
                    : use_wide  ? Opcode::MUL_I64
                                : Opcode::MUL
                );
                break;
            case BinaryOp::DIV:
                emit(
                    use_double  ? Opcode::F64_DIV
                    : use_float ? Opcode::FDIV
                    : use_wide  ? (use_unsigned ? Opcode::UDIV_I64 : Opcode::DIV_I64)
                                : (use_unsigned ? Opcode::UDIV : Opcode::DIV)
                );
                break;
            case BinaryOp::MOD:
                emit(
                    use_wide ? (use_unsigned ? Opcode::UMOD_I64 : Opcode::MOD_I64)
                             : (use_unsigned ? Opcode::UMOD : Opcode::MOD)
                );
                break;
            case BinaryOp::EQ:
                emit(
                    use_double  ? Opcode::F64_CMP_EQ
                    : use_float ? Opcode::FCMP_EQ
                    : use_wide  ? Opcode::CMP_EQ_I64
                                : Opcode::CMP_EQ
                );
                break;
            case BinaryOp::NEQ:
                emit(
                    use_double  ? Opcode::F64_CMP_NE
                    : use_float ? Opcode::FCMP_NE
                    : use_wide  ? Opcode::CMP_NE_I64
                                : Opcode::CMP_NE
                );
                break;
            case BinaryOp::LT:
                emit(
                    use_double  ? Opcode::F64_CMP_LT
                    : use_float ? Opcode::FCMP_LT
                    : use_wide  ? (use_unsigned ? Opcode::UCMP_LT_I64 : Opcode::CMP_LT_I64)
                                : (use_unsigned ? Opcode::UCMP_LT : Opcode::CMP_LT)
                );
                break;
            case BinaryOp::GT:
                emit(
                    use_double  ? Opcode::F64_CMP_GT
                    : use_float ? Opcode::FCMP_GT
                    : use_wide  ? (use_unsigned ? Opcode::UCMP_GT_I64 : Opcode::CMP_GT_I64)
                                : (use_unsigned ? Opcode::UCMP_GT : Opcode::CMP_GT)
                );
                break;
            case BinaryOp::LTE:
                emit(
                    use_double  ? Opcode::F64_CMP_LE
                    : use_float ? Opcode::FCMP_LE
                    : use_wide  ? (use_unsigned ? Opcode::UCMP_LE_I64 : Opcode::CMP_LE_I64)
                                : (use_unsigned ? Opcode::UCMP_LE : Opcode::CMP_LE)
                );
                break;
            case BinaryOp::GTE:
                emit(
                    use_double  ? Opcode::F64_CMP_GE
                    : use_float ? Opcode::FCMP_GE
                    : use_wide  ? (use_unsigned ? Opcode::UCMP_GE_I64 : Opcode::CMP_GE_I64)
                                : (use_unsigned ? Opcode::UCMP_GE : Opcode::CMP_GE)
                );
                break;
            default:
                emit(Opcode::PUSH_CONST, 0);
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
            case UnaryOp::POSITIVE:
                generate_expression_as(*node.operand, expression.resolved_type);
                break;
            case UnaryOp::BIT_NOT:
                generate_expression_as(*node.operand, expression.resolved_type);
                emit(
                    expression.resolved_type.kind == TypeKind::LONG_LONG ? shared::vm::Opcode::BIT_NOT_64
                                                                         : shared::vm::Opcode::BIT_NOT_32
                );
                break;
            case UnaryOp::NEGATE:
                generate_expression(*node.operand);

                if (expression.resolved_type.pointer_depth == 0 &&
                    expression.resolved_type.kind == oscc::frontend::TypeKind::FLOAT) {
                    emit(shared::vm::Opcode::FNEG);
                }
                else if (expression.resolved_type.kind == TypeKind::DOUBLE) {
                    emit(shared::vm::Opcode::F64_NEG);
                }
                else if (expression.resolved_type.kind == TypeKind::LONG_LONG) {
                    emit(shared::vm::Opcode::NEG_I64);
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
                if (node.operand->kind == ExprKind::IDENTIFIER &&
                    node.operand->resolved_type.kind == TypeKind::FUNCTION_POINTER &&
                    node.operand->resolved_type.pointer_depth == 0) {
                    const auto& name = static_cast<const IdentifierExpr&>(*node.operand).name;
                    LocalVar local{};
                    int32_t function_index = -1;
                    if (!lookup_local(name, local) && _global_vars.find(name) == _global_vars.end() &&
                        lookup_function_index(name, function_index)) {
                        generate_expression(*node.operand);
                        break;
                    }
                }
                if (!generate_address(*node.operand)) {
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                }
                break;

            case UnaryOp::DEREFERENCE:
                generate_expression(*node.operand);
                if (!expression.is_array_object && !is_aggregate_type(expression.resolved_type)) {
                    emit(get_load_opcode(expression.resolved_type));
                }
                break;

            default:
                break;
            }

            break;
        }

        case ExprKind::UPDATE: {
            const auto& node = static_cast<const UpdateExpr&>(expression);

            if (node.target && node.target->kind == ExprKind::MEMBER_ACCESS) {
                const auto& field = static_cast<const MemberAccessExpr&>(*node.target);
                if (field.bit_width > 0) {
                    using shared::vm::Opcode;
                    const uint32_t address_slot = reserve_frame(8, 8);
                    if (!generate_address(field)) {
                        _module.valid = false;
                        emit(Opcode::PUSH_CONST, 0);
                        break;
                    }
                    emit(Opcode::LOAD_LOCAL_ADDR, address_slot);
                    emit(Opcode::SWAP);
                    emit(Opcode::STORE_64);
                    emit(Opcode::LOAD_LOCAL_ADDR, address_slot);
                    emit(Opcode::LOAD_64);
                    emit_bit_field_read(field.resolved_type, static_cast<uint32_t>(field.bit_width), field.bit_offset);
                    const bool prefix = node.op == UpdateOp::PRE_INCREMENT || node.op == UpdateOp::PRE_DECREMENT;
                    const bool increment = node.op == UpdateOp::PRE_INCREMENT || node.op == UpdateOp::POST_INCREMENT;
                    if (!prefix) emit(Opcode::DUP);
                    emit(Opcode::PUSH_CONST, 1);
                    const bool wide = field.resolved_type.kind == TypeKind::LONG_LONG;
                    emit(increment ? (wide ? Opcode::ADD_I64 : Opcode::ADD)
                                   : (wide ? Opcode::SUB_I64 : Opcode::SUB));
                    emit_implicit_conversion(target::promote_integer(field.resolved_type), field.resolved_type);
                    emit(Opcode::LOAD_LOCAL_ADDR, address_slot);
                    emit(Opcode::LOAD_64);
                    emit(Opcode::SWAP);
                    emit_bit_field_write(field.resolved_type, static_cast<uint32_t>(field.bit_width), field.bit_offset);
                    if (!prefix) emit(Opcode::POP);
                    break;
                }
            }
            if (node.target && node.target->kind != ExprKind::IDENTIFIER) {
                using shared::vm::Opcode;
                const Type type = node.target->resolved_type;
                const uint32_t address_slot = reserve_frame(8, 8);
                if (!generate_address(*node.target)) {
                    _module.valid = false;
                    emit(Opcode::PUSH_CONST, 0);
                    break;
                }
                emit(Opcode::LOAD_LOCAL_ADDR, address_slot);
                emit(Opcode::SWAP);
                emit(Opcode::STORE_64);
                emit(Opcode::LOAD_LOCAL_ADDR, address_slot);
                emit(Opcode::LOAD_64);
                emit(get_load_opcode(type));
                const bool prefix = node.op == UpdateOp::PRE_INCREMENT || node.op == UpdateOp::PRE_DECREMENT;
                const bool increment = node.op == UpdateOp::PRE_INCREMENT || node.op == UpdateOp::POST_INCREMENT;
                if (!prefix) emit(Opcode::DUP);
                const bool pointer = type.pointer_depth > 0;
                const bool fp32 = !pointer && type.kind == TypeKind::FLOAT;
                const bool fp64 = !pointer && type.kind == TypeKind::DOUBLE;
                Type operation = (pointer || fp32 || fp64) ? type : target::promote_integer(type);
                if (fp32) emit_float_const(1.0f);
                else if (fp64) emit(Opcode::PUSH_CONST, INT64_C(0x3ff0000000000000));
                else {
                    Type pointee = type;
                    if (pointer) remove_pointer(pointee);
                    emit(Opcode::PUSH_CONST, pointer ? get_type_size(pointee) : 1);
                }
                const bool wide = pointer || operation.kind == TypeKind::LONG_LONG;
                emit(increment ? (fp64 ? Opcode::F64_ADD : fp32 ? Opcode::FADD : wide ? Opcode::ADD_I64 : Opcode::ADD)
                               : (fp64 ? Opcode::F64_SUB : fp32 ? Opcode::FSUB : wide ? Opcode::SUB_I64 : Opcode::SUB));
                emit_implicit_conversion(operation, type);
                if (prefix) emit(Opcode::DUP);
                emit(Opcode::LOAD_LOCAL_ADDR, address_slot);
                emit(Opcode::LOAD_64);
                emit(Opcode::SWAP);
                emit(get_store_opcode(type));
                break;
            }
            if (!node.target) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            const auto& target = static_cast<const IdentifierExpr&>(*node.target);

            const bool is_prefix = node.op == UpdateOp::PRE_INCREMENT || node.op == UpdateOp::PRE_DECREMENT;

            const bool is_increment =
                node.op == UpdateOp::PRE_INCREMENT || node.op == UpdateOp::POST_INCREMENT;

            LocalVar local_var{};
            const bool is_local = lookup_local(target.name, local_var);
            if (is_local && local_var.static_index < 0) {
                const bool is_int32 = local_var.type.pointer_depth == 0 &&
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
                const bool use_float = local_var.type.pointer_depth == 0 &&
                                       local_var.type.kind == oscc::frontend::TypeKind::FLOAT;

                const bool use_double =
                    local_var.type.pointer_depth == 0 && local_var.type.kind == TypeKind::DOUBLE;
                const bool pointer = local_var.type.pointer_depth > 0;
                const bool wide = local_var.type.kind == TypeKind::LONG_LONG && !pointer;
                auto pointee = local_var.type;
                if (pointer) {
                    remove_pointer(pointee);
                }
                const uint32_t step = pointer ? get_type_size(pointee) : 1;
                const shared::vm::Opcode update_opcode =
                    is_increment ? (use_double          ? shared::vm::Opcode::F64_ADD
                                    : use_float         ? shared::vm::Opcode::FADD
                                    : (pointer || wide) ? shared::vm::Opcode::ADD_I64
                                                        : shared::vm::Opcode::ADD)
                                 : (use_double          ? shared::vm::Opcode::F64_SUB
                                    : use_float         ? shared::vm::Opcode::FSUB
                                    : (pointer || wide) ? shared::vm::Opcode::SUB_I64
                                                        : shared::vm::Opcode::SUB);

                if (is_prefix) {
                    if (!generate_address(*node.target)) {
                        emit(shared::vm::Opcode::PUSH_CONST, 0);
                        break;
                    }

                    generate_expression(*node.target);

                    if (use_double) {
                        emit(shared::vm::Opcode::PUSH_CONST, INT64_C(0x3ff0000000000000));
                    }
                    else if (use_float) {
                        emit_float_const(1.0f);
                    }
                    else {
                        emit(shared::vm::Opcode::PUSH_CONST, step);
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

                if (use_double) {
                    emit(shared::vm::Opcode::PUSH_CONST, INT64_C(0x3ff0000000000000));
                }
                else if (use_float) {
                    emit_float_const(1.0f);
                }
                else {
                    emit(shared::vm::Opcode::PUSH_CONST, step);
                }

                emit(update_opcode);
                emit(store_opcode);
                break;
            }

            auto global_found = _global_vars.find(target.name);
            if ((is_local && local_var.static_index >= 0) ||
                (!is_local && global_found != _global_vars.end())) {
                const GlobalVarInfo global =
                    is_local ? GlobalVarInfo{ local_var.static_index, local_var.type, false, 0 }
                             : global_found->second;
                const bool use_float =
                    global.type.pointer_depth == 0 && global.type.kind == oscc::frontend::TypeKind::FLOAT;

                const bool use_double =
                    global.type.pointer_depth == 0 && global.type.kind == TypeKind::DOUBLE;
                const bool pointer = global.type.pointer_depth > 0;
                const bool wide = global.type.kind == TypeKind::LONG_LONG && !pointer;
                auto pointee = global.type;
                if (pointer) {
                    remove_pointer(pointee);
                }
                const uint32_t step = pointer ? get_type_size(pointee) : 1;
                const shared::vm::Opcode update_opcode =
                    is_increment ? (use_double          ? shared::vm::Opcode::F64_ADD
                                    : use_float         ? shared::vm::Opcode::FADD
                                    : (pointer || wide) ? shared::vm::Opcode::ADD_I64
                                                        : shared::vm::Opcode::ADD)
                                 : (use_double          ? shared::vm::Opcode::F64_SUB
                                    : use_float         ? shared::vm::Opcode::FSUB
                                    : (pointer || wide) ? shared::vm::Opcode::SUB_I64
                                                        : shared::vm::Opcode::SUB);

                if (is_prefix) {
                    emit_load_global_value(global.index, global.type);

                    if (use_double) {
                        emit(shared::vm::Opcode::PUSH_CONST, INT64_C(0x3ff0000000000000));
                    }
                    else if (use_float) {
                        emit_float_const(1.0f);
                    }
                    else {
                        emit(shared::vm::Opcode::PUSH_CONST, step);
                    }

                    emit(update_opcode);
                    emit_implicit_conversion(
                        (pointer || wide || use_double) ? global.type
                        : use_float                     ? Type{ TypeKind::FLOAT, 0 }
                                                        : Type{ TypeKind::INT, 0 },
                        global.type
                    );
                    emit(shared::vm::Opcode::DUP);
                    emit(shared::vm::Opcode::STORE_GLOBAL, global.index);
                    break;
                }

                emit_load_global_value(global.index, global.type);
                emit(shared::vm::Opcode::DUP);

                if (use_double) {
                    emit(shared::vm::Opcode::PUSH_CONST, INT64_C(0x3ff0000000000000));
                }
                else if (use_float) {
                    emit_float_const(1.0f);
                }
                else {
                    emit(shared::vm::Opcode::PUSH_CONST, step);
                }

                emit(update_opcode);
                emit_implicit_conversion(
                    (pointer || wide || use_double) ? global.type
                    : use_float                     ? Type{ TypeKind::FLOAT, 0 }
                                                    : Type{ TypeKind::INT, 0 },
                    global.type
                );
                emit(shared::vm::Opcode::STORE_GLOBAL, global.index);
                break;
            }

            emit(shared::vm::Opcode::PUSH_CONST, 0);
            break;
        }

        case ExprKind::CALL: {
            const auto& node = static_cast<const CallExpr&>(expression);

            if (!node.callee_expr && node.callee == "__builtin_va_start") {
                if (node.arguments.size() != 2 || !node.arguments[0] ||
                    _current_variadic_slot == UINT32_MAX || !generate_address(*node.arguments[0])) {
                    _module.valid = false;
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                    break;
                }
                emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, _current_variadic_slot);
                emit(shared::vm::Opcode::LOAD_64);
                emit(shared::vm::Opcode::STORE_64);
                // Expressions, including void-valued calls, leave one stack value.
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                break;
            }

            if (node.callee == "__syscall") {
                if (node.arguments.empty()) {
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                    break;
                }

                if (!node.arguments[0] || node.arguments[0]->kind != ExprKind::INT_LITERAL) {
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                    break;
                }

                const auto& syscall_id_expr = static_cast<const IntLiteralExpr&>(*node.arguments[0]);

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
            const frontend::Type* function_pointer = nullptr;
            std::vector<frontend::Type> direct_parameters;
            bool direct_variadic = false;
            LocalVar local_fp{};
            auto global_fp = _global_vars.end();
            bool has_local_fp = false;
            const bool name_is_variable =
                !node.callee_expr &&
                (lookup_local(node.callee, local_fp) || _global_vars.find(node.callee) != _global_vars.end());
            const bool direct =
                !node.callee_expr && !name_is_variable && lookup_function_index(node.callee, function_index);
            if (direct) {
                // Bytecode indices are reordered (definitions before imports),
                // so resolve the source signature by name, not by bytecode index.
                if (_program) {
                    for (const auto& function : _program->functions) {
                        if (function && function->name == node.callee) {
                            direct_variadic = function->is_variadic;
                            for (const auto& p : function->parameters) {
                                direct_parameters.push_back(p.type);
                            }
                            break;
                        }
                    }
                }
            }
            else if (node.callee_expr) {
                function_pointer = &node.callee_expr->resolved_type;
            }
            else {
                has_local_fp = lookup_local(node.callee, local_fp);
                global_fp = _global_vars.find(node.callee);
                if (has_local_fp) {
                    function_pointer = &local_fp.type;
                }
                else if (global_fp != _global_vars.end()) {
                    function_pointer = &global_fp->second.type;
                }
            }
            const auto& params =
                direct ? direct_parameters
                       : (function_pointer ? function_pointer->fn_param_types : direct_parameters);
            if (is_aggregate_type(expression.resolved_type)) {
                const uint32_t result = reserve_frame(
                    get_type_size(expression.resolved_type), get_type_alignment(expression.resolved_type)
                );
                emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, result);
            }
            const bool variadic = direct ? direct_variadic : (function_pointer && function_pointer->fn_is_variadic);
            const size_t fixed_count = variadic ? params.size() : node.arguments.size();
            for (size_t i = 0; i < fixed_count; ++i) {
                if (!node.arguments[i]) {
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                    continue;
                }
                if (i < params.size() && is_aggregate_type(params[i])) {
                    // Snapshot now, before evaluating later arguments.
                    generate_expression(*node.arguments[i]);
                    const uint32_t temp =
                        reserve_frame(get_type_size(params[i]), get_type_alignment(params[i]));
                    emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, temp);
                    emit_aggregate_copy(get_type_size(params[i]));
                }
                else if (i < params.size()) {
                    generate_expression_as(*node.arguments[i], params[i]);
                }
                else {
                    generate_expression(*node.arguments[i]);
                }
            }
            if (variadic) {
                using shared::vm::Opcode;
                const size_t extra_count = node.arguments.size() - fixed_count;
                const uint32_t area = reserve_frame((extra_count ? uint64_t{ extra_count } : 1) * 8, 8);
                for (size_t i = 0; i < extra_count; ++i) {
                    const Expression& argument = *node.arguments[fixed_count + i];
                    const Type type = argument.resolved_type;
                    emit(Opcode::LOAD_LOCAL_ADDR, area + static_cast<uint32_t>(i * 8));
                    if (is_aggregate_type(type)) {
                        const uint32_t bytes = get_type_size(type);
                        const uint32_t temp = reserve_frame(bytes, get_type_alignment(type));
                        generate_expression(argument);
                        emit(Opcode::LOAD_LOCAL_ADDR, temp);
                        emit_aggregate_copy(bytes);
                        // Small aggregates reside directly in the slot. All
                        // others are represented by an address to a snapshot.
                        if (bytes == 1) emit(Opcode::LOAD_U8);
                        else if (bytes == 2) emit(Opcode::LOAD_U16);
                        else if (bytes == 4) emit(Opcode::LOAD_32);
                        else if (bytes == 8) emit(Opcode::LOAD_64);
                    }
                    else {
                        Type promoted = type;
                        if (!type.pointer_depth && type.kind != TypeKind::FUNCTION_POINTER) {
                            if (type.kind == TypeKind::FLOAT) promoted = Type{ TypeKind::DOUBLE, 0 };
                            else if (type.kind != TypeKind::DOUBLE) promoted = target::promote_integer(type);
                        }
                        generate_expression_as(argument, promoted);
                    }
                    emit(Opcode::STORE_64);
                }
                emit(Opcode::LOAD_LOCAL_ADDR, area);
            }
            if (direct) {
                emit(shared::vm::Opcode::CALL, function_index);
            }
            else {
                if (node.callee_expr) {
                    generate_expression(*node.callee_expr);
                }
                else if (has_local_fp) {
                    if (local_fp.static_index >= 0) {
                        emit(shared::vm::Opcode::LOAD_GLOBAL, local_fp.static_index);
                    }
                    else {
                        emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, local_fp.bp_offset);
                        emit(shared::vm::Opcode::LOAD_64);
                    }
                }
                else if (global_fp != _global_vars.end()) {
                    emit(shared::vm::Opcode::LOAD_GLOBAL, global_fp->second.index);
                }
                else {
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                }
                emit(shared::vm::Opcode::CALL_INDIRECT);
            }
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
            if (node.target_type.kind != TypeKind::VOID || node.target_type.pointer_depth != 0) {
                emit_implicit_conversion(node.operand->resolved_type, node.target_type);
            }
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
        const oscc::frontend::Expression& expression, oscc::frontend::Type target_type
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
        else if (expression.resolved_type.pointer_depth == 0 &&
                 expression.resolved_type.kind == oscc::frontend::TypeKind::DOUBLE) {
            emit(shared::vm::Opcode::PUSH_CONST, 0);
            emit(shared::vm::Opcode::F64_CMP_NE);
        }
    }

    bool BytecodeGenerator::generate_address(const oscc::frontend::Expression& expression) {
        using namespace oscc::frontend;

        switch (expression.kind) {
        case ExprKind::COMPOUND_LITERAL: {
            const auto& node = static_cast<const CompoundLiteralExpr&>(expression);
            if (!node.initializer) return false;
            const uint32_t bytes = get_type_size(node.object_type);
            if (!bytes) return false;
            if (node.static_storage) {
                const uint64_t slots = (uint64_t{bytes} + 7) / 8;
                if (slots > INT32_MAX || static_cast<uint64_t>(_next_global_index) + slots > INT32_MAX) {
                    _module.valid = false;
                    return false;
                }
                const int32_t global_index = _next_global_index;
                _next_global_index += static_cast<int32_t>(slots);
                emit(shared::vm::Opcode::LOAD_GLOBAL_ADDR, global_index);
            } else {
                const uint32_t offset = reserve_frame(bytes, get_type_alignment(node.object_type));
                emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, offset);
            }
            emit(shared::vm::Opcode::DUP);
            Type element = node.object_type;
            uint32_t count = 0;
            if (!element.array_extents.empty() && !element.array_pointer_depth) {
                count = element.array_extents.front();
                element.array_extents.erase(element.array_extents.begin());
            }
            generate_initializer(*node.initializer, element, count);
            return true;
        }

        case ExprKind::IDENTIFIER: {
            const auto& node = static_cast<const IdentifierExpr&>(expression);

            LocalVar local_var{};
            if (lookup_local(node.name, local_var)) {
                if (local_var.static_index >= 0) {
                    emit(shared::vm::Opcode::LOAD_GLOBAL_ADDR, local_var.static_index);
                    return true;
                }
                emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, static_cast<int32_t>(local_var.bp_offset));
                return true;
            }

            auto global_found = _global_vars.find(node.name);
            if (global_found != _global_vars.end()) {
                emit(shared::vm::Opcode::LOAD_GLOBAL_ADDR, global_found->second.index);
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
            if (node.index->resolved_type.kind != TypeKind::LONG_LONG) {
                emit(
                    node.index->resolved_type.is_unsigned ? shared::vm::Opcode::U32_TO_I64
                                                          : shared::vm::Opcode::I32_TO_I64
                );
            }

            const uint32_t element_size = get_index_element_size(*node.base);

            if (element_size != 1) {
                emit(shared::vm::Opcode::PUSH_CONST, static_cast<int64_t>(element_size));
                emit(shared::vm::Opcode::MUL_I64);
            }

            emit(shared::vm::Opcode::ADD_I64);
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

            if (!get_field_offset(
                    object_type.kind, object_type.struct_name, node.member, field_offset, field_type
                )) {
                return false;
            }

            generate_expression(*node.object);

            if (field_offset != 0) {
                emit(shared::vm::Opcode::PUSH_CONST, static_cast<int64_t>(field_offset));
                emit(shared::vm::Opcode::ADD_I64);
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