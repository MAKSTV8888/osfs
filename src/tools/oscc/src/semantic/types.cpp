#include <oscc/semantic/semantic_analyzer.h>
#include <oscc/target_model/data_model.h>

namespace oscc::semantic {

    uint32_t SemanticAnalyzer::compute_type_size(oscc::frontend::Type type) const {
        if (!type.array_extents.empty() && type.array_pointer_depth == 0) {
            const uint32_t count = type.array_extents.front();
            oscc::frontend::remove_outer_array(type);
            const uint64_t bytes = uint64_t{count} * compute_type_size(type);
            return bytes <= UINT32_MAX ? static_cast<uint32_t>(bytes) : 0;
        }
        uint32_t scalar_size = 0;
        if (target::current_scalar_size(type, scalar_size)) {
            return scalar_size;
        }

        switch (type.kind) {
        case oscc::frontend::TypeKind::STRUCT: {
            StructSymbol symbol{};
            if (lookup_struct(type.struct_name, symbol)) {
                return symbol.total_size;
            }
            return 0;
        }

        case oscc::frontend::TypeKind::UNION: {
            UnionSymbol symbol{};
            if (lookup_union(type.struct_name, symbol)) {
                return symbol.total_size;
            }
            return 0;
        }

        default:
            return 4;
        }
    }

    bool SemanticAnalyzer::has_flexible_array(oscc::frontend::Type type) const {
        if (type.pointer_depth || type.kind != oscc::frontend::TypeKind::STRUCT) return false;
        StructSymbol symbol{};
        if (!lookup_struct(type.struct_name, symbol)) return false;
        for (const auto& field : symbol.fields) if (field.is_flexible_array) return true;
        return false;
    }

    bool SemanticAnalyzer::is_same_type(oscc::frontend::Type left, oscc::frontend::Type right) const {
        if (left.array_extents != right.array_extents || left.array_pointer_depth != right.array_pointer_depth ||
            !oscc::frontend::same_array_pointer_gaps(left, right)) {
            return false;
        }
        if (left.kind == oscc::frontend::TypeKind::FUNCTION_POINTER ||
            right.kind == oscc::frontend::TypeKind::FUNCTION_POINTER) {
            if (left.kind != oscc::frontend::TypeKind::FUNCTION_POINTER ||
                right.kind != oscc::frontend::TypeKind::FUNCTION_POINTER ||
                left.pointer_depth != right.pointer_depth) {
                return false;
            }

            if (!left.fn_return_type || !right.fn_return_type) {
                return false;
            }

            if (!is_same_type(*left.fn_return_type, *right.fn_return_type) ||
                left.fn_return_type->is_pointee_const != right.fn_return_type->is_pointee_const ||
                left.fn_return_type->is_pointee_volatile != right.fn_return_type->is_pointee_volatile ||
                !oscc::frontend::same_deeper_volatile(*left.fn_return_type, *right.fn_return_type) ||
                !oscc::frontend::same_deeper_const(*left.fn_return_type, *right.fn_return_type)) {
                return false;
            }

            if (left.fn_is_variadic != right.fn_is_variadic ||
                left.fn_param_types.size() != right.fn_param_types.size()) {
                return false;
            }

            for (size_t i = 0; i < left.fn_param_types.size(); ++i) {
                if (!is_same_type(left.fn_param_types[i], right.fn_param_types[i]) ||
                    left.fn_param_types[i].is_pointee_const != right.fn_param_types[i].is_pointee_const ||
                    left.fn_param_types[i].is_pointee_volatile != right.fn_param_types[i].is_pointee_volatile ||
                    !oscc::frontend::same_deeper_volatile(left.fn_param_types[i], right.fn_param_types[i]) ||
                    !oscc::frontend::same_deeper_const(left.fn_param_types[i], right.fn_param_types[i])) {
                    return false;
                }
            }

            return true;
        }

        if (left.kind != right.kind || left.pointer_depth != right.pointer_depth || left.is_unsigned != right.is_unsigned) {
            return false;
        }

        if (left.kind == oscc::frontend::TypeKind::STRUCT ||
            left.kind == oscc::frontend::TypeKind::ENUM ||
            left.kind == oscc::frontend::TypeKind::UNION) {
            return left.struct_name == right.struct_name;
        }

        return true;
    }

    bool SemanticAnalyzer::is_object_lvalue(const oscc::frontend::Expression& expression) const {
        using namespace oscc::frontend;
        switch (expression.kind) {
        case ExprKind::IDENTIFIER: {
            VariableSymbol symbol{};
            return lookup_variable_symbol(static_cast<const IdentifierExpr&>(expression).name, symbol) &&
                !symbol.is_enum_constant;
        }
        case ExprKind::INDEX:
        case ExprKind::COMPOUND_LITERAL:
            return true;
        case ExprKind::ASSIGNMENT: {
            // C+ preserves the destination of aggregate assignment as an
            // addressable result for existing member-access expressions.
            const auto& assignment = static_cast<const AssignmentExpr&>(expression);
            return is_aggregate_type(expression.resolved_type) && assignment.target &&
                is_object_lvalue(*assignment.target);
        }
        case ExprKind::MEMBER_ACCESS: {
            const auto& member = static_cast<const MemberAccessExpr&>(expression);
            return member.object && is_object_lvalue(*member.object);
        }
        case ExprKind::UNARY:
            return static_cast<const UnaryExpr&>(expression).op == UnaryOp::DEREFERENCE;
        default:
            return false;
        }
    }

    bool SemanticAnalyzer::is_assignable(oscc::frontend::Type target, oscc::frontend::Type value) const {
        const bool target_is_pointer = target.pointer_depth > 0 ||
            target.kind == oscc::frontend::TypeKind::FUNCTION_POINTER;
        if (target_is_pointer && value.is_null_pointer_constant) {
            return true;
        }
        if (target.pointer_depth > 0 && value.pointer_depth > 0 &&
            value.is_pointee_const && !target.is_pointee_const) {
            return false;
        }
        if (target.pointer_depth > 0 && value.pointer_depth > 0 &&
            value.is_pointee_volatile && !target.is_pointee_volatile) {
            return false;
        }
        if (target.pointer_depth > 1 && target.pointer_depth == value.pointer_depth &&
            (!oscc::frontend::same_deeper_const(target, value) ||
             !oscc::frontend::same_deeper_volatile(target, value))) {
            return false;
        }
        if (is_same_type(target, value)) {
            return true;
        }

        if (target.pointer_depth == 0 && target.kind == oscc::frontend::TypeKind::BOOL &&
            (value.pointer_depth > 0 || value.kind == oscc::frontend::TypeKind::FUNCTION_POINTER)) {
            return true;
        }
        const bool target_function = target.kind == oscc::frontend::TypeKind::FUNCTION_POINTER &&
            target.pointer_depth == 0;
        const bool value_function = value.kind == oscc::frontend::TypeKind::FUNCTION_POINTER &&
            value.pointer_depth == 0;
        if (target_function || value_function) {
            return false;
        }

        // Plain enum is assignable to/from int
        if (target.pointer_depth == 0 && value.pointer_depth == 0) {
            const bool target_plain_enum =
                target.kind == oscc::frontend::TypeKind::ENUM &&
                !is_enum_class(target.struct_name);

            const bool value_plain_enum =
                value.kind == oscc::frontend::TypeKind::ENUM &&
                !is_enum_class(value.struct_name);

            if (target_plain_enum && value.kind == oscc::frontend::TypeKind::INT) {
                return true;
            }

            if (value_plain_enum && target.kind == oscc::frontend::TypeKind::INT) {
                return true;
            }

            if (target_plain_enum && value_plain_enum) {
                return true;
            }

            if ((target.kind == oscc::frontend::TypeKind::FLOAT || target.kind == oscc::frontend::TypeKind::DOUBLE) &&
                (is_integer_like(value) ||
                    value.kind == oscc::frontend::TypeKind::FLOAT || value.kind == oscc::frontend::TypeKind::DOUBLE ||
                    value_plain_enum)) {
                return true;
            }

            if ((value.kind == oscc::frontend::TypeKind::FLOAT || value.kind == oscc::frontend::TypeKind::DOUBLE) &&
                is_integer_like(target)) {
                return true;
            }
        }

        if (target.pointer_depth > 0 || value.pointer_depth > 0) {
            // void* converts to and from a pointer to any object, including
            // an object that itself is a pointer. Qualifiers must be retained.
            const bool target_void = target.kind == oscc::frontend::TypeKind::VOID && target.pointer_depth == 1;
            const bool value_void = value.kind == oscc::frontend::TypeKind::VOID && value.pointer_depth == 1;
            return target.pointer_depth > 0 && value.pointer_depth > 0 && (target_void || value_void);
        }

        // Integer-like types are freely assignable to each other
        if (is_integer_like(target) && is_integer_like(value)) {
            return true;
        }

        // bool assignable from int/char and vice versa
        if (target.pointer_depth == 0 && value.pointer_depth == 0) {
            if (target.kind == oscc::frontend::TypeKind::BOOL &&
                (value.kind == oscc::frontend::TypeKind::INT ||
                    value.kind == oscc::frontend::TypeKind::CHAR)) {
                return true;
            }

            if (value.kind == oscc::frontend::TypeKind::BOOL &&
                (target.kind == oscc::frontend::TypeKind::INT ||
                    target.kind == oscc::frontend::TypeKind::CHAR)) {
                return true;
            }
        }

        return false;
    }

    bool SemanticAnalyzer::is_condition_type(oscc::frontend::Type type) const {
        return type.pointer_depth > 0 || type.kind == oscc::frontend::TypeKind::FUNCTION_POINTER ||
            is_numeric_type(type);
    }

    bool SemanticAnalyzer::is_numeric_type(oscc::frontend::Type type) const {
        if (type.pointer_depth != 0) {
            return false;
        }

        if (type.kind == oscc::frontend::TypeKind::INT ||
            type.kind == oscc::frontend::TypeKind::CHAR ||
            type.kind == oscc::frontend::TypeKind::SHORT ||
            type.kind == oscc::frontend::TypeKind::LONG ||
            type.kind == oscc::frontend::TypeKind::LONG_LONG ||
            type.kind == oscc::frontend::TypeKind::BOOL ||
            type.kind == oscc::frontend::TypeKind::FLOAT ||
            type.kind == oscc::frontend::TypeKind::DOUBLE) {
            return true;
        }

        if (type.kind == oscc::frontend::TypeKind::ENUM && !is_enum_class(type.struct_name)) {
            return true;
        }

        return false;
    }

    bool SemanticAnalyzer::is_void_type(oscc::frontend::Type type) const {
        return type.kind == oscc::frontend::TypeKind::VOID &&
            type.pointer_depth == 0;
    }

    bool SemanticAnalyzer::contains_const_subobject(oscc::frontend::Type type, size_t depth) const {
        if (type.is_const) return true;
        if (type.pointer_depth != 0 || !is_aggregate_type(type)) return false;
        if (depth >= 128) return true;
        std::vector<oscc::frontend::StructField> fields;
        if (type.kind == oscc::frontend::TypeKind::STRUCT) {
            StructSymbol symbol{};
            if (!lookup_struct(type.struct_name, symbol)) return false;
            fields = symbol.fields;
        }
        else {
            UnionSymbol symbol{};
            if (!lookup_union(type.struct_name, symbol)) return false;
            fields = symbol.fields;
        }
        for (const auto& field : fields) {
            if (contains_const_subobject(field.type, depth + 1)) return true;
        }
        return false;
    }

    bool SemanticAnalyzer::is_integer_like(oscc::frontend::Type type) const {
        return type.pointer_depth == 0 &&
            (type.kind == oscc::frontend::TypeKind::INT ||
                type.kind == oscc::frontend::TypeKind::CHAR ||
                type.kind == oscc::frontend::TypeKind::SHORT ||
                type.kind == oscc::frontend::TypeKind::LONG ||
                type.kind == oscc::frontend::TypeKind::LONG_LONG ||
                type.kind == oscc::frontend::TypeKind::BOOL);
    }

    bool SemanticAnalyzer::is_aggregate_type(oscc::frontend::Type type) const {
        return type.pointer_depth == 0 &&
            (type.kind == oscc::frontend::TypeKind::STRUCT ||
                type.kind == oscc::frontend::TypeKind::UNION);
    }

    bool SemanticAnalyzer::is_enum_class(const std::string& name) const {
        auto found = _enums.find(name);
        if (found == _enums.end()) {
            return false;
        }

        return found->second.is_class;
    }

} // namespace oscc::semantic