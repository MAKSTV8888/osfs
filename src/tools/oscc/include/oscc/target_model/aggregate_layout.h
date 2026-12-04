#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

namespace oscc::target {

    // Target object properties, supplied by the caller rather than sizeof on
    // the host. Array size must already include all elements. A bit width of
    // -1 denotes an ordinary member; zero denotes an unnamed separator.
    struct AggregateMemberLayout {
        uint64_t size;
        uint64_t alignment;
        int32_t bit_width = -1;
        bool flexible = false;
    };

    enum class AggregateKind {
        Structure,
        Union
    };

    struct AggregateLayout {
        uint64_t size = 0;
        uint64_t alignment = 0;
        std::vector<uint64_t> offsets;
        std::vector<uint32_t> bit_offsets;
    };

    // Compute non-empty C-like struct/union layout using an MSVC-style maximum
    // member alignment (default packing 8). The caller must provide valid,
    // complete member types. Output is unchanged on invalid input or overflow;
    // allocation failure may throw. Bit-fields use little-endian MSVC-style
    // storage units; callers must validate member types and unnamed separators.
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
        result.bit_offsets.reserve(members.size());
        uint64_t unit_offset = 0;
        uint64_t unit_size = 0;
        uint32_t used_bits = 0;
        bool previous_bit_field = false;
        for (size_t index = 0; index < members.size(); ++index) {
            const auto& member = members[index];
            if ((member.size == 0 && !member.flexible) ||
                (member.flexible && (member.size != 0 || member.bit_width != -1 ||
                    kind != AggregateKind::Structure || index == 0 || index + 1 != members.size())) ||
                !power_of_two(member.alignment) || member.bit_width < -1 ||
                (member.bit_width >= 0 &&
                 (member.size > 8 || static_cast<uint64_t>(member.bit_width) > member.size * 8))) {
                return false;
            }
            const uint64_t alignment = std::min(member.alignment, packing);
            if (member.bit_width == 0) {
                if (kind == AggregateKind::Structure && previous_bit_field) {
                    result.alignment = std::max(result.alignment, alignment);
                    if (!align_up(result.size, alignment, result.size)) return false;
                }
                result.offsets.push_back(result.size);
                result.bit_offsets.push_back(0);
                unit_size = 0;
                used_bits = 0;
                previous_bit_field = false;
                continue;
            }
            if (kind == AggregateKind::Union) {
                result.offsets.push_back(0);
                result.bit_offsets.push_back(0);
                result.size = std::max(result.size, member.size);
                if (member.bit_width < 0) result.alignment = std::max(result.alignment, alignment);
                continue;
            }
            result.alignment = std::max(result.alignment, alignment);
            if (member.bit_width > 0) {
                const uint32_t width = static_cast<uint32_t>(member.bit_width);
                if (!previous_bit_field || unit_size != member.size || used_bits + width > member.size * 8) {
                    if (!align_up(result.size, alignment, unit_offset) ||
                        member.size > std::numeric_limits<uint64_t>::max() - unit_offset) return false;
                    result.size = unit_offset + member.size;
                    unit_size = member.size;
                    used_bits = 0;
                }
                result.offsets.push_back(unit_offset);
                result.bit_offsets.push_back(used_bits);
                used_bits += width;
                previous_bit_field = true;
                continue;
            }
            uint64_t offset = 0;
            if (!align_up(result.size, alignment, offset) ||
                member.size > std::numeric_limits<uint64_t>::max() - offset) {
                return false;
            }
            result.offsets.push_back(offset);
            result.bit_offsets.push_back(0);
            result.size = offset + member.size;
            unit_size = 0;
            used_bits = 0;
            previous_bit_field = false;
        }
        if (!align_up(result.size, result.alignment, result.size)) {
            return false;
        }
        output = std::move(result);
        return true;
    }

} // namespace oscc::target
