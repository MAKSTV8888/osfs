#include <runtime/vm64_api.h>
#include <runtime/vm64_image.h>

#include <cstddef>
#include <limits>
#include <new>
#include <span>
#include <stdexcept>

namespace runtime {

    VM64Result execute_experimental_vm64_image(
        const void* data, uint64_t size, const VM64Config& config
    ) noexcept {
        if (!data || !config.memory_base || size > std::numeric_limits<size_t>::max() ||
            config.memory_size > std::numeric_limits<size_t>::max()) {
            return { VM64Status::InvalidArgument, 0, 0 };
        }
        if (size > config.max_image_bytes) {
            return { VM64Status::ImageLimitExceeded, 0, 0 };
        }
        try {
            vm64::ImageLimits image_limits{};
            image_limits.max_bytes = config.max_image_bytes;
            image_limits.max_required_heap_end = config.memory_size;
            vm64::OwnedProgram program;
            const auto image_bytes = std::span(static_cast<const uint8_t*>(data), static_cast<size_t>(size));
            const auto decoded = vm64::decode_test_image(image_bytes, program, image_limits);
            if (decoded != vm64::ImageError::None) {
                const VM64Status status = decoded == vm64::ImageError::LimitExceeded
                                              ? VM64Status::ImageLimitExceeded
                                              : VM64Status::InvalidImage;
                return { status, 0, 0 };
            }
            vm64::Limits limits{};
            limits.heap_end = program.required_heap_end;
            limits.max_steps = config.max_steps;
            limits.max_values = config.max_values;
            limits.max_frames = config.max_frames;
            const auto guest_memory = std::span(config.memory_base, static_cast<size_t>(config.memory_size));
            const auto result = program.execute(guest_memory, limits);
            if (!result.success()) {
                return { VM64Status::ExecutionFailed, static_cast<int32_t>(result.error), 0 };
            }
            return { VM64Status::Success, 0, result.value };
        }
        catch (const std::bad_alloc&) {
            return { VM64Status::ResourceFailure, 0, 0 };
        }
        catch (const std::length_error&) {
            return { VM64Status::ResourceFailure, 0, 0 };
        }
    }

} // namespace runtime
