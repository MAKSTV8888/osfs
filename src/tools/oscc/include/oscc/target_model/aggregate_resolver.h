// Production AST resolver, based on the independently tested LLP64 prototype.
#pragma once
#include <oscc/frontend/ast.h>
#include <oscc/target_model/aggregate_layout.h>

#include <oscc/target_model/data_model.h>

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace oscc::target {
    namespace detail {
        using namespace frontend;
        using namespace target;

        class Resolver {
        public:
            explicit Resolver(const Program& program) : _program(program) {
            }

            bool resolve(
                TypeKind kind, const std::string& name, AggregateLayout& output, std::string& error
            ) {
                if (!build_index(error)) {
                    return false;
                }
                AggregateLayout result;
                size_t subtree_depth = 0;
                if (!resolve_named(kind, name, 0, result, subtree_depth, error)) {
                    return false;
                }
                output = std::move(result);
                error.clear();
                return true;
            }

            bool validate_all(std::string& error) {
                if (!build_index(error)) {
                    return false;
                }
                for (const auto& definition : _program.structs) {
                    AggregateLayout ignored;
                    size_t depth = 0;
                    if (!resolve_named(TypeKind::STRUCT, definition->name, 0, ignored, depth, error)) {
                        return false;
                    }
                }
                for (const auto& definition : _program.unions) {
                    AggregateLayout ignored;
                    size_t depth = 0;
                    if (!resolve_named(TypeKind::UNION, definition->name, 0, ignored, depth, error)) {
                        return false;
                    }
                }
                error.clear();
                return true;
            }

        private:
            static constexpr size_t max_aggregate_depth = 128;

            struct CachedLayout {
                AggregateLayout layout;
                // Count this aggregate and its deepest by-value descendants.
                size_t subtree_depth;
            };

            static bool fail(std::string& error, const std::string& message) {
                error = message;
                return false;
            }

            bool build_index(std::string& error) {
                for (const auto& definition : _program.structs) {
                    if (!definition || !_structs.emplace(definition->name, definition.get()).second) {
                        return fail(error, "invalid or duplicate struct definition");
                    }
                }
                for (const auto& definition : _program.unions) {
                    if (!definition || !_unions.emplace(definition->name, definition.get()).second) {
                        return fail(error, "invalid or duplicate union definition");
                    }
                }
                return true;
            }

            bool resolve_named(
                TypeKind kind,
                const std::string& name,
                size_t depth,
                AggregateLayout& output,
                size_t& subtree_depth,
                std::string& error
            ) {
                if (kind != TypeKind::STRUCT && kind != TypeKind::UNION) {
                    return fail(error, "type is not an aggregate");
                }
                if (depth >= max_aggregate_depth) {
                    return fail(error, "aggregate nesting limit exceeded");
                }
                const std::string key = (kind == TypeKind::STRUCT ? "S:" : "U:") + name;
                const auto cached = _cache.find(key);
                if (cached != _cache.end()) {
                    if (cached->second.subtree_depth > max_aggregate_depth - depth) {
                        return fail(error, "aggregate nesting limit exceeded");
                    }
                    output = cached->second.layout;
                    subtree_depth = cached->second.subtree_depth;
                    return true;
                }
                if (!_active.insert(key).second) {
                    return fail(error, "recursive aggregate by value: " + name);
                }

                const std::vector<StructField>* fields = nullptr;
                uint8_t packing = 8;
                if (kind == TypeKind::STRUCT) {
                    const auto found = _structs.find(name);
                    if (found != _structs.end()) {
                        fields = &found->second->fields;
                        packing = found->second->packing;
                    }
                }
                else {
                    const auto found = _unions.find(name);
                    if (found != _unions.end()) {
                        fields = &found->second->fields;
                        packing = found->second->packing;
                    }
                }
                if (!fields) {
                    return fail(error, "unknown aggregate: " + name);
                }

                std::vector<AggregateMemberLayout> members;
                members.reserve(fields->size());
                size_t result_depth = 1;
                std::unordered_set<std::string> member_names;
                for (size_t field_index = 0; field_index < fields->size(); ++field_index) {
                    const auto& field = (*fields)[field_index];
                    if (field.is_flexible_array) {
                        bool previous_named = false;
                        for (size_t i = 0; i < field_index; ++i)
                            if (!(*fields)[i].name.empty()) previous_named = true;
                        if (kind != TypeKind::STRUCT || field_index + 1 != fields->size() || !previous_named)
                            return fail(error, "flexible array must be last in a nonempty struct");
                    }
                    if (!field.name.empty() && !member_names.insert(field.name).second) {
                        return fail(error, "duplicate aggregate member: " + field.name);
                    }
                    ScalarKind scalar{};
                    AggregateMemberLayout member{};
                    if (scalar_kind(field.type, scalar)) {
                        const ScalarLayout layout = msvc_x64_scalar_layout(scalar);
                        member = { layout.size, layout.alignment };
                    }
                    else if (field.type.pointer_depth == 0 &&
                             (field.type.kind == TypeKind::STRUCT || field.type.kind == TypeKind::UNION)) {
                        AggregateLayout nested;
                        size_t nested_depth = 0;
                        if (!resolve_named(
                                field.type.kind,
                                field.type.struct_name,
                                depth + 1,
                                nested,
                                nested_depth,
                                error
                            )) {
                            return false;
                        }
                        if (field.type.kind == TypeKind::STRUCT) {
                            const auto nested_def = _structs.find(field.type.struct_name);
                            if (nested_def != _structs.end())
                                for (const auto& nested_field : nested_def->second->fields)
                                    if (nested_field.is_flexible_array)
                                        return fail(error, "aggregate containing a flexible array cannot be a member");
                        }
                        result_depth = std::max(result_depth, nested_depth + 1);
                        member = { nested.size, nested.alignment };
                    }
                    else {
                        return fail(error, "unsupported aggregate member type");
                    }
                    if (field.bit_width >= 0) {
                        const TypeKind kind = field.type.kind;
                        const bool integer = kind == TypeKind::BOOL || kind == TypeKind::CHAR ||
                            kind == TypeKind::SHORT || kind == TypeKind::INT || kind == TypeKind::LONG ||
                            kind == TypeKind::LONG_LONG || kind == TypeKind::ENUM;
                        bool known_enum = kind != TypeKind::ENUM;
                        if (kind == TypeKind::ENUM) {
                            for (const auto& definition : _program.enums) {
                                if (definition && definition->name == field.type.struct_name) {
                                    known_enum = true;
                                    break;
                                }
                            }
                        }
                        if (!integer || !known_enum || field.type.pointer_depth || field.array_size ||
                            !field.type.array_extents.empty() ||
                            static_cast<uint64_t>(field.bit_width) > member.size * 8 ||
                            (kind == TypeKind::BOOL && field.bit_width > 1) ||
                            (field.bit_width == 0 && !field.name.empty())) {
                            return fail(error, "invalid bit-field type or width");
                        }
                        member.bit_width = field.bit_width;
                    }
                    auto array_type = field.type;
                    while (!array_type.array_extents.empty() && !array_type.array_pointer_depth) {
                        const uint32_t extent = array_type.array_extents.front();
                        if (!extent || member.size > UINT64_MAX / extent) {
                            return fail(error, "array field size overflow");
                        }
                        member.size *= extent;
                        frontend::remove_outer_array(array_type);
                    }
                    if (field.array_size) {
                        if (member.size > UINT64_MAX / field.array_size) {
                            return fail(error, "array field size overflow");
                        }
                        member.size *= field.array_size;
                    }
                    if (field.is_flexible_array) {
                        member.size = 0;
                        member.flexible = true;
                    }
                    members.push_back(member);
                }
                AggregateLayout result;
                const AggregateKind aggregate_kind =
                    kind == TypeKind::STRUCT ? AggregateKind::Structure : AggregateKind::Union;
                if (!layout_aggregate(members, aggregate_kind, result, packing)) {
                    return fail(error, "invalid or overflowing aggregate layout");
                }
                _active.erase(key);
                _cache.emplace(key, CachedLayout{ result, result_depth });
                output = std::move(result);
                subtree_depth = result_depth;
                return true;
            }

            const Program& _program;
            std::unordered_map<std::string, const StructDef*> _structs;
            std::unordered_map<std::string, const UnionDef*> _unions;
            std::unordered_map<std::string, CachedLayout> _cache;
            std::unordered_set<std::string> _active;
        };
    } // namespace detail

    inline bool resolve_aggregate_layout(
        const frontend::Program& program,
        frontend::TypeKind kind,
        const std::string& name,
        target::AggregateLayout& output,
        std::string& error
    ) {
        return detail::Resolver(program).resolve(kind, name, output, error);
    }

    inline bool validate_aggregate_layouts(const frontend::Program& program, std::string& error) {
        return detail::Resolver(program).validate_all(error);
    }
} // namespace oscc::target
