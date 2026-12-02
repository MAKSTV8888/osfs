#pragma once

#include <oscc/vm/bytecode_module.h>

#include <vector>
#include <cstdint>

namespace oscc::codegen {

    // Serializes bytecode module into runtime VM image format
    class ImageWriter {
    public:
        // Builds a serialized runtime image
        std::vector<uint8_t> write_runtime_image(
            const oscc::vm::BytecodeModule& module,
            const std::vector<std::string>& string_table
        );
    };

} // namespace oscc::codegen