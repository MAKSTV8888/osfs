#include "aggregate_resolver.h"

#include <oscc/target_model/data_model.h>

#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace oscc::experiment {
    namespace {
        using namespace frontend;
        using namespace target;

        class Resolver {
        public:
            explicit Resolver(const Program& program) : _program(program) {}

            bool resolve(TypeKind kind, const std::string& name, AggregateLayout& output, std::string& error) {
                if (!build_index(error)) return false;
                AggregateLayout result;
                if (!resolve_named(kind, name, 0, result, error)) return false;
                output = std::move(result);
                error.clear();
                return true;
            }

        private:
            static bool fail(std::string& error, const std::string& message) {
                error = message;
                return false;
            }

            bool build_index(std::string& error) {
                for (const auto& definition : _program.structs) {
                    if (!definition || !_structs.emplace(definition->name, definition.get()).second)
                        return fail(error, "invalid or duplicate struct definition");
                }
                for (const auto& definition : _program.unions) {
                    if (!definition || !_unions.emplace(definition->name, definition.get()).second)
                        return fail(error, "invalid or duplicate union definition");
                }
                return true;
            }

            bool resolve_named(TypeKind kind, const std::string& name, size_t depth,
                               AggregateLayout& output, std::string& error) {
                if (kind != TypeKind::STRUCT && kind != TypeKind::UNION)
                    return fail(error, "type is not an aggregate");
                if (depth >= 128) return fail(error, "aggregate nesting limit exceeded");
                const std::string key = (kind == TypeKind::STRUCT ? "S:" : "U:") + name;
                const auto cached = _cache.find(key);
                if (cached != _cache.end()) { output = cached->second; return true; }
                if (!_active.insert(key).second) return fail(error, "recursive aggregate by value: " + name);

                const std::vector<StructField>* fields = nullptr;
                if (kind == TypeKind::STRUCT) {
                    const auto found = _structs.find(name);
                    if (found != _structs.end()) fields = &found->second->fields;
                }
                else {
                    const auto found = _unions.find(name);
                    if (found != _unions.end()) fields = &found->second->fields;
                }
                if (!fields) return fail(error, "unknown aggregate: " + name);

                std::vector<AggregateMemberLayout> members;
                members.reserve(fields->size());
                for (const auto& field : *fields) {
                    // The frontend does not yet model or validate enum
                    // underlying types. Do not assume all enums are int.
                    if (field.type.kind == TypeKind::ENUM && field.type.pointer_depth == 0)
                        return fail(error, "unsupported enum member type");
                    ScalarKind scalar{};
                    if (scalar_kind(field.type, scalar)) {
                        const ScalarLayout layout = msvc_x64_scalar_layout(scalar);
                        members.push_back({ layout.size, layout.alignment });
                    }
                    else if (field.type.pointer_depth == 0 &&
                             (field.type.kind == TypeKind::STRUCT || field.type.kind == TypeKind::UNION)) {
                        AggregateLayout nested;
                        if (!resolve_named(field.type.kind, field.type.struct_name, depth + 1, nested, error)) return false;
                        members.push_back({ nested.size, nested.alignment });
                    }
                    else return fail(error, "unsupported aggregate member type");
                }
                AggregateLayout result;
                const AggregateKind aggregate_kind = kind == TypeKind::STRUCT ? AggregateKind::Structure : AggregateKind::Union;
                if (!layout_aggregate(members, aggregate_kind, result))
                    return fail(error, "invalid or overflowing aggregate layout");
                _active.erase(key);
                _cache.emplace(key, result);
                output = std::move(result);
                return true;
            }

            const Program& _program;
            std::unordered_map<std::string, const StructDef*> _structs;
            std::unordered_map<std::string, const UnionDef*> _unions;
            std::unordered_map<std::string, AggregateLayout> _cache;
            std::unordered_set<std::string> _active;
        };
    }

    bool resolve_aggregate_layout(const frontend::Program& program, frontend::TypeKind kind,
                                  const std::string& name, target::AggregateLayout& output, std::string& error) {
        return Resolver(program).resolve(kind, name, output, error);
    }
} // namespace oscc::experiment
