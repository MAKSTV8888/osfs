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
                if (kind == TypeKind::STRUCT) {
                    const auto found = _structs.find(name);
                    if (found != _structs.end()) {
                        fields = &found->second->fields;
                    }
                }
                else {
                    const auto found = _unions.find(name);
                    if (found != _unions.end()) {
                        fields = &found->second->fields;
                    }
                }
                if (!fields) {
                    return fail(error, "unknown aggregate: " + name);
                }

                std::vector<AggregateMemberLayout> members;
                members.reserve(fields->size());
                size_t result_depth = 1;
                for (const auto& field : *fields) {
                    if (field.array_size && field.type.pointer_depth > 0 &&
                        (field.type.is_const || field.type.is_pointee_const)) {
                        return fail(error, "qualified pointer array fields are not supported");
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
                        result_depth = std::max(result_depth, nested_depth + 1);
                        member = { nested.size, nested.alignment };
                    }
                    else {
                        return fail(error, "unsupported aggregate member type");
                    }
                    if (field.type.array_pointer_depth == 0) {
                        for (uint32_t extent : field.type.array_extents) {
                            if (!extent || member.size > UINT64_MAX / extent) {
                                return fail(error, "array field size overflow");
                            }
                            member.size *= extent;
                        }
                    }
                    if (field.array_size) {
                        if (member.size > UINT64_MAX / field.array_size) {
                            return fail(error, "array field size overflow");
                        }
                        member.size *= field.array_size;
                    }
                    members.push_back(member);
                }
                AggregateLayout result;
                const AggregateKind aggregate_kind =
                    kind == TypeKind::STRUCT ? AggregateKind::Structure : AggregateKind::Union;
                if (!layout_aggregate(members, aggregate_kind, result)) {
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
