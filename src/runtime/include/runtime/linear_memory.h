#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

namespace runtime::linear_memory {

    // Guest addresses and lengths are 64-bit, independent of host long size.
    // Validate by subtraction so address + width cannot wrap around.
    inline bool contains(const uint8_t* base, uint64_t length, uint64_t address, uint64_t width) {
        if (!base || address > length || width > length - address) {
            return false;
        }
        const uint64_t host_max = std::numeric_limits<size_t>::max();
        return address <= host_max && (width == 0 || width - 1 <= host_max - address);
    }

    inline bool read_le(
        const uint8_t* base, uint64_t length, uint64_t address, uint32_t width, uint64_t& value
    ) {
        if (width == 0 || width > 8 || !contains(base, length, address, width)) {
            return false;
        }
        uint64_t result = 0;
        for (uint32_t i = 0; i < width; ++i) {
            result |= static_cast<uint64_t>(base[static_cast<size_t>(address) + i]) << (8 * i);
        }
        value = result;
        return true;
    }

    inline bool write_le(uint8_t* base, uint64_t length, uint64_t address, uint32_t width, uint64_t value) {
        if (width == 0 || width > 8 || !contains(base, length, address, width)) {
            return false;
        }
        for (uint32_t i = 0; i < width; ++i) {
            base[static_cast<size_t>(address) + i] = static_cast<uint8_t>(value >> (8 * i));
        }
        return true;
    }

} // namespace runtime::linear_memory
