#pragma once

#include <oscc/frontend/ast.h>
#include <oscc/target_model/aggregate_layout.h>

#include <string>

namespace oscc::experiment {

    // Restricted bridge used by the opt-in VM64 backend and its tests to map
    // frontend aggregate definitions to the LLP64 layout model. The AST must have passed semantic analysis. Only member
    // types representable in the current AST are supported; no bit-fields,
    // arrays, enum members, explicit alignment or non-default packing. Unknown
    // or recursive-by-value definitions fail; pointer members are not expanded.
    // Every by-value aggregate path is limited to 128 aggregates, including
    // cached subtrees. Output is unchanged on failure.
    bool resolve_aggregate_layout(const frontend::Program& program,
                                  frontend::TypeKind kind, const std::string& name,
                                  target::AggregateLayout& output, std::string& error);

    // Validate every aggregate using a shared index and layout cache. Useful
    // when all declarations must be within the supported subset.
    bool validate_aggregate_layouts(const frontend::Program& program, std::string& error);

} // namespace oscc::experiment
