#pragma once

// Experimental serialization for vm64's in-memory program representation.
// This is NOT the C+ image format or a stable ABI; see VM64_EXPERIMENT.md.
#include <runtime/vm64.h>

#include <vector>

namespace runtime::vm64 {

    struct ImageLimits {
        uint64_t max_bytes = 16 * 1024 * 1024;
        uint32_t max_functions = 16384;
        uint32_t max_constants = 1048576;
        uint64_t max_instructions = 1048576;
        uint64_t max_required_heap_end = UINT64_MAX;
    };

    enum class ImageError {
        None,
        InvalidFormat,
        InvalidProgram,
        LimitExceeded
    };

    struct OwnedFunction {
        std::vector<Instruction> instructions;
        uint32_t parameter_count = 0;
        uint64_t frame_size = 0;
    };

    struct OwnedProgram {
        std::vector<OwnedFunction> functions;
        std::vector<Value> constants;
        uint32_t entry_function = 0;
        uint64_t required_heap_end = 8;

        // Views are built for the duration of the call, so moving an owning
        // program cannot leave it with dangling spans.
        Result execute(std::span<uint8_t> memory, const Limits& limits = {}) const;
    };

    // On failure, outputs are left unchanged. Inputs and limits must remain
    // valid for the duration of the call; allocation failures may throw.
    ImageError encode_test_image(const Program& program, std::vector<uint8_t>& output,
                                 const ImageLimits& limits = {});
    ImageError decode_test_image(std::span<const uint8_t> bytes, OwnedProgram& output,
                                 const ImageLimits& limits = {});

} // namespace runtime::vm64
