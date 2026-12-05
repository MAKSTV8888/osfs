#pragma once

#include <oscc/frontend/ast.h>
#include <runtime/vm64_image.h>

#include <string>

namespace oscc::experiment {

    struct Vm64Subset {
        runtime::vm64::OwnedProgram program;
    };

    // Experimental bridge, also available via explicit oscc CLI flags.
    // The AST must have passed SemanticAnalyzer first.
    // Only a deliberately small subset is accepted; unsupported input fails
    // without producing a partial program. This is not the production backend.
    bool lower_vm64_subset(const frontend::Program& program,
                           Vm64Subset& output,
                           std::string& error);

} // namespace oscc::experiment
