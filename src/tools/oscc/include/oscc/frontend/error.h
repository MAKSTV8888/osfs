#pragma once

#include <cstdint>
#include <string>

namespace oscc::frontend {

    // Represents a compilation error from any frontend stage
    struct CompileError {
        // Error message text
        std::string message;

        // Source file path
        std::string file;

        // 1-based source line
        uint32_t line;

        // 1-based source column
        uint32_t column;
    };

} // namespace oscc::frontend