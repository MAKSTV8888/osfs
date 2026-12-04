#include <oscc/semantic/semantic_analyzer.h>
#include <oscc/target_model/data_model.h>
#include <oscc/frontend/integer_constant.h>

namespace oscc::semantic {

    namespace {

        oscc::frontend::Type make_type(oscc::frontend::TypeKind kind, uint32_t pointer_depth = 0) {
            return oscc::frontend::Type{ kind, pointer_depth };
        }

        oscc::frontend::Type make_int_type() {
            return make_type(oscc::frontend::TypeKind::INT);
        }

    } // namespace

    oscc::frontend::Type SemanticAnalyzer::analyze_expression(const oscc::frontend::Expression& expression) {
        using namespace oscc::frontend;
        Type result = analyze_expression_impl(expression);
        auto& resolved = const_cast<Expression&>(expression);
        resolved.resolved_type = result;
        resolved.has_resolved_type = true;
        if (constant_integer_type(result) && _program) {
            const auto names = [&](const std::string& name, int64_t& value) {
                const size_t separator = name.find("::");
                if (separator != std::string::npos) {
                    EnumSymbol symbol{};
                    if (!lookup_enum(name.substr(0, separator), symbol)) return false;
                    const auto it = symbol.values.find(name.substr(separator + 2));
                    if (it == symbol.values.end()) return false;
                    value = it->second;
                    return true;
                }
                VariableSymbol symbol{};
                if (!lookup_variable_symbol(name, symbol) || !symbol.is_enum_constant) return false;
                EnumSymbol enum_symbol{};
                if (!lookup_enum(symbol.type.struct_name, enum_symbol)) return false;
                const auto it = enum_symbol.values.find(name);
                if (it == enum_symbol.values.end()) return false;
                value = it->second;
                return true;
            };
            const auto layout = [&](Type type, bool alignment, uint64_t& value) {
                return constant_type_layout(*_program, type, alignment, value);
            };
            IntegerConstant constant;
            if (evaluate_integer_constant(expression, names, layout, constant) && constant.bits == 0)
                result.is_null_pointer_constant = true;
        }
        const_cast<Expression&>(expression).resolved_type = result;
        return result;
    }

    oscc::frontend::Type SemanticAnalyzer::analyze_expression_impl(
        const oscc::frontend::Expression& expression
    ) {
        using namespace oscc::frontend;

        const auto decay_array = [&](Type object_type) {
            auto& node = const_cast<Expression&>(expression);
            node.is_array_object = true;
            node.array_object_type = object_type;
            oscc::frontend::remove_outer_array(object_type);
            add_pointer(object_type);
            if (!object_type.array_extents.empty()) {
                ++object_type.array_pointer_depth;
            }
            return object_type;
        };

        switch (expression.kind) {
        case ExprKind::ASSIGNMENT: {
            const auto& node = static_cast<const AssignmentExpr&>(expression);

            if (!node.target) {
                return make_int_type();
            }

            Type target_type = make_int_type();

            if (node.target->kind == ExprKind::IDENTIFIER) {
                const auto& identifier = static_cast<const IdentifierExpr&>(*node.target);

                VariableSymbol symbol{};
                if (!lookup_variable_symbol(identifier.name, symbol)) {
                    report_error(
                        "variable '" + identifier.name + "' is not declared", node.line, node.column
                    );
                    return make_int_type();
                }

                if (symbol.is_array) {
                    report_error("array name is not assignable", node.line, node.column);
                    return make_int_type();
                }

                if (symbol.type.is_const) {
                    report_error(
                        "cannot assign to const variable '" + identifier.name + "'", node.line, node.column
                    );
                    return make_int_type();
                }

                target_type = symbol.type;
            }
            else {
                target_type = analyze_expression(*node.target);
            }

            if (!is_object_lvalue(*node.target)) {
                report_error("assignment requires a modifiable lvalue", node.line, node.column);
                return make_int_type();
            }
            if (is_aggregate_type(target_type) && contains_const_subobject(target_type)) {
                report_error("cannot assign to aggregate containing a const member", node.line, node.column);
                return make_int_type();
            }
            if (node.target->is_array_object) {
                report_error("array is not assignable", node.line, node.column);
                return make_int_type();
            }
            if (node.target->kind == ExprKind::MEMBER_ACCESS &&
                static_cast<const MemberAccessExpr&>(*node.target).array_size) {
                report_error("array member is not assignable", node.line, node.column);
                return make_int_type();
            }
            if (node.target->kind != ExprKind::IDENTIFIER && target_type.is_const) {
                report_error("cannot assign to const object", node.line, node.column);
                return make_int_type();
            }
            if (node.target->kind == ExprKind::INDEX) {
                const auto& index = static_cast<const IndexExpr&>(*node.target);
                if (index.base && index.base->resolved_type.is_pointee_const) {
                    report_error("cannot assign through pointer to const", node.line, node.column);
                    return make_int_type();
                }
            }

            // Propagate the resolved target type so code generation can emit
            // the correct implicit conversion for assignments.
            const_cast<Expression&>(*node.target).resolved_type = target_type;

            if (node.target->kind == ExprKind::UNARY) {
                const auto& unary = static_cast<const UnaryExpr&>(*node.target);

                if (unary.op == UnaryOp::DEREFERENCE && unary.operand) {
                    Type ptr_type = unary.operand->resolved_type;

                    if (ptr_type.is_pointee_const) {
                        report_error("cannot assign through pointer to const", node.line, node.column);
                        return make_int_type();
                    }
                }
            }

            if (!node.value) {
                return target_type;
            }

            Type value_type = analyze_expression(*node.value);

            if (node.is_compound) {
                const bool arithmetic = node.compound_op == BinaryOp::ADD || node.compound_op == BinaryOp::SUB ||
                    node.compound_op == BinaryOp::MUL || node.compound_op == BinaryOp::DIV ||
                    node.compound_op == BinaryOp::MOD;
                if (arithmetic) {
                    if (target_type.pointer_depth > 0 &&
                        (node.compound_op == BinaryOp::ADD || node.compound_op == BinaryOp::SUB)) {
                        Type pointee = target_type;
                        remove_pointer(pointee);
                        if (!is_numeric_type(value_type) || value_type.kind == TypeKind::FLOAT ||
                            value_type.kind == TypeKind::DOUBLE ||
                            (pointee.kind == TypeKind::VOID && pointee.pointer_depth == 0) ||
                            !compute_type_size(pointee)) {
                            report_error("pointer compound assignment requires a complete object and integer offset",
                                         node.line, node.column);
                        }
                        const_cast<AssignmentExpr&>(node).operation_type = target_type;
                        return target_type;
                    }
                    if (!is_numeric_type(target_type) || !is_numeric_type(value_type) ||
                        (node.compound_op == BinaryOp::MOD &&
                         (target_type.kind == TypeKind::FLOAT || target_type.kind == TypeKind::DOUBLE ||
                          value_type.kind == TypeKind::FLOAT || value_type.kind == TypeKind::DOUBLE))) {
                        report_error("compound assignment requires numeric operands", node.line, node.column);
                        return make_int_type();
                    }
                    Type operation = target::common_integer_type(target_type, value_type);
                    if (target_type.kind == TypeKind::DOUBLE || value_type.kind == TypeKind::DOUBLE) {
                        operation = Type{ TypeKind::DOUBLE, 0 };
                    }
                    else if (target_type.kind == TypeKind::FLOAT || value_type.kind == TypeKind::FLOAT) {
                        operation = Type{ TypeKind::FLOAT, 0 };
                    }
                    const_cast<AssignmentExpr&>(node).operation_type = operation;
                    return target_type;
                }
                const auto integer_operand = [&](const Type& type) {
                    return is_numeric_type(type) && type.kind != TypeKind::FLOAT &&
                           type.kind != TypeKind::DOUBLE;
                };
                if (!integer_operand(target_type) || !integer_operand(value_type)) {
                    report_error("bitwise assignment requires integer operands", node.line, node.column);
                    return make_int_type();
                }
                const bool shift =
                    node.compound_op == BinaryOp::SHIFT_LEFT || node.compound_op == BinaryOp::SHIFT_RIGHT;
                const_cast<AssignmentExpr&>(node).operation_type =
                    shift ? target::promote_integer(target_type)
                          : target::common_integer_type(target_type, value_type);
                return target_type;
            }

            if (!is_assignable(target_type, value_type)) {
                report_error("cannot assign incompatible type", node.line, node.column);
            }

            return target_type;
        }

        case ExprKind::INT_LITERAL: {
            const auto& literal = static_cast<const IntLiteralExpr&>(expression);
            Type type = literal.literal_type;
            type.is_null_pointer_constant = literal.value == 0;
            return type;
        }

        case ExprKind::FLOAT_LITERAL:
            return Type{ static_cast<const FloatLiteralExpr&>(expression).is_float ? TypeKind::FLOAT
                                                                                   : TypeKind::DOUBLE,
                         0 };

        case ExprKind::CHAR_LITERAL:
            return Type{ TypeKind::CHAR };

        case ExprKind::STRING_LITERAL:
            return Type{ TypeKind::CHAR, 1 };

        case ExprKind::BOOL_LITERAL:
            return Type{ TypeKind::BOOL, 0 };

        case ExprKind::NULLPTR_LITERAL: {
            Type type{ TypeKind::VOID, 1 };
            type.is_null_pointer_constant = true;
            return type;
        }

        case ExprKind::COMPOUND_LITERAL: {
            const auto& node = static_cast<const CompoundLiteralExpr&>(expression);
            auto& mutable_node = const_cast<CompoundLiteralExpr&>(node);
            mutable_node.static_storage = !_has_current_function;
            if (_in_static_initializer && !_in_unevaluated_operand) {
                report_error("compound literal in a static local initializer is not supported", node.line, node.column);
            }
            Type object = node.object_type;
            const bool array = !object.array_extents.empty() && !object.array_pointer_depth;
            const uint32_t bytes = compute_type_size(object);
            if ((object.kind == TypeKind::VOID && !object.pointer_depth) || !bytes || bytes > INT32_MAX ||
                (object.kind == TypeKind::ENUM && !object.pointer_depth && !_enums.count(object.struct_name))) {
                report_error("compound literal requires a complete object type", node.line, node.column);
            }
            if (array && has_flexible_array(object)) {
                report_error("array element cannot contain a flexible array member", node.line, node.column);
            }
            Type element = object;
            uint32_t count = 0;
            if (array) {
                count = element.array_extents.front();
                oscc::frontend::remove_outer_array(element);
            }
            if (node.initializer) analyze_initializer(*node.initializer, element, count);
            if (array) return decay_array(object);
            return object;
        }

        case ExprKind::ALIGNOF_EXPR: {
            const auto& node = static_cast<const AlignofExpr&>(expression);
            const Type type = node.target_type;
            if ((type.kind == TypeKind::VOID && type.pointer_depth == 0) ||
                (is_aggregate_type(type) && !compute_type_size(type)) ||
                (type.kind == TypeKind::ENUM && type.pointer_depth == 0 && !_enums.count(type.struct_name))) {
                report_error("alignof requires a complete object type", node.line, node.column);
            }
            Type result{ TypeKind::LONG_LONG, 0 };
            result.is_unsigned = true;
            return result;
        }

        case ExprKind::SIZEOF_EXPR: {
            const auto& node = static_cast<const SizeofExpr&>(expression);

            if (node.target_expr) {
                const bool previous = _in_unevaluated_operand;
                _in_unevaluated_operand = true;
                const Type operand = analyze_expression(*node.target_expr);
                _in_unevaluated_operand = previous;
                if (node.target_expr->kind == ExprKind::IDENTIFIER) {
                    const auto& name = static_cast<const IdentifierExpr&>(*node.target_expr).name;
                    VariableSymbol variable{};
                    FunctionSymbol function{};
                    if (!lookup_variable_symbol(name, variable) && lookup_function(name, function))
                        report_error("sizeof cannot be applied to a function", node.line, node.column);
                }
                if (node.target_expr->is_array_object &&
                    !compute_type_size(node.target_expr->array_object_type))
                    report_error("sizeof requires a complete array type", node.line, node.column);
                if (node.target_expr->kind == ExprKind::MEMBER_ACCESS &&
                    static_cast<const MemberAccessExpr&>(*node.target_expr).is_flexible_array)
                    report_error("sizeof cannot be applied to a flexible array member", node.line, node.column);
                if (node.target_expr->kind == ExprKind::MEMBER_ACCESS &&
                    static_cast<const MemberAccessExpr&>(*node.target_expr).bit_width >= 0) {
                    report_error("sizeof cannot be applied to a bit-field", node.line, node.column);
                }
                if ((operand.kind == TypeKind::VOID && operand.pointer_depth == 0) ||
                    (is_aggregate_type(operand) && !compute_type_size(operand))) {
                    report_error("sizeof requires a complete object type", node.line, node.column);
                }
            }
            else if (node.target_type.kind == TypeKind::VOID && node.target_type.pointer_depth == 0) {
                report_error("sizeof requires a complete object type", node.line, node.column);
            }
            else if (node.target_type.kind == TypeKind::STRUCT && node.target_type.pointer_depth == 0) {
                StructSymbol symbol{};
                if (!lookup_struct(node.target_type.struct_name, symbol)) {
                    report_error(
                        "unknown struct '" + node.target_type.struct_name + "'", node.line, node.column
                    );
                }
            }
            else if (node.target_type.kind == TypeKind::ENUM && node.target_type.pointer_depth == 0) {
                EnumSymbol symbol{};
                if (!lookup_enum(node.target_type.struct_name, symbol)) {
                    report_error(
                        "unknown enum '" + node.target_type.struct_name + "'", node.line, node.column
                    );
                }
            }
            else if (node.target_type.kind == TypeKind::UNION && node.target_type.pointer_depth == 0) {
                UnionSymbol symbol{};
                if (!lookup_union(node.target_type.struct_name, symbol)) {
                    report_error(
                        "unknown union '" + node.target_type.struct_name + "'", node.line, node.column
                    );
                }
            }

            Type result{ TypeKind::LONG_LONG, 0 };
            result.is_unsigned = true;
            return result;
        }

        case ExprKind::IDENTIFIER: {
            const auto& node = static_cast<const IdentifierExpr&>(expression);

            Type variable_type{};
            if (lookup_variable(node.name, variable_type)) {
                VariableSymbol symbol{};
                if (lookup_variable_symbol(node.name, symbol) && symbol.is_array) {
                    auto& result = const_cast<Expression&>(expression);
                    result.is_array_object = true;
                    result.array_object_type = symbol.type;
                    prepend_array(result.array_object_type, symbol.array_size);
                }
                return variable_type;
            }

            FunctionSymbol function_symbol{};
            if (node.name == "__builtin_va_start") {
                report_error("cannot take the address of __builtin_va_start", node.line, node.column);
                return make_int_type();
            }
            if (lookup_function(node.name, function_symbol)) {
                Type function_pointer_type{ TypeKind::FUNCTION_POINTER, 0, "", false, false, false };
                function_pointer_type.fn_return_type = std::make_shared<Type>(function_symbol.return_type);
                function_pointer_type.fn_param_types = function_symbol.parameter_types;
                function_pointer_type.fn_is_variadic = function_symbol.is_variadic;
                return function_pointer_type;
            }

            report_error("variable '" + node.name + "' is not declared", node.line, node.column);
            return make_int_type();
        }

        case ExprKind::BINARY: {
            const auto& node = static_cast<const BinaryExpr&>(expression);

            Type left_type = make_int_type();
            Type right_type = make_int_type();

            if (node.left) {
                left_type = analyze_expression(*node.left);
            }

            if (node.right) {
                right_type = analyze_expression(*node.right);
            }

            if (node.op == BinaryOp::COMMA) {
                right_type.is_null_pointer_constant = false;
                right_type.is_const = false;
                right_type.is_volatile = false;
                return right_type;
            }

            const bool left_is_pointer = left_type.pointer_depth > 0;
            const bool right_is_pointer = right_type.pointer_depth > 0;

            // Arithmetic needs a complete object type with a known stride.
            const auto has_pointee_size = [&](Type type) {
                if (!type.pointer_depth) {
                    return false;
                }
                remove_pointer(type);
                return !(type.kind == TypeKind::VOID && type.pointer_depth == 0) &&
                       compute_type_size(type) != 0;
            };
            const bool bitwise = node.op == BinaryOp::BIT_AND || node.op == BinaryOp::BIT_OR ||
                                 node.op == BinaryOp::BIT_XOR || node.op == BinaryOp::SHIFT_LEFT ||
                                 node.op == BinaryOp::SHIFT_RIGHT;
            if (bitwise) {
                const auto integer_operand = [&](const Type& type) {
                    return is_numeric_type(type) && type.kind != TypeKind::FLOAT &&
                           type.kind != TypeKind::DOUBLE;
                };
                if (!integer_operand(left_type) || !integer_operand(right_type)) {
                    report_error("bitwise operator requires integer operands", node.line, node.column);
                    return make_int_type();
                }
                if (node.op == BinaryOp::SHIFT_LEFT || node.op == BinaryOp::SHIFT_RIGHT) {
                    return target::promote_integer(left_type);
                }
                return target::common_integer_type(left_type, right_type);
            }
            // Pointer arithmetic: pointer +/- integer
            if (node.op == BinaryOp::ADD || node.op == BinaryOp::SUB) {
                const bool left_index = is_numeric_type(left_type) && left_type.kind != TypeKind::FLOAT &&
                                        left_type.kind != TypeKind::DOUBLE;

                const bool right_index = is_numeric_type(right_type) && right_type.kind != TypeKind::FLOAT &&
                                         right_type.kind != TypeKind::DOUBLE;

                if (left_is_pointer && right_is_pointer && node.op == BinaryOp::SUB &&
                    is_same_type(left_type, right_type) && same_deeper_const(left_type, right_type) &&
                    same_deeper_volatile(left_type, right_type) && has_pointee_size(left_type) &&
                    has_pointee_size(right_type)) {
                    return Type{ TypeKind::LONG_LONG, 0 };
                }
                if (left_is_pointer && right_index && has_pointee_size(left_type)) {
                    return left_type;
                }

                if (left_index && right_is_pointer && node.op == BinaryOp::ADD &&
                    has_pointee_size(right_type)) {
                    return right_type;
                }
            }

            if (node.op == BinaryOp::EQ || node.op == BinaryOp::NEQ) {
                const bool left_fn =
                    left_type.kind == TypeKind::FUNCTION_POINTER && left_type.pointer_depth == 0;
                const bool right_fn =
                    right_type.kind == TypeKind::FUNCTION_POINTER && right_type.pointer_depth == 0;
                const bool left_null = left_type.is_null_pointer_constant;
                const bool right_null = right_type.is_null_pointer_constant;
                if (((left_fn || left_is_pointer) && right_null) ||
                    ((right_fn || right_is_pointer) && left_null) ||
                    (left_fn && right_fn && is_same_type(left_type, right_type))) {
                    return Type{ TypeKind::INT, 0 };
                }
            }

            // Pointer comparisons use the full guest address.
            if ((node.op == BinaryOp::EQ || node.op == BinaryOp::NEQ || node.op == BinaryOp::LT ||
                 node.op == BinaryOp::GT || node.op == BinaryOp::LTE || node.op == BinaryOp::GTE) &&
                left_is_pointer && right_is_pointer) {
                const bool equality = node.op == BinaryOp::EQ || node.op == BinaryOp::NEQ;
                const bool void_object_pointer =
                    equality && ((left_type.pointer_depth == 1 && left_type.kind == TypeKind::VOID) ||
                                 (right_type.pointer_depth == 1 && right_type.kind == TypeKind::VOID));
                const bool same_pointee = is_same_type(left_type, right_type) &&
                    same_deeper_const(left_type, right_type) && same_deeper_volatile(left_type, right_type);
                if (!same_pointee && !void_object_pointer) {
                    report_error("comparison of incompatible pointers", node.line, node.column);
                }
                return Type{ TypeKind::INT, 0 };
            }

            if ((node.op == BinaryOp::AND || node.op == BinaryOp::OR) && is_condition_type(left_type) &&
                is_condition_type(right_type)) {
                return Type{ TypeKind::INT, 0 };
            }

            const bool left_is_numeric = is_numeric_type(left_type);
            const bool right_is_numeric = is_numeric_type(right_type);

            if (!left_is_numeric || !right_is_numeric) {
                const bool both_same_enum =
                    left_type.kind == TypeKind::ENUM && right_type.kind == TypeKind::ENUM &&
                    left_type.struct_name == right_type.struct_name && left_type.pointer_depth == 0 &&
                    right_type.pointer_depth == 0 && (node.op == BinaryOp::EQ || node.op == BinaryOp::NEQ);

                if (!both_same_enum) {
                    report_error("binary operator requires numeric operands", node.line, node.column);
                    return make_int_type();
                }

                return Type{ TypeKind::INT, 0 };
            }

            const bool use_double = left_type.kind == TypeKind::DOUBLE || right_type.kind == TypeKind::DOUBLE;
            const bool use_float = use_double ||
                                   (left_type.pointer_depth == 0 && left_type.kind == TypeKind::FLOAT) ||
                                   (right_type.pointer_depth == 0 && right_type.kind == TypeKind::FLOAT);

            if (use_float && node.op == BinaryOp::MOD) {
                report_error("modulo operator requires integer operands", node.line, node.column);
                return make_int_type();
            }

            switch (node.op) {
            case BinaryOp::ADD:
            case BinaryOp::SUB:
            case BinaryOp::MUL:
            case BinaryOp::DIV:
                if (use_float) {
                    return Type{ use_double ? TypeKind::DOUBLE : TypeKind::FLOAT, 0 };
                }
                return target::common_integer_type(left_type, right_type);

            case BinaryOp::MOD:
                return target::common_integer_type(left_type, right_type);
            case BinaryOp::EQ:
            case BinaryOp::NEQ:
            case BinaryOp::LT:
            case BinaryOp::GT:
            case BinaryOp::LTE:
            case BinaryOp::GTE:
            case BinaryOp::AND:
            case BinaryOp::OR:
                return Type{ TypeKind::INT, 0 };

            default:
                return make_int_type();
            }
        }

        case ExprKind::UNARY: {
            const auto& node = static_cast<const UnaryExpr&>(expression);

            Type operand_type = make_int_type();

            if (node.operand) {
                operand_type = analyze_expression(*node.operand);
            }

            switch (node.op) {
            case UnaryOp::POSITIVE:
                if (!is_numeric_type(operand_type)) {
                    report_error("unary plus requires numeric operand", node.line, node.column);
                    return make_int_type();
                }
                return operand_type.kind == TypeKind::FLOAT || operand_type.kind == TypeKind::DOUBLE
                           ? operand_type
                           : target::promote_integer(operand_type);
            case UnaryOp::BIT_NOT:
                if (!is_numeric_type(operand_type) || operand_type.kind == TypeKind::FLOAT ||
                    operand_type.kind == TypeKind::DOUBLE) {
                    report_error("bitwise complement requires integer operand", node.line, node.column);
                    return make_int_type();
                }
                operand_type = target::promote_integer(operand_type);
                operand_type.is_null_pointer_constant = false;
                return operand_type;
            case UnaryOp::NEGATE:
            case UnaryOp::NOT:
                if (!(node.op == UnaryOp::NOT ? is_condition_type(operand_type)
                                              : is_numeric_type(operand_type))) {
                    report_error("unary operator requires numeric operand", node.line, node.column);
                    return make_int_type();
                }

                if (node.op == UnaryOp::NEGATE && operand_type.pointer_depth == 0 &&
                    (operand_type.kind == TypeKind::FLOAT || operand_type.kind == TypeKind::DOUBLE ||
                     operand_type.kind == TypeKind::LONG_LONG)) {
                    return operand_type;
                }

                return node.op == UnaryOp::NEGATE ? target::promote_integer(operand_type)
                                                  : Type{ TypeKind::INT, 0 };

            case UnaryOp::ADDRESS_OF:
                if (!node.operand) {
                    return make_int_type();
                }

                if (node.operand->kind == ExprKind::MEMBER_ACCESS &&
                    static_cast<const MemberAccessExpr&>(*node.operand).bit_width >= 0) {
                    report_error("cannot take the address of a bit-field", node.line, node.column);
                    return make_int_type();
                }
                if (node.operand->kind != ExprKind::IDENTIFIER &&
                    node.operand->kind != ExprKind::MEMBER_ACCESS && node.operand->kind != ExprKind::INDEX &&
                    node.operand->kind != ExprKind::COMPOUND_LITERAL &&
                    !(node.operand->kind == ExprKind::UNARY &&
                      static_cast<const UnaryExpr&>(*node.operand).op == UnaryOp::DEREFERENCE)) {
                    report_error(
                        "address-of operator requires an assignable operand", node.line, node.column
                    );
                    return make_int_type();
                }

                if (node.operand->kind != ExprKind::IDENTIFIER && !is_object_lvalue(*node.operand)) {
                    report_error("address-of operator requires an lvalue", node.line, node.column);
                    return make_int_type();
                }
                if (node.operand->is_array_object) {
                    operand_type = node.operand->array_object_type;
                    add_pointer(operand_type);
                    ++operand_type.array_pointer_depth;
                    return operand_type;
                }
                if (node.operand->kind == ExprKind::IDENTIFIER) {
                    const auto& id = static_cast<const IdentifierExpr&>(*node.operand);
                    VariableSymbol variable{};
                    if (!lookup_variable_symbol(id.name, variable)) {
                        FunctionSymbol function{};
                        if (lookup_function(id.name, function)) {
                            return operand_type;
                        }
                        report_error("address-of operator requires an object or function", node.line, node.column);
                        return make_int_type();
                    }
                    if (variable.is_enum_constant) {
                        report_error("cannot take the address of an enum constant", node.line, node.column);
                        return make_int_type();
                    }
                }
                {
                    const bool points_to_array_layer = operand_type.array_pointer_depth != 0;
                    add_pointer(operand_type);
                    if (points_to_array_layer) ++operand_type.array_pointer_depth;
                }
                return operand_type;

            case UnaryOp::DEREFERENCE:
                if (operand_type.pointer_depth == 0) {
                    report_error("dereference operator requires pointer operand", node.line, node.column);
                    return make_int_type();
                }

                remove_pointer(operand_type);
                if (!operand_type.array_extents.empty() && operand_type.array_pointer_depth == 0) {
                    return decay_array(operand_type);
                }
                if (operand_type.kind == TypeKind::VOID && operand_type.pointer_depth == 0) {
                    report_error("cannot dereference void pointer", node.line, node.column);
                    return make_int_type();
                }
                return operand_type;

            default:
                return make_int_type();
            }
        }

        case ExprKind::INDEX: {
            const auto& node = static_cast<const IndexExpr&>(expression);

            if (!node.base || !node.index) {
                return make_int_type();
            }

            Type base_type = analyze_expression(*node.base);
            Type index_type = analyze_expression(*node.index);

            if (!is_integer_like(index_type) &&
                !(index_type.kind == TypeKind::ENUM && index_type.pointer_depth == 0 &&
                  !is_enum_class(index_type.struct_name))) {
                report_error("array index must be numeric", node.line, node.column);
                return make_int_type();
            }

            if (base_type.pointer_depth == 0) {
                report_error("index operator requires array or pointer base", node.line, node.column);
                return make_int_type();
            }

            remove_pointer(base_type);
            if (!base_type.array_extents.empty() && base_type.array_pointer_depth == 0) {
                return decay_array(base_type);
            }
            if ((base_type.kind == TypeKind::VOID && base_type.pointer_depth == 0) ||
                !compute_type_size(base_type)) {
                report_error("index requires a complete object type", node.line, node.column);
                return make_int_type();
            }
            return base_type;
        }

        case ExprKind::MEMBER_ACCESS: {
            const auto& node = static_cast<const MemberAccessExpr&>(expression);

            if (!node.object) {
                return make_int_type();
            }

            Type object_type = analyze_expression(*node.object);
            if (!is_aggregate_type(object_type)) {
                report_error("member access requires struct or union type", node.line, node.column);
                return make_int_type();
            }

            std::vector<oscc::frontend::StructField> fields;
            std::vector<uint32_t> bit_offsets;

            if (object_type.kind == TypeKind::STRUCT) {
                StructSymbol symbol{};
                if (!lookup_struct(object_type.struct_name, symbol)) {
                    report_error("unknown struct '" + object_type.struct_name + "'", node.line, node.column);
                    return make_int_type();
                }

                fields = symbol.fields;
                bit_offsets = symbol.bit_offsets;
            }
            else {
                UnionSymbol symbol{};
                if (!lookup_union(object_type.struct_name, symbol)) {
                    report_error("unknown union '" + object_type.struct_name + "'", node.line, node.column);
                    return make_int_type();
                }

                fields = symbol.fields;
                bit_offsets = symbol.bit_offsets;
            }

            for (size_t i = 0; i < fields.size(); ++i) {
                const auto& field = fields[i];
                if (field.name == node.member && !field.name.empty()) {
                    if (field.bit_width >= 0 && i < bit_offsets.size()) {
                        auto& result = const_cast<MemberAccessExpr&>(node);
                        result.bit_width = field.bit_width;
                        result.bit_offset = bit_offsets[i];
                    }
                    if (!field.array_size && !field.is_flexible_array) {
                        Type result = field.type;
                        result.is_const = result.is_const || object_type.is_const;
                        result.is_volatile = result.is_volatile || object_type.is_volatile;
                        result.bit_field_width = field.bit_width;
                        return result;
                    }
                    const_cast<MemberAccessExpr&>(node).array_size = field.array_size;
                    const_cast<MemberAccessExpr&>(node).is_flexible_array = field.is_flexible_array;
                    auto& marked = const_cast<Expression&>(expression);
                    marked.is_array_object = true;
                    marked.array_object_type = field.type;
                    marked.array_object_type.is_const = field.type.is_const || object_type.is_const;
                    marked.array_object_type.is_volatile = field.type.is_volatile || object_type.is_volatile;
                    prepend_array(marked.array_object_type, field.array_size);
                    Type result = field.type;
                    result.is_const = result.is_const || object_type.is_const;
                    result.is_volatile = result.is_volatile || object_type.is_volatile;
                    add_pointer(result);
                    if (!result.array_extents.empty()) {
                        ++result.array_pointer_depth;
                    }
                    return result;
                }
            }

            report_error(
                "struct '" + object_type.struct_name + "' has no member '" + node.member + "'",
                node.line,
                node.column
            );
            return make_int_type();
        }

        case ExprKind::UPDATE: {
            const auto& node = static_cast<const UpdateExpr&>(expression);

            if (!node.target) {
                return make_int_type();
            }

            Type target_type = analyze_expression(*node.target);

            if (!is_object_lvalue(*node.target) || node.target->is_array_object || target_type.is_const) {
                report_error("update operator requires a modifiable lvalue", node.line, node.column);
                return make_int_type();
            }
            if (node.target->kind == ExprKind::MEMBER_ACCESS &&
                static_cast<const MemberAccessExpr&>(*node.target).bit_width > 0) {
                if (target_type.is_const) {
                    report_error("cannot modify const bit-field", node.line, node.column);
                }
                if (!is_numeric_type(target_type)) {
                    report_error("update operator requires numeric bit-field", node.line, node.column);
                }
                return target_type;
            }
            if (node.target->kind == ExprKind::IDENTIFIER) {
                const auto& id = static_cast<const IdentifierExpr&>(*node.target);

                VariableSymbol sym{};
                if (lookup_variable_symbol(id.name, sym) && sym.is_array) {
                    report_error("array name is not modifiable", node.line, node.column);
                    return make_int_type();
                }
                if (lookup_variable_symbol(id.name, sym) && sym.type.is_const) {
                    report_error("cannot modify const variable '" + id.name + "'", node.line, node.column);
                    return make_int_type();
                }
            }

            Type pointee = target_type;
            if (pointee.pointer_depth) {
                remove_pointer(pointee);
            }
            if (!is_numeric_type(target_type) &&
                !(target_type.pointer_depth > 0 &&
                  !(pointee.kind == TypeKind::VOID && pointee.pointer_depth == 0) &&
                  compute_type_size(pointee))) {
                report_error(
                    "update operator requires numeric or object pointer operand", node.line, node.column
                );
                return make_int_type();
            }

            return target_type;
        }

        case ExprKind::CALL: {
            const auto& node = static_cast<const CallExpr&>(expression);

            if (!node.callee_expr && node.callee == "__builtin_va_start") {
                FunctionSymbol builtin{};
                VariableSymbol shadow{};
                if (lookup_variable_symbol(node.callee, shadow)) {
                    report_error("__builtin_va_start cannot be shadowed", node.line, node.column);
                }
                if (!lookup_function(node.callee, builtin)) {
                    report_error("__builtin_va_start must be declared", node.line, node.column);
                }
                if (!_current_function || !_current_function->is_variadic ||
                    _current_function->parameters.empty()) {
                    report_error("__builtin_va_start requires a variadic function", node.line, node.column);
                }
                if (node.arguments.size() != 2 || !node.arguments[0] || !node.arguments[1]) {
                    report_error("__builtin_va_start requires two arguments", node.line, node.column);
                    return Type{ TypeKind::VOID, 0 };
                }
                const Expression& destination = *node.arguments[0];
                const Type destination_type = analyze_expression(destination);
                const bool lvalue = destination.kind == ExprKind::IDENTIFIER ||
                    destination.kind == ExprKind::MEMBER_ACCESS || destination.kind == ExprKind::INDEX ||
                    (destination.kind == ExprKind::UNARY &&
                     static_cast<const UnaryExpr&>(destination).op == UnaryOp::DEREFERENCE);
                bool through_const = false;
                if (destination.kind == ExprKind::UNARY) {
                    const auto& unary = static_cast<const UnaryExpr&>(destination);
                    through_const = unary.operand && unary.operand->resolved_type.is_pointee_const;
                }
                else if (destination.kind == ExprKind::INDEX) {
                    const auto& index = static_cast<const IndexExpr&>(destination);
                    through_const = index.base && index.base->resolved_type.is_pointee_const;
                }
                if (!lvalue || through_const || destination.is_array_object || destination_type.is_const ||
                    destination_type.kind != TypeKind::CHAR || destination_type.pointer_depth != 1 ||
                    destination_type.is_pointee_const || destination_type.is_pointee_volatile) {
                    report_error("__builtin_va_start requires a modifiable char pointer", node.line, node.column);
                }
                if (_current_function && _current_function->is_variadic &&
                    !_current_function->parameters.empty() &&
                    (node.arguments[1]->kind != ExprKind::IDENTIFIER ||
                     static_cast<const IdentifierExpr&>(*node.arguments[1]).name !=
                         _current_function->parameters.back().name)) {
                    report_error("__builtin_va_start requires the last named parameter", node.line, node.column);
                }
                else if (_current_function && _current_function->is_variadic &&
                         !_current_function->parameters.empty()) {
                    const std::string& name = _current_function->parameters.back().name;
                    for (size_t i = _scopes.size(); i > 1; --i) {
                        if (_scopes[i - 1].find(name) != _scopes[i - 1].end()) {
                            report_error("last named parameter is shadowed", node.line, node.column);
                            break;
                        }
                    }
                }
                return Type{ TypeKind::VOID, 0 };
            }

            if (!node.callee_expr && node.callee == "__syscall") {
                if (node.arguments.empty()) {
                    report_error("__syscall requires at least one argument", node.line, node.column);
                    return make_int_type();
                }

                for (const auto& argument : node.arguments) {
                    if (argument) {
                        analyze_expression(*argument);
                    }
                }

                return make_int_type();
            }

            if (node.callee_expr) {
                Type callee_type = analyze_expression(*node.callee_expr);

                if (callee_type.kind != TypeKind::FUNCTION_POINTER || callee_type.pointer_depth != 0 ||
                    !callee_type.fn_return_type) {
                    for (const auto& argument : node.arguments) {
                        if (argument) {
                            analyze_expression(*argument);
                        }
                    }

                    report_error("called expression is not a function pointer", node.line, node.column);
                    return make_int_type();
                }

                if (is_aggregate_type(*callee_type.fn_return_type) &&
                    !compute_type_size(*callee_type.fn_return_type)) {
                    report_error(
                        "aggregate function return has incomplete or invalid type", node.line, node.column
                    );
                }
                for (const auto& p : callee_type.fn_param_types) {
                    if (is_aggregate_type(p) && !compute_type_size(p)) {
                        report_error(
                            "aggregate function parameter has incomplete or invalid type",
                            node.line,
                            node.column
                        );
                    }
                }

                if (node.arguments.size() < callee_type.fn_param_types.size() ||
                    (!callee_type.fn_is_variadic && node.arguments.size() != callee_type.fn_param_types.size())) {
                    report_error(
                        "function pointer called with incorrect number of arguments", node.line, node.column
                    );
                }

                const size_t count = (node.arguments.size() < callee_type.fn_param_types.size())
                                         ? node.arguments.size()
                                         : callee_type.fn_param_types.size();

                for (size_t i = 0; i < count; ++i) {
                    if (!node.arguments[i]) {
                        continue;
                    }

                    Type argument_type = analyze_expression(*node.arguments[i]);
                    Type parameter_type = callee_type.fn_param_types[i];

                    if (!is_assignable(parameter_type, argument_type)) {
                        report_error(
                            "argument type does not match parameter type in function pointer call",
                            node.line,
                            node.column
                        );
                    }
                }

                for (size_t i = count; i < node.arguments.size(); ++i) {
                    if (node.arguments[i]) {
                        const Type extra = analyze_expression(*node.arguments[i]);
                        if (is_void_type(extra) || (is_aggregate_type(extra) && !compute_type_size(extra))) {
                            report_error("invalid variadic argument type", node.line, node.column);
                        }
                    }
                }

                return *callee_type.fn_return_type;
            }

            FunctionSymbol function_symbol{};
            VariableSymbol shadowing_variable{};
            if (lookup_variable_symbol(node.callee, shadowing_variable) ||
                !lookup_function(node.callee, function_symbol)) {
                // A variable shadows a function of the same name, and may be
                // a callable function pointer itself.
                Type callee_var_type{};
                if (lookup_variable(node.callee, callee_var_type) &&
                    callee_var_type.kind == TypeKind::FUNCTION_POINTER &&
                    callee_var_type.pointer_depth == 0 && callee_var_type.fn_return_type) {

                    if (is_aggregate_type(*callee_var_type.fn_return_type) &&
                        !compute_type_size(*callee_var_type.fn_return_type)) {
                        report_error(
                            "aggregate function return has incomplete or invalid type", node.line, node.column
                        );
                    }
                    for (const auto& p : callee_var_type.fn_param_types) {
                        if (is_aggregate_type(p) && !compute_type_size(p)) {
                            report_error(
                                "aggregate function parameter has incomplete or invalid type",
                                node.line,
                                node.column
                            );
                        }
                    }

                    if (node.arguments.size() < callee_var_type.fn_param_types.size() ||
                    (!callee_var_type.fn_is_variadic && node.arguments.size() != callee_var_type.fn_param_types.size())) {
                        report_error(
                            "function pointer '" + node.callee +
                                "' called with incorrect number of arguments",
                            node.line,
                            node.column
                        );
                    }

                    const size_t count = (node.arguments.size() < callee_var_type.fn_param_types.size())
                                             ? node.arguments.size()
                                             : callee_var_type.fn_param_types.size();

                    for (size_t i = 0; i < count; ++i) {
                        if (!node.arguments[i]) {
                            continue;
                        }

                        Type argument_type = analyze_expression(*node.arguments[i]);
                        Type parameter_type = callee_var_type.fn_param_types[i];

                        if (!is_assignable(parameter_type, argument_type)) {
                            report_error(
                                "argument type does not match parameter type in function pointer call to '" +
                                    node.callee + "'",
                                node.line,
                                node.column
                            );
                        }
                    }

                    for (size_t i = count; i < node.arguments.size(); ++i) {
                        if (node.arguments[i]) {
                            const Type extra = analyze_expression(*node.arguments[i]);
                            if (is_void_type(extra) || (is_aggregate_type(extra) && !compute_type_size(extra))) {
                                report_error("invalid variadic argument type", node.line, node.column);
                            }
                        }
                    }

                    return *callee_var_type.fn_return_type;
                }

                report_error("function '" + node.callee + "' is not declared", node.line, node.column);
                return make_int_type();
            }

            if (node.arguments.size() < function_symbol.parameter_types.size() ||
                (!function_symbol.is_variadic && node.arguments.size() != function_symbol.parameter_types.size())) {
                report_error(
                    "function '" + node.callee + "' called with incorrect number of arguments",
                    node.line,
                    node.column
                );
            }

            const size_t count = (node.arguments.size() < function_symbol.parameter_types.size())
                                     ? node.arguments.size()
                                     : function_symbol.parameter_types.size();

            for (size_t i = 0; i < count; ++i) {
                if (!node.arguments[i]) {
                    continue;
                }

                Type argument_type = analyze_expression(*node.arguments[i]);
                Type parameter_type = function_symbol.parameter_types[i];

                if (!is_assignable(parameter_type, argument_type)) {
                    report_error(
                        "argument type does not match parameter type in call to '" + node.callee + "'",
                        node.line,
                        node.column
                    );
                }
            }

            for (size_t i = count; i < node.arguments.size(); ++i) {
                if (node.arguments[i]) {
                    const Type extra = analyze_expression(*node.arguments[i]);
                    if (is_void_type(extra) || (is_aggregate_type(extra) && !compute_type_size(extra))) {
                        report_error("invalid variadic argument type", node.line, node.column);
                    }
                }
            }

            return function_symbol.return_type;
        }

        case ExprKind::SCOPE_ACCESS: {
            const auto& node = static_cast<const oscc::frontend::ScopeAccessExpr&>(expression);

            EnumSymbol enum_symbol{};
            if (!lookup_enum(node.scope_name, enum_symbol)) {
                report_error("unknown enum '" + node.scope_name + "'", node.line, node.column);
                return make_int_type();
            }

            auto found = enum_symbol.values.find(node.member_name);
            if (found == enum_symbol.values.end()) {
                report_error(
                    "enum class '" + node.scope_name + "' has no member '" + node.member_name + "'",
                    node.line,
                    node.column
                );
                return make_int_type();
            }

            return oscc::frontend::Type{ oscc::frontend::TypeKind::ENUM, 0, node.scope_name };
        }

        case ExprKind::CAST: {
            const auto& node = static_cast<const oscc::frontend::CastExpr&>(expression);

            if (!node.operand) {
                return make_int_type();
            }

            Type source_type = analyze_expression(*node.operand);
            Type target = node.target_type;
            if (target.kind == TypeKind::VOID && target.pointer_depth == 0) {
                return target;
            }

            const bool target_pointer = target.pointer_depth > 0 || target.kind == TypeKind::FUNCTION_POINTER;
            const bool source_pointer =
                source_type.pointer_depth > 0 || source_type.kind == TypeKind::FUNCTION_POINTER;
            if (target_pointer || source_pointer) {
                const auto integral = [&](const Type& type) {
                    return is_integer_like(type) || (type.pointer_depth == 0 && type.kind == TypeKind::ENUM);
                };
                if ((!target_pointer && !integral(target)) || (!source_pointer && !integral(source_type))) {
                    report_error(
                        "pointer casts require an integer or pointer operand", node.line, node.column
                    );
                    return make_int_type();
                }
                if (target.kind == TypeKind::VOID && target.pointer_depth == 1 &&
                    !target.is_pointee_const && !target.is_pointee_volatile &&
                    source_type.is_null_pointer_constant) {
                    target.is_null_pointer_constant = true;
                }
                return target;
            }

            const bool source_numeric =
                is_numeric_type(source_type) || source_type.kind == oscc::frontend::TypeKind::ENUM;

            const bool target_numeric = is_integer_like(target) ||
                                        target.kind == oscc::frontend::TypeKind::FLOAT ||
                                        target.kind == oscc::frontend::TypeKind::DOUBLE ||
                                        target.kind == oscc::frontend::TypeKind::ENUM;

            if (!source_numeric || !target_numeric) {
                report_error("invalid type cast", node.line, node.column);
                return make_int_type();
            }

            return target;
        }

        case ExprKind::TERNARY: {
            const auto& node = static_cast<const oscc::frontend::TernaryExpr&>(expression);

            if (node.condition) {
                Type cond_type = analyze_expression(*node.condition);

                if (!is_condition_type(cond_type)) {
                    report_error("ternary condition must have a non-void type", node.line, node.column);
                }
            }

            Type then_type = make_int_type();
            Type else_type = make_int_type();

            if (node.then_expr) {
                then_type = analyze_expression(*node.then_expr);
            }

            if (node.else_expr) {
                else_type = analyze_expression(*node.else_expr);
            }

            const bool then_null = then_type.is_null_pointer_constant;
            const bool else_null = else_type.is_null_pointer_constant;
            const bool then_pointer =
                then_type.pointer_depth > 0 || then_type.kind == TypeKind::FUNCTION_POINTER;
            const bool else_pointer =
                else_type.pointer_depth > 0 || else_type.kind == TypeKind::FUNCTION_POINTER;
            if (then_pointer || else_pointer) {
                if (then_null && else_pointer) {
                    return else_type;
                }
                if (else_null && then_pointer) {
                    return then_type;
                }
                if (then_pointer && else_pointer && is_same_type(then_type, else_type) &&
                    same_deeper_const(then_type, else_type) && same_deeper_volatile(then_type, else_type)) {
                    then_type.is_pointee_const = then_type.is_pointee_const || else_type.is_pointee_const;
                    then_type.is_pointee_volatile = then_type.is_pointee_volatile || else_type.is_pointee_volatile;
                    then_type.is_const = false;
                    return then_type;
                }
                if (then_type.pointer_depth > 0 && else_type.pointer_depth > 0 &&
                    ((then_type.pointer_depth == 1 && then_type.kind == TypeKind::VOID) ||
                     (else_type.pointer_depth == 1 && else_type.kind == TypeKind::VOID))) {
                    Type result = then_type.kind == TypeKind::VOID ? then_type : else_type;
                    result.is_pointee_const = then_type.is_pointee_const || else_type.is_pointee_const;
                    result.is_pointee_volatile = then_type.is_pointee_volatile || else_type.is_pointee_volatile;
                    result.is_const = false;
                    return result;
                }
                report_error("conditional pointer branches have incompatible types", node.line, node.column);
                return make_int_type();
            }

            if ((is_aggregate_type(then_type) || is_aggregate_type(else_type)) &&
                !is_same_type(then_type, else_type)) {
                report_error(
                    "conditional aggregate branches have incompatible types", node.line, node.column
                );
            }

            if (then_type.pointer_depth == 0 && else_type.pointer_depth == 0 && is_numeric_type(then_type) &&
                is_numeric_type(else_type) &&
                (then_type.kind == TypeKind::FLOAT || then_type.kind == TypeKind::DOUBLE ||
                 else_type.kind == TypeKind::FLOAT || else_type.kind == TypeKind::DOUBLE)) {
                return Type{ (then_type.kind == TypeKind::DOUBLE || else_type.kind == TypeKind::DOUBLE)
                                 ? TypeKind::DOUBLE
                                 : TypeKind::FLOAT,
                             0 };
            }

            if (then_type.pointer_depth == 0 && else_type.pointer_depth == 0 && is_numeric_type(then_type) &&
                is_numeric_type(else_type)) {
                return target::common_integer_type(then_type, else_type);
            }
            if (!is_same_type(then_type, else_type)) {
                report_error("conditional branches have incompatible types", node.line, node.column);
            }
            return then_type;
        }

        default:
            return make_int_type();
        }
    }

} // namespace oscc::semantic