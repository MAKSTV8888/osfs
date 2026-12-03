#pragma once

// Transitional API for executing a TV64 test image in the runtime. This is
// not the OS app ABI, a stable binary interface, a sandbox, or a MASM backend.
// It intentionally has no host calls while the hypercall ABI is undecided.
#include <runtime/types.h>

#include <cstdint>

namespace runtime {

    enum class VM64Status : int32_t {
        Success = 0,
        InvalidArgument,
        InvalidImage,
        ImageLimitExceeded,
        ExecutionFailed,
        ResourceFailure,
        BackendUnavailable,
        UnsupportedProgram
    };

    struct VM64Config {
        uint8_t* memory_base = nullptr;
        uint64_t memory_size = 0;
        uint64_t max_image_bytes = 16 * 1024 * 1024;
        uint64_t max_steps = 1000000; // 0 means unlimited
        uint32_t max_values = 65536;
        uint32_t max_frames = 1024;
    };

    struct VM64Result {
        VM64Status status;
        // A runtime::vm64::Error numeric value when status is ExecutionFailed;
        // zero otherwise. This experimental error mapping is not a stable ABI.
        int32_t detail;
        uint64_t value;
    };

    // Decodes and executes a TV64 image using C++ reference VM64. Caller owns
    // both buffers for the duration of the call; guest memory is modified and
    // is not rolled back on failure. The image is decoded before execution,
    // so overlapping image/guest buffers are supported. Size and resource
    // limits are validated; the image is not verified as safe or trustworthy.
    RUNTIME_API VM64Result execute_experimental_vm64_image(
        const void* data, uint64_t size, const VM64Config& config) noexcept;

    // Windows x64 MASM prototype. Only one zero-frame function and a limited
    // set of stack/arithmetic/branch opcodes are accepted. Unsupported input
    // is rejected before execution; no fallback to C++ reference is performed.
    // Other platforms return BackendUnavailable. Not the production VM.
    RUNTIME_API VM64Result execute_experimental_vm64_masm(
        const void* data, uint64_t size, const VM64Config& config) noexcept;

} // namespace runtime
