#pragma once

#include <runtime/image.h>
#include <runtime/vm.h>

namespace runtime {

    // Creates a default VM configuration
    RUNTIME_API VMConfig create_default_config();

    // Executes a serialized VM image from raw bytes
    RUNTIME_API ExecResult execute_image(
        const void* data,
        uint64_t size,
        const VMConfig& config
    );

} // namespace runtime