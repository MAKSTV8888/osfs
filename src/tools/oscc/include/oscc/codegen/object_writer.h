#pragma once

#include <oscc/frontend/ast.h>
#include <oscc/vm/bytecode_module.h>

#include <cstdint>
#include <string>
#include <vector>

namespace oscc::codegen {

    // Serializes a bytecode module into a .cpo object file
    class ObjectWriter {
    public:
        // Writes a .cpo object file from a compiled module and its source program
        std::vector<uint8_t> write_object(
            const oscc::vm::BytecodeModule& module,
            const oscc::frontend::Program& program,
            const std::vector<std::string>& string_table
        );
    };

} // namespace oscc::codegen