#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

namespace oscc::target {

    // Target object properties, supplied by the caller rather than sizeof on
    // the host. Array size must already include all elements. This prototype
    // does not represent bit-fields, flexible arrays or explicit alignas.
    struct AggregateMemberLayout {
        uint64_t size;
        uint64_t alignment;
    };

    enum class AggregateKind {
        Structure,
        Union
    };

    struct AggregateLayout {
        uint64_t size = 0;
        uint64_t alignment = 0;
        std::vector<uint64_t> offsets;
    };

    // Compute non-empty C-like struct/union layout using an MSVC-style maximum
    // member alignment (default packing 8). The caller must provide valid,
    // complete member types. Output is unchanged on invalid input or overflow;
    // allocation failure may throw. This is not yet wired into the compiler.
    inline bool layout_aggregate(
        std::span<const AggregateMemberLayout> members,
        AggregateKind kind,
        AggregateLayout& output,
        uint64_t packing = 8
    ) {
        const auto power_of_two = [](uint64_t value) {
            return value != 0 && (value & (value - 1)) == 0;
        };
        const auto align_up = [](uint64_t value, uint64_t alignment, uint64_t& result) {
            const uint64_t mask = alignment - 1;
            const uint64_t padding = (alignment - (value & mask)) & mask;
            if (value > std::numeric_limits<uint64_t>::max() - padding) {
                return false;
            }
            result = value + padding;
            return true;
        };
        if (members.empty() || (kind != AggregateKind::Structure && kind != AggregateKind::Union) ||
            !power_of_two(packing) || packing > 16) {
            return false;
        }

        AggregateLayout result;
        result.alignment = 1;
        result.offsets.reserve(members.size());
        for (const auto& member : members) {
            if (member.size == 0 || !power_of_two(member.alignment)) {
                return false;
            }
            const uint64_t alignment = std::min(member.alignment, packing);
            result.alignment = std::max(result.alignment, alignment);
            if (kind == AggregateKind::Union) {
                result.offsets.push_back(0);
                result.size = std::max(result.size, member.size);
                continue;
            }
            uint64_t offset = 0;
            if (!align_up(result.size, alignment, offset) ||
                member.size > std::numeric_limits<uint64_t>::max() - offset) {
                return false;
            }
            result.offsets.push_back(offset);
            result.size = offset + member.size;
        }
        if (!align_up(result.size, result.alignment, result.size)) {
            return false;
        }
        output = std::move(result);
        return true;
    }

} // namespace oscc::target
