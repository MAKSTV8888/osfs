#pragma once

#include <vector>
#include <cstdint>

namespace oscc::codegen {

    // Wraps a runtime VM image into .app file format
    class AppWriter {
    public:
        // Takes raw runtime image bytes and produces .app file bytes
        std::vector<uint8_t> write_app(const std::vector<uint8_t>& runtime_image);
    };

} // namespace oscc::codegen