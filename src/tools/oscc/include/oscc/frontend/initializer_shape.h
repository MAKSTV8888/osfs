#pragma once

#include <oscc/frontend/ast.h>
#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace oscc::frontend::detail {
    // A compact model of subobject order, independent of byte layout. Array
    // nodes hold one element shape rather than expanding potentially huge bounds.
    struct InitializerShape {
        enum class Kind { Scalar, Array, Struct, Union };
        struct Field {
            std::string name;
            uint64_t offset = 0;
            std::unique_ptr<InitializerShape> shape;
        };
        Kind kind = Kind::Scalar;
        Type type{};
        uint64_t span = 1;
        uint32_t count = 0;
        std::unique_ptr<InitializerShape> element;
        std::vector<Field> fields;
    };

    inline std::unique_ptr<InitializerShape> make_initializer_shape_impl(
        const Program& program, Type type, unsigned depth, size_t& budget
    ) {
        if (depth > 64 || budget == 0) return nullptr;
        --budget;
        auto result = std::make_unique<InitializerShape>();
        result->type = type;
        if (!type.array_extents.empty() && !type.array_pointer_depth) {
            const uint32_t count = type.array_extents.front();
            type.array_extents.erase(type.array_extents.begin());
            auto element = make_initializer_shape_impl(program, type, depth + 1, budget);
            if (!count || !element || element->span > UINT32_MAX / count) return nullptr;
            result->kind = InitializerShape::Kind::Array;
            result->count = count;
            result->span = element->span * count;
            result->element = std::move(element);
            return result;
        }
        if (type.pointer_depth || (type.kind != TypeKind::STRUCT && type.kind != TypeKind::UNION)) return result;
        const std::vector<StructField>* fields = nullptr;
        if (type.kind == TypeKind::STRUCT) {
            for (const auto& item : program.structs)
                if (item && item->name == type.struct_name) { fields = &item->fields; break; }
        } else {
            for (const auto& item : program.unions)
                if (item && item->name == type.struct_name) { fields = &item->fields; break; }
        }
        if (!fields) return nullptr;
        result->kind = type.kind == TypeKind::STRUCT ? InitializerShape::Kind::Struct : InitializerShape::Kind::Union;
        result->span = 0;
        for (const auto& field : *fields) {
            if (field.name.empty()) continue;
            if (field.is_flexible_array || (field.array_size && field.type.array_pointer_depth)) return nullptr;
            Type field_type = field.type;
            if (field.array_size) field_type.array_extents.insert(field_type.array_extents.begin(), field.array_size);
            auto child = make_initializer_shape_impl(program, field_type, depth + 1, budget);
            if (!child) return nullptr;
            // A union with differently shaped aggregate alternatives needs a
            // stateful cursor. Reject it for now instead of guessing.
            if (result->kind == InitializerShape::Kind::Union && child->span != 1) return nullptr;
            if (result->kind == InitializerShape::Kind::Struct && result->span > UINT32_MAX - child->span)
                return nullptr;
            const uint64_t offset = result->kind == InitializerShape::Kind::Struct ? result->span : 0;
            if (result->kind == InitializerShape::Kind::Struct) result->span += child->span;
            else result->span = 1;
            result->fields.push_back({field.name, offset, std::move(child)});
        }
        if (result->fields.empty()) return nullptr;
        return result;
    }

    inline std::unique_ptr<InitializerShape> make_initializer_shape(const Program& program, Type type) {
        // Prevent exponentially nested aggregate definitions from consuming
        // unbounded parser time/memory; unsupported cases remain diagnostic.
        size_t budget = 4096;
        return make_initializer_shape_impl(program, std::move(type), 0, budget);
    }

    // Descend to the subobject containing a scalar position. If the position
    // is exactly an object boundary, retain the largest such subobject.
    inline const InitializerShape* initializer_shape_at(const InitializerShape& shape, uint64_t position) {
        if (position >= shape.span) return nullptr;
        if (!position) return &shape;
        if (shape.kind == InitializerShape::Kind::Array)
            return initializer_shape_at(*shape.element, position % shape.element->span);
        if (shape.kind == InitializerShape::Kind::Struct) {
            for (const auto& field : shape.fields)
                if (position >= field.offset && position - field.offset < field.shape->span)
                    return initializer_shape_at(*field.shape, position - field.offset);
        }
        return nullptr;
    }

    inline const InitializerShape* initializer_child_at(const InitializerShape& shape, uint64_t& position) {
        if (shape.kind == InitializerShape::Kind::Array) {
            position %= shape.element->span;
            return shape.element.get();
        }
        if (shape.kind == InitializerShape::Kind::Struct) {
            for (const auto& field : shape.fields) {
                if (position >= field.offset && position - field.offset < field.shape->span) {
                    position -= field.offset;
                    return field.shape.get();
                }
            }
        } else if (shape.kind == InitializerShape::Kind::Union && !shape.fields.empty()) {
            return shape.fields.front().shape.get();
        }
        return nullptr;
    }

    inline uint32_t infer_shaped_array_bound(
        const InitializerListExpr& list, const InitializerShape& root,
        const std::function<bool(const Expression&, Type&)>& expression_type
    ) {
        using Kind = InitializerShape::Kind;
        uint64_t cursor = 0, high = 0;
        for (const auto& entry : list.entries) {
            if (!entry.member.empty() || !entry.value) return 0;
            const bool designated = entry.index >= 0;
            if (designated) {
                if (static_cast<uint64_t>(entry.index) > UINT64_MAX / root.span) return 0;
                cursor = static_cast<uint64_t>(entry.index) * root.span;
            }
            const InitializerShape* target = &root;
            const Expression* value = entry.value.get();
            while (value->kind == ExprKind::INITIALIZER_LIST &&
                   static_cast<const InitializerListExpr&>(*value).is_designator_path) {
                if (!designated) return 0;
                const auto& path = static_cast<const InitializerListExpr&>(*value);
                if (path.entries.size() != 1 || !path.entries[0].value) return 0;
                const auto& selected = path.entries[0];
                uint64_t delta = 0;
                if (target->kind == Kind::Array && selected.member.empty() && selected.index >= 0 &&
                    static_cast<uint64_t>(selected.index) < target->count) {
                    delta = static_cast<uint64_t>(selected.index) * target->element->span;
                    target = target->element.get();
                } else if ((target->kind == Kind::Struct || target->kind == Kind::Union) &&
                           selected.index < 0 && !selected.member.empty()) {
                    const auto found = std::find_if(target->fields.begin(), target->fields.end(),
                        [&](const InitializerShape::Field& field) { return field.name == selected.member; });
                    if (found == target->fields.end()) return 0;
                    delta = found->offset;
                    target = found->shape.get();
                } else return 0;
                if (cursor > UINT64_MAX - delta) return 0;
                cursor += delta;
                value = selected.value.get();
            }
            const uint64_t position = designated ? 0 : cursor % root.span;
            if (!designated) target = &root;
            uint64_t advance = 1;
            if (value->kind == ExprKind::INITIALIZER_LIST) {
                const auto* at = initializer_shape_at(*target, position);
                if (!at) return 0;
                advance = at->span;
            } else if (value->kind == ExprKind::STRING_LITERAL) {
                // A string initializes one char array, even when the next
                // aggregate at this position is an enclosing struct/array.
                uint64_t relative = position;
                const auto* current = target;
                while (current) {
                    if (!relative && current->kind == Kind::Array && current->element->kind == Kind::Scalar &&
                        current->element->type.kind == TypeKind::CHAR && !current->element->type.pointer_depth) {
                        advance = current->span;
                        break;
                    }
                    current = initializer_child_at(*current, relative);
                }
            } else {
                Type value_type{};
                if (!expression_type(*value, value_type)) return 0;
                if (!value_type.pointer_depth && value_type.array_extents.empty() &&
                    (value_type.kind == TypeKind::STRUCT || value_type.kind == TypeKind::UNION)) {
                    uint64_t relative = position;
                    const auto* current = target;
                    bool found = false;
                    while (current) {
                        if (!relative && (current->kind == Kind::Struct || current->kind == Kind::Union) &&
                            current->type.kind == value_type.kind && current->type.struct_name == value_type.struct_name) {
                            advance = current->span;
                            found = true;
                            break;
                        }
                        current = initializer_child_at(*current, relative);
                    }
                    if (!found) return 0;
                }
            }
            if (cursor > UINT64_MAX - advance) return 0;
            cursor += advance;
            high = std::max(high, (cursor - 1) / root.span + 1);
            if (high > UINT32_MAX) return 0;
        }
        return static_cast<uint32_t>(high);
    }
} // namespace oscc::frontend::detail
