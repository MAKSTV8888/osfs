#pragma once

#include <oscc/frontend/ast.h>
#include <oscc/target_model/data_model.h>
#include <oscc/target_model/aggregate_resolver.h>
#include <bit>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>

namespace oscc::frontend {
    // Value is a normalized two's-complement bit pattern in the target type.
    struct IntegerConstant {
        uint64_t bits = 0;
        Type type{ TypeKind::INT, 0 };
    };

    using ConstantNameLookup = std::function<bool(const std::string&, int64_t&)>;
    using ConstantLayoutLookup = std::function<bool(Type, bool, uint64_t&)>;
    using ConstantObjectLookup = std::function<bool(const std::string&, Type&)>;

    inline bool constant_type_layout(const Program& program, Type type, bool alignment, uint64_t& out) {
        uint64_t count = 1;
        while (!type.array_extents.empty() && !type.array_pointer_depth) {
            const uint32_t extent = type.array_extents.front();
            if (!extent || count > UINT64_MAX / extent) return false;
            count *= extent;
            remove_outer_array(type);
        }
        target::ScalarKind scalar{};
        uint64_t size = 0, align = 0;
        if (target::scalar_kind(type, scalar)) {
            const auto info = target::msvc_x64_scalar_layout(scalar);
            size = info.size; align = info.alignment;
            if (type.kind == TypeKind::ENUM && type.pointer_depth == 0) {
                bool found = false;
                for (const auto& definition : program.enums)
                    if (definition && definition->name == type.struct_name) { found = true; break; }
                if (!found) return false;
            }
        } else if (type.kind == TypeKind::STRUCT || type.kind == TypeKind::UNION) {
            target::AggregateLayout info;
            std::string error;
            if (!target::resolve_aggregate_layout(program, type.kind, type.struct_name, info, error)) return false;
            size = info.size; align = info.alignment;
        } else return false;
        if (!size || count > UINT64_MAX / size) return false;
        out = alignment ? align : count * size;
        return true;
    }

    inline bool constant_integer_type(const Type& type) {
        return !type.pointer_depth && type.array_extents.empty() &&
            (type.kind == TypeKind::BOOL || type.kind == TypeKind::CHAR || type.kind == TypeKind::SHORT ||
             type.kind == TypeKind::INT || type.kind == TypeKind::LONG || type.kind == TypeKind::LONG_LONG ||
             type.kind == TypeKind::ENUM);
    }

    inline unsigned constant_width(Type type) {
        switch (type.kind) {
        case TypeKind::BOOL: case TypeKind::CHAR: return 8;
        case TypeKind::SHORT: return 16;
        case TypeKind::LONG_LONG: return 64;
        default: return 32;
        }
    }

    inline uint64_t constant_mask(unsigned width) {
        return width == 64 ? UINT64_MAX : (uint64_t{1} << width) - 1;
    }

    inline uint64_t constant_convert(uint64_t bits, Type from, Type to) {
        const unsigned source_width = constant_width(from), dest_width = constant_width(to);
        bits &= constant_mask(source_width);
        if (!from.is_unsigned && source_width < 64 && (bits & (uint64_t{1} << (source_width - 1))))
            bits |= ~constant_mask(source_width);
        if (to.kind == TypeKind::BOOL) return bits != 0;
        return bits & constant_mask(dest_width);
    }

    inline int64_t constant_signed(uint64_t bits, Type type) {
        const unsigned width = constant_width(type);
        bits &= constant_mask(width);
        if (width < 64 && (bits & (uint64_t{1} << (width - 1)))) bits |= ~constant_mask(width);
        return std::bit_cast<int64_t>(bits);
    }

    inline bool evaluate_integer_constant(
        const Expression& expression, const ConstantNameLookup& names,
        const ConstantLayoutLookup& layout, IntegerConstant& output,
        const ConstantObjectLookup& objects, bool file_scope, const Program* program
    );

    // Type-only subset used for sizeof operands before semantic analysis.
    // Expressions are never evaluated, but unsupported or invalid types are
    // rejected rather than guessed. Semantically resolved expressions can use
    // the already checked type (including pre-decay array object types).
    inline bool constant_unevaluated_type(
        const Expression& expression, const ConstantNameLookup& names,
        const ConstantObjectLookup& objects, const ConstantLayoutLookup& layout, Type& output,
        bool file_scope = false, const Program* program = nullptr
    ) {
        const auto infer = [&](const auto& self, const Expression& node, Type& type) -> bool {
            if (node.kind == ExprKind::STRING_LITERAL) {
                const size_t size = static_cast<const StringLiteralExpr&>(node).value.size();
                if (size >= UINT32_MAX) return false;
                type = Type{ TypeKind::CHAR, 0 };
                type.array_extents.push_back(static_cast<uint32_t>(size + 1));
                return true;
            }
            if (node.has_resolved_type) {
                type = node.is_array_object ? node.array_object_type : node.resolved_type;
                return true;
            }
            switch (node.kind) {
            case ExprKind::INT_LITERAL: type = static_cast<const IntLiteralExpr&>(node).literal_type; return true;
            case ExprKind::CHAR_LITERAL: type = Type{ TypeKind::CHAR, 0 }; return true;
            case ExprKind::BOOL_LITERAL: type = Type{ TypeKind::BOOL, 0 }; return true;
            case ExprKind::FLOAT_LITERAL:
                type = Type{ static_cast<const FloatLiteralExpr&>(node).is_float ? TypeKind::FLOAT : TypeKind::DOUBLE, 0 };
                return true;
            case ExprKind::NULLPTR_LITERAL: type = Type{ TypeKind::VOID, 1 }; return true;
            case ExprKind::IDENTIFIER: {
                const auto& name = static_cast<const IdentifierExpr&>(node).name;
                if (objects && objects(name, type)) return true;
                int64_t value = 0;
                if (names && names(name, value)) { type = Type{ TypeKind::INT, 0 }; return true; }
                return false;
            }
            case ExprKind::SCOPE_ACCESS: {
                const auto& scoped = static_cast<const ScopeAccessExpr&>(node);
                int64_t value = 0;
                if (!names || !names(scoped.scope_name + "::" + scoped.member_name, value)) return false;
                type = Type{ TypeKind::INT, 0 }; return true;
            }
            case ExprKind::SIZEOF_EXPR:
            case ExprKind::ALIGNOF_EXPR: {
                Type target_type{};
                if (node.kind == ExprKind::SIZEOF_EXPR) {
                    const auto& size = static_cast<const SizeofExpr&>(node);
                    if (size.target_expr) {
                        if (!self(self, *size.target_expr, target_type)) return false;
                    } else target_type = size.target_type;
                } else target_type = static_cast<const AlignofExpr&>(node).target_type;
                uint64_t ignored = 0;
                if (!layout || !layout(target_type, node.kind == ExprKind::ALIGNOF_EXPR, ignored)) return false;
                type = Type{ TypeKind::LONG_LONG, 0 }; type.is_unsigned = true; return true;
            }
            case ExprKind::COMPOUND_LITERAL: {
                const auto& literal = static_cast<const CompoundLiteralExpr&>(node);
                const Type object = literal.object_type;
                // Static assertions are consumed by the parser, so only accept
                // scalar initializers whose types can be validated here.
                const auto numeric = [](const Type& t) {
                    return !t.pointer_depth && t.array_extents.empty() &&
                        (constant_integer_type(t) || t.kind == TypeKind::FLOAT || t.kind == TypeKind::DOUBLE) &&
                        t.kind != TypeKind::ENUM;
                };
                if (!numeric(object) || !literal.initializer ||
                    literal.initializer->kind != ExprKind::INITIALIZER_LIST) return false;
                const auto& list = static_cast<const InitializerListExpr&>(*literal.initializer);
                if (list.entries.size() != 1 || !list.entries[0].member.empty() || list.entries[0].index >= 0 ||
                    !list.entries[0].value) return false;
                Type value{};
                if (!self(self, *list.entries[0].value, value) || !numeric(value)) return false;
                if (file_scope && list.entries[0].value->kind != ExprKind::FLOAT_LITERAL) {
                    IntegerConstant constant;
                    if (!evaluate_integer_constant(*list.entries[0].value, names, layout, constant, objects, true, program))
                        return false;
                }
                type = object; return true;
            }
            case ExprKind::CAST: {
                const auto& cast = static_cast<const CastExpr&>(node);
                Type operand{};
                if (!cast.operand || !self(self, *cast.operand, operand)) return false;
                const auto numeric = [](const Type& t) {
                    return constant_integer_type(t) || (!t.pointer_depth && t.array_extents.empty() &&
                        (t.kind == TypeKind::FLOAT || t.kind == TypeKind::DOUBLE));
                };
                const auto object_pointer = [](const Type& t) {
                    return t.pointer_depth && t.kind != TypeKind::FUNCTION_POINTER &&
                        (t.array_extents.empty() || t.array_pointer_depth);
                };
                const bool target_numeric = numeric(cast.target_type), source_numeric = numeric(operand);
                const bool target_pointer = object_pointer(cast.target_type), source_pointer = object_pointer(operand);
                if (!((target_numeric && source_numeric) ||
                      (target_pointer && (source_pointer || constant_integer_type(operand))) ||
                      (source_pointer && constant_integer_type(cast.target_type)))) return false;
                type = cast.target_type; return true;
            }
            case ExprKind::UNARY: {
                const auto& unary = static_cast<const UnaryExpr&>(node);
                Type operand{};
                if (!unary.operand || !self(self, *unary.operand, operand)) return false;
                if (unary.op == UnaryOp::ADDRESS_OF) {
                    const auto lvalue = [&](const auto& self_lvalue, const Expression& e) -> bool {
                        switch (e.kind) {
                        case ExprKind::INDEX: case ExprKind::STRING_LITERAL: case ExprKind::COMPOUND_LITERAL:
                            return true;
                        case ExprKind::IDENTIFIER: {
                            Type object{};
                            return objects && objects(static_cast<const IdentifierExpr&>(e).name, object);
                        }
                        case ExprKind::UNARY:
                            return static_cast<const UnaryExpr&>(e).op == UnaryOp::DEREFERENCE;
                        case ExprKind::MEMBER_ACCESS: {
                            const auto& member = static_cast<const MemberAccessExpr&>(e);
                            return member.object && self_lvalue(self_lvalue, *member.object);
                        }
                        default: return false;
                        }
                    };
                    if (!lvalue(lvalue, *unary.operand) || operand.bit_field_width >= 0) return false;
                    if (!operand.array_extents.empty()) ++operand.array_pointer_depth;
                    add_pointer(operand);
                    type = operand; return true;
                }
                if (unary.op == UnaryOp::DEREFERENCE && operand.pointer_depth &&
                    (operand.array_extents.empty() || operand.array_pointer_depth)) {
                    remove_pointer(operand); type = operand; return true;
                }
                if (unary.op == UnaryOp::NOT && (constant_integer_type(operand) || operand.pointer_depth ||
                    operand.kind == TypeKind::FLOAT || operand.kind == TypeKind::DOUBLE)) {
                    type = Type{ TypeKind::INT, 0 }; return true;
                }
                if (constant_integer_type(operand)) {
                    if (unary.op != UnaryOp::POSITIVE && unary.op != UnaryOp::NEGATE && unary.op != UnaryOp::BIT_NOT)
                        return false;
                    type = target::promote_integer(operand); return true;
                }
                if (!operand.pointer_depth && (operand.kind == TypeKind::FLOAT || operand.kind == TypeKind::DOUBLE) &&
                    (unary.op == UnaryOp::POSITIVE || unary.op == UnaryOp::NEGATE)) { type = operand; return true; }
                return false;
            }
            case ExprKind::MEMBER_ACCESS: {
                if (!program) return false;
                const auto& member = static_cast<const MemberAccessExpr&>(node);
                Type object{};
                if (!member.object || !self(self, *member.object, object) || object.pointer_depth ||
                    !object.array_extents.empty()) return false;
                const std::vector<StructField>* fields = nullptr;
                if (object.kind == TypeKind::STRUCT) {
                    for (const auto& def : program->structs)
                        if (def && def->name == object.struct_name) { fields = &def->fields; break; }
                } else if (object.kind == TypeKind::UNION) {
                    for (const auto& def : program->unions)
                        if (def && def->name == object.struct_name) { fields = &def->fields; break; }
                }
                if (!fields) return false;
                for (const auto& field : *fields) {
                    if (field.name.empty() || field.name != member.member) continue;
                    type = field.type;
                    type.is_const = type.is_const || object.is_const;
                    type.is_volatile = type.is_volatile || object.is_volatile;
                    type.bit_field_width = field.bit_width;
                    if (field.array_size || field.is_flexible_array) prepend_array(type, field.array_size);
                    return true;
                }
                return false;
            }
            case ExprKind::INDEX: {
                const auto& index = static_cast<const IndexExpr&>(node);
                Type base{}, subscript{};
                if (!index.base || !index.index || !self(self, *index.base, base) ||
                    !self(self, *index.index, subscript) || !constant_integer_type(subscript)) return false;
                if (!base.array_extents.empty() && !base.array_pointer_depth) remove_outer_array(base);
                else if (base.pointer_depth) remove_pointer(base);
                else return false;
                type = base; return true;
            }
            case ExprKind::BINARY: {
                const auto& binary = static_cast<const BinaryExpr&>(node);
                Type left{}, right{};
                if (!binary.left || !binary.right || !self(self, *binary.left, left) || !self(self, *binary.right, right))
                    return false;
                if (binary.op == BinaryOp::COMMA) {
                    if (!right.array_extents.empty() && right.array_pointer_depth == 0) {
                        remove_outer_array(right);
                        add_pointer(right);
                        if (!right.array_extents.empty()) ++right.array_pointer_depth;
                    }
                    type = right; return true;
                }
                const bool li = constant_integer_type(left), ri = constant_integer_type(right);
                const bool lf = !left.pointer_depth && (left.kind == TypeKind::FLOAT || left.kind == TypeKind::DOUBLE);
                const bool rf = !right.pointer_depth && (right.kind == TypeKind::FLOAT || right.kind == TypeKind::DOUBLE);
                if (!(li || lf) || !(ri || rf)) return false;
                switch (binary.op) {
                case BinaryOp::EQ: case BinaryOp::NEQ: case BinaryOp::LT: case BinaryOp::GT:
                case BinaryOp::LTE: case BinaryOp::GTE: case BinaryOp::AND: case BinaryOp::OR:
                    type = Type{ TypeKind::INT, 0 }; return true;
                case BinaryOp::SHIFT_LEFT: case BinaryOp::SHIFT_RIGHT:
                    if (!li || !ri) return false;
                    type = target::promote_integer(left); return true;
                case BinaryOp::MOD: case BinaryOp::BIT_AND: case BinaryOp::BIT_OR: case BinaryOp::BIT_XOR:
                    if (!li || !ri) return false;
                    type = target::common_integer_type(left, right); return true;
                case BinaryOp::ADD: case BinaryOp::SUB: case BinaryOp::MUL: case BinaryOp::DIV:
                    if (lf || rf) type = Type{ left.kind == TypeKind::DOUBLE || right.kind == TypeKind::DOUBLE
                                              ? TypeKind::DOUBLE : TypeKind::FLOAT, 0 };
                    else type = target::common_integer_type(left, right);
                    return true;
                default: return false;
                }
            }
            default: return false;
            }
        };
        return infer(infer, expression, output);
    }

    // Unevaluated arms are still checked for the ICE grammar and their types,
    // but cannot trigger arithmetic traps (short-circuit and ?: semantics).
    inline bool evaluate_integer_constant(
        const Expression& expression, const ConstantNameLookup& names,
        const ConstantLayoutLookup& layout, IntegerConstant& output,
        const ConstantObjectLookup& objects = {}, bool file_scope = false, const Program* program = nullptr
    ) {
        const auto integer = Type{ TypeKind::INT, 0 };
        auto eval = [&](const auto& self, const Expression& node, bool active, IntegerConstant& out) -> bool {
            switch (node.kind) {
            case ExprKind::INT_LITERAL: {
                const auto& lit = static_cast<const IntLiteralExpr&>(node);
                out = { std::bit_cast<uint64_t>(lit.value) & constant_mask(constant_width(lit.literal_type)), lit.literal_type };
                return true;
            }
            case ExprKind::CHAR_LITERAL:
                out = { static_cast<uint64_t>(static_cast<int64_t>(static_cast<const CharLiteralExpr&>(node).value)) & UINT32_MAX, integer };
                return true;
            case ExprKind::BOOL_LITERAL:
                out = { static_cast<const BoolLiteralExpr&>(node).value ? 1u : 0u, integer };
                return true;
            case ExprKind::IDENTIFIER:
            case ExprKind::SCOPE_ACCESS: {
                std::string name;
                if (node.kind == ExprKind::IDENTIFIER) name = static_cast<const IdentifierExpr&>(node).name;
                else {
                    const auto& scoped = static_cast<const ScopeAccessExpr&>(node);
                    name = scoped.scope_name + "::" + scoped.member_name;
                }
                int64_t value = 0;
                if (!names || !names(name, value)) return false;
                // The current enum representation is int-sized; reject values that cannot be represented.
                if (value < INT32_MIN || value > INT32_MAX) return false;
                out = { static_cast<uint32_t>(value), integer };
                return true;
            }
            case ExprKind::SIZEOF_EXPR:
            case ExprKind::ALIGNOF_EXPR: {
                Type type{};
                if (node.kind == ExprKind::SIZEOF_EXPR) {
                    const auto& size = static_cast<const SizeofExpr&>(node);
                    if (size.target_expr) {
                        if (!constant_unevaluated_type(*size.target_expr, names, objects, layout, type, file_scope, program)) return false;
                    } else type = size.target_type;
                    if (size.target_expr && size.target_expr->kind == ExprKind::MEMBER_ACCESS &&
                        type.bit_field_width >= 0) return false;
                } else type = static_cast<const AlignofExpr&>(node).target_type;
                uint64_t value = 0;
                if (!layout || !layout(type, node.kind == ExprKind::ALIGNOF_EXPR, value)) return false;
                Type result{ TypeKind::LONG_LONG, 0 };
                result.is_unsigned = true;
                out = { value, result };
                return true;
            }
            case ExprKind::CAST: {
                const auto& cast = static_cast<const CastExpr&>(node);
                IntegerConstant operand;
                if (!constant_integer_type(cast.target_type) || !cast.operand ||
                    !self(self, *cast.operand, active, operand)) return false;
                out = { constant_convert(operand.bits, operand.type, cast.target_type), cast.target_type };
                return true;
            }
            case ExprKind::UNARY: {
                const auto& unary = static_cast<const UnaryExpr&>(node);
                IntegerConstant operand;
                if (!unary.operand || !self(self, *unary.operand, active, operand)) return false;
                Type promoted = target::promote_integer(operand.type);
                uint64_t value = constant_convert(operand.bits, operand.type, promoted);
                const unsigned width = constant_width(promoted);
                const uint64_t mask = constant_mask(width);
                switch (unary.op) {
                case UnaryOp::POSITIVE: out = {value, promoted}; return true;
                case UnaryOp::BIT_NOT: out = {~value & mask, promoted}; return true;
                case UnaryOp::NOT: out = {value == 0, integer}; return true;
                case UnaryOp::NEGATE:
                    if (active && !promoted.is_unsigned && value == (uint64_t{1} << (width - 1))) return false;
                    out = {(uint64_t{0} - value) & mask, promoted}; return true;
                default: return false;
                }
            }
            case ExprKind::TERNARY: {
                const auto& ternary = static_cast<const TernaryExpr&>(node);
                IntegerConstant condition, a, b;
                if (!ternary.condition || !ternary.then_expr || !ternary.else_expr ||
                    !self(self, *ternary.condition, active, condition) ||
                    !self(self, *ternary.then_expr, active && condition.bits != 0, a) ||
                    !self(self, *ternary.else_expr, active && condition.bits == 0, b)) return false;
                const Type type = target::common_integer_type(a.type, b.type);
                const auto& chosen = condition.bits ? a : b;
                out = { constant_convert(chosen.bits, chosen.type, type), type };
                return true;
            }
            case ExprKind::BINARY: break;
            default: return false;
            }
            const auto& binary = static_cast<const BinaryExpr&>(node);
            if (!binary.left || !binary.right || binary.op == BinaryOp::COMMA) return false;
            IntegerConstant left, right;
            if (!self(self, *binary.left, active, left)) return false;
            const bool right_active = active && !(binary.op == BinaryOp::AND && !left.bits) &&
                                               !(binary.op == BinaryOp::OR && left.bits);
            if (!self(self, *binary.right, right_active, right)) return false;
            if (binary.op == BinaryOp::AND || binary.op == BinaryOp::OR) {
                out = { binary.op == BinaryOp::AND ? left.bits != 0 && right.bits != 0
                                                   : left.bits != 0 || right.bits != 0, integer };
                return true;
            }
            const bool shift = binary.op == BinaryOp::SHIFT_LEFT || binary.op == BinaryOp::SHIFT_RIGHT;
            Type type = shift ? target::promote_integer(left.type) : target::common_integer_type(left.type, right.type);
            const uint64_t a = constant_convert(left.bits, left.type, type);
            const Type right_type = shift ? target::promote_integer(right.type) : type;
            const uint64_t b = constant_convert(right.bits, right.type, right_type);
            const unsigned width = constant_width(type);
            const uint64_t mask = constant_mask(width);
            const int64_t sa = constant_signed(a, type), sb = constant_signed(b, type);
            const int64_t min = width == 64 ? INT64_MIN : INT32_MIN;
            const int64_t max = width == 64 ? INT64_MAX : INT32_MAX;
            uint64_t result = 0;
            bool comparison = false;
            switch (binary.op) {
            case BinaryOp::ADD:
                if (active && !type.is_unsigned && ((sb > 0 && sa > max - sb) || (sb < 0 && sa < min - sb))) return false;
                result = a + b; break;
            case BinaryOp::SUB:
                if (active && !type.is_unsigned && ((sb < 0 && sa > max + sb) || (sb > 0 && sa < min + sb))) return false;
                result = a - b; break;
            case BinaryOp::MUL:
                if (active && !type.is_unsigned && ((sa > 0 && sb > 0 && sa > max / sb) ||
                    (sa > 0 && sb < 0 && sb < min / sa) || (sa < 0 && sb > 0 && sa < min / sb) ||
                    (sa < 0 && sb < 0 && sa < max / sb))) return false;
                result = a * b; break;
            case BinaryOp::DIV: case BinaryOp::MOD:
                if (active && (!b || (!type.is_unsigned && sa == min && sb == -1))) return false;
                if (active) result = type.is_unsigned ? (binary.op == BinaryOp::DIV ? a / b : a % b)
                    : static_cast<uint64_t>(binary.op == BinaryOp::DIV ? sa / sb : sa % sb);
                break;
            case BinaryOp::SHIFT_LEFT: case BinaryOp::SHIFT_RIGHT: {
                const bool negative = !right_type.is_unsigned && constant_signed(b, right_type) < 0;
                if (active && (negative || b >= width)) return false;
                if (!active) break;
                if (binary.op == BinaryOp::SHIFT_LEFT) {
                    if (!type.is_unsigned && (sa < 0 || a > (static_cast<uint64_t>(max) >> b))) return false;
                    result = a << b;
                } else if (type.is_unsigned || sa >= 0) result = a >> b;
                else result = (a >> b) | (b ? (mask ^ (mask >> b)) : 0);
                break;
            }
            case BinaryOp::BIT_AND: result = a & b; break;
            case BinaryOp::BIT_OR: result = a | b; break;
            case BinaryOp::BIT_XOR: result = a ^ b; break;
            case BinaryOp::EQ: result = a == b; comparison = true; break;
            case BinaryOp::NEQ: result = a != b; comparison = true; break;
            case BinaryOp::LT: result = type.is_unsigned ? a < b : sa < sb; comparison = true; break;
            case BinaryOp::GT: result = type.is_unsigned ? a > b : sa > sb; comparison = true; break;
            case BinaryOp::LTE: result = type.is_unsigned ? a <= b : sa <= sb; comparison = true; break;
            case BinaryOp::GTE: result = type.is_unsigned ? a >= b : sa >= sb; comparison = true; break;
            default: return false;
            }
            out = { result & (comparison ? UINT32_MAX : mask), comparison ? integer : type };
            return true;
        };
        return eval(eval, expression, true, output);
    }
} // namespace oscc::frontend
