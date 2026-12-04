#include <oscc/target_model/data_model.h>
#include <oscc/target_model/aggregate_layout.h>
#include <runtime/linear_memory.h>

#include <cstddef>
#include <cstring>
#include <cstdint>
#include <array>
#include <iostream>
#include <limits>
#include <vector>

using oscc::target::ScalarKind;
using oscc::target::msvc_x64_scalar_layout;

static_assert(msvc_x64_scalar_layout(ScalarKind::CHAR).size == 1);
static_assert(msvc_x64_scalar_layout(ScalarKind::BOOL).size == 1);
static_assert(msvc_x64_scalar_layout(ScalarKind::SHORT).size == 2);
static_assert(msvc_x64_scalar_layout(ScalarKind::WCHAR).size == 2);
static_assert(msvc_x64_scalar_layout(ScalarKind::INT).size == 4);
static_assert(msvc_x64_scalar_layout(ScalarKind::LONG).size == 4);
static_assert(msvc_x64_scalar_layout(ScalarKind::LONG_LONG).size == 8);
static_assert(msvc_x64_scalar_layout(ScalarKind::FLOAT).size == 4);
static_assert(msvc_x64_scalar_layout(ScalarKind::DOUBLE).size == 8);
static_assert(msvc_x64_scalar_layout(ScalarKind::LONG_DOUBLE).size == 8);
static_assert(msvc_x64_scalar_layout(ScalarKind::POINTER).size == 8);
static_assert(msvc_x64_scalar_layout(ScalarKind::POINTER).alignment == 8);

#ifdef _MSC_VER
// Under the supported MSVC x64 default options, verify every modeled scalar
// size and alignment against the actual compiler, not the Linux host ABI.
#if !defined(_M_X64)
#error This MSVC target oracle must be built for x64
#endif
static_assert(sizeof(char) == msvc_x64_scalar_layout(ScalarKind::CHAR).size);
static_assert(alignof(char) == msvc_x64_scalar_layout(ScalarKind::CHAR).alignment);
static_assert(std::numeric_limits<char>::is_signed);
static_assert(sizeof(bool) == msvc_x64_scalar_layout(ScalarKind::BOOL).size);
static_assert(alignof(bool) == msvc_x64_scalar_layout(ScalarKind::BOOL).alignment);
static_assert(sizeof(short) == msvc_x64_scalar_layout(ScalarKind::SHORT).size);
static_assert(alignof(short) == msvc_x64_scalar_layout(ScalarKind::SHORT).alignment);
static_assert(sizeof(int) == msvc_x64_scalar_layout(ScalarKind::INT).size);
static_assert(alignof(int) == msvc_x64_scalar_layout(ScalarKind::INT).alignment);
static_assert(sizeof(float) == msvc_x64_scalar_layout(ScalarKind::FLOAT).size);
static_assert(alignof(float) == msvc_x64_scalar_layout(ScalarKind::FLOAT).alignment);
static_assert(sizeof(double) == msvc_x64_scalar_layout(ScalarKind::DOUBLE).size);
static_assert(alignof(void*) == msvc_x64_scalar_layout(ScalarKind::POINTER).alignment);
static_assert(alignof(long long) == msvc_x64_scalar_layout(ScalarKind::LONG_LONG).alignment);
static_assert(sizeof(long) == msvc_x64_scalar_layout(ScalarKind::LONG).size);
static_assert(alignof(long) == msvc_x64_scalar_layout(ScalarKind::LONG).alignment);
static_assert(sizeof(void*) == msvc_x64_scalar_layout(ScalarKind::POINTER).size);
static_assert(sizeof(long long) == msvc_x64_scalar_layout(ScalarKind::LONG_LONG).size);
static_assert(sizeof(long double) == msvc_x64_scalar_layout(ScalarKind::LONG_DOUBLE).size);
static_assert(alignof(long double) == msvc_x64_scalar_layout(ScalarKind::LONG_DOUBLE).alignment);
static_assert(sizeof(wchar_t) == msvc_x64_scalar_layout(ScalarKind::WCHAR).size);
static_assert(alignof(wchar_t) == msvc_x64_scalar_layout(ScalarKind::WCHAR).alignment);
enum class TargetOracleEnum {
    Value
};
static_assert(sizeof(TargetOracleEnum) == msvc_x64_scalar_layout(ScalarKind::ENUM).size);
static_assert(alignof(TargetOracleEnum) == msvc_x64_scalar_layout(ScalarKind::ENUM).alignment);
static_assert(sizeof(size_t) == msvc_x64_scalar_layout(ScalarKind::POINTER).size);
static_assert(alignof(double) == msvc_x64_scalar_layout(ScalarKind::DOUBLE).alignment);
#endif

#ifdef _MSC_VER
union NativeBitFieldUnion {
    unsigned int a : 4;
};

struct NativeBitFieldLayout {
    unsigned int a : 3;
    unsigned int b : 5;
    unsigned int : 0;
    unsigned int c : 4;
    unsigned short d : 6;
    char end;
};

struct NativeDefaultLayout {
    char a;
    int b;
    short c;
};
struct NativeNestedLayout {
    char a;
    NativeDefaultLayout b;
    int c[3];
};
struct NativeLongPointerLayout {
    char a;
    long b;
    void* c;
};
union NativeUnionLayout {
    char a[3];
    long long b;
    short c;
};
#pragma pack(push, 1)
struct NativePack1Layout {
    char a;
    int b;
    short c;
};
#pragma pack(pop)
#pragma pack(push, 2)
struct NativePack2Layout {
    char a;
    int b;
    double c;
};
#pragma pack(pop)
#endif

int main() {
    using namespace runtime::linear_memory;
    using namespace oscc::frontend;
    uint32_t size = 0;
    ScalarKind kind{};
    Type pointer{ TypeKind::INT, 1 };
    Type function_pointer{ TypeKind::FUNCTION_POINTER, 0 };
    Type integer{ TypeKind::LONG, 0 };
    Type aggregate{ TypeKind::STRUCT, 0 };
    if (!oscc::target::scalar_kind(pointer, kind) || kind != ScalarKind::POINTER ||
        msvc_x64_scalar_layout(kind).size != 8 || !oscc::target::current_scalar_size(pointer, size) ||
        size != 8 || !oscc::target::current_scalar_size(function_pointer, size) || size != 8 ||
        !oscc::target::current_scalar_size(integer, size) || size != 4 ||
        oscc::target::current_scalar_size(aggregate, size)) {
        std::cerr << "type model mismatch\n";
        return 1;
    }

    using oscc::target::AggregateKind;
    using oscc::target::AggregateLayout;
    using oscc::target::AggregateMemberLayout;
    using oscc::target::layout_aggregate;
    const std::array<AggregateMemberLayout, 3> ordinary = { { { 1, 1 }, { 4, 4 }, { 2, 2 } } };
    AggregateLayout layout;
    if (!layout_aggregate(ordinary, AggregateKind::Structure, layout) || layout.size != 12 ||
        layout.alignment != 4 || layout.offsets != std::vector<uint64_t>{ 0, 4, 8 }) {
        std::cerr << "default structure layout mismatch\n";
        return 1;
    }
#ifdef _MSC_VER
    if (layout.size != sizeof(NativeDefaultLayout) || layout.alignment != alignof(NativeDefaultLayout) ||
        layout.offsets != std::vector<uint64_t>{ offsetof(NativeDefaultLayout, a),
                                                 offsetof(NativeDefaultLayout, b),
                                                 offsetof(NativeDefaultLayout, c) }) {
        std::cerr << "MSVC default structure oracle mismatch\n";
        return 1;
    }
#endif
    const AggregateMemberLayout nested_member{ layout.size, layout.alignment };
    const std::array<AggregateMemberLayout, 3> nested = { { { 1, 1 }, nested_member, { 12, 4 } } };
    if (!layout_aggregate(nested, AggregateKind::Structure, layout) || layout.size != 28 ||
        layout.alignment != 4 || layout.offsets != std::vector<uint64_t>{ 0, 4, 16 }) {
        std::cerr << "nested and array field layout mismatch\n";
        return 1;
    }
#ifdef _MSC_VER
    if (layout.size != sizeof(NativeNestedLayout) || layout.alignment != alignof(NativeNestedLayout) ||
        layout.offsets != std::vector<uint64_t>{ offsetof(NativeNestedLayout, a),
                                                 offsetof(NativeNestedLayout, b),
                                                 offsetof(NativeNestedLayout, c) }) {
        std::cerr << "MSVC nested structure oracle mismatch\n";
        return 1;
    }
#endif
    if (!layout_aggregate(ordinary, AggregateKind::Structure, layout, 1) || layout.size != 7 ||
        layout.alignment != 1 || layout.offsets != std::vector<uint64_t>{ 0, 1, 5 }) {
        std::cerr << "pack 1 structure layout mismatch\n";
        return 1;
    }
#ifdef _MSC_VER
    if (layout.size != sizeof(NativePack1Layout) || layout.alignment != alignof(NativePack1Layout) ||
        layout.offsets != std::vector<uint64_t>{ offsetof(NativePack1Layout, a),
                                                 offsetof(NativePack1Layout, b),
                                                 offsetof(NativePack1Layout, c) }) {
        std::cerr << "MSVC pack 1 oracle mismatch\n";
        return 1;
    }
#endif
    const std::array<AggregateMemberLayout, 3> packed = { { { 1, 1 }, { 4, 4 }, { 8, 8 } } };
    if (!layout_aggregate(packed, AggregateKind::Structure, layout, 2) || layout.size != 14 ||
        layout.alignment != 2 || layout.offsets != std::vector<uint64_t>{ 0, 2, 6 }) {
        std::cerr << "pack 2 structure layout mismatch\n";
        return 1;
    }
#ifdef _MSC_VER
    if (layout.size != sizeof(NativePack2Layout) || layout.alignment != alignof(NativePack2Layout) ||
        layout.offsets != std::vector<uint64_t>{ offsetof(NativePack2Layout, a),
                                                 offsetof(NativePack2Layout, b),
                                                 offsetof(NativePack2Layout, c) }) {
        std::cerr << "MSVC pack 2 oracle mismatch\n";
        return 1;
    }
#endif
    if (!layout_aggregate(packed, AggregateKind::Structure, layout, 4) || layout.size != 16 ||
        layout.alignment != 4 || layout.offsets != std::vector<uint64_t>{ 0, 4, 8 }) {
        std::cerr << "pack 4 structure layout mismatch\n";
        return 1;
    }
    if (!layout_aggregate(packed, AggregateKind::Structure, layout, 16) || layout.size != 16 ||
        layout.alignment != 8 || layout.offsets != std::vector<uint64_t>{ 0, 4, 8 }) {
        std::cerr << "pack 16 structure layout mismatch\n";
        return 1;
    }
    const std::array<AggregateMemberLayout, 3> union_members = { { { 3, 1 }, { 8, 8 }, { 2, 2 } } };
    if (!layout_aggregate(union_members, AggregateKind::Union, layout) || layout.size != 8 ||
        layout.alignment != 8 || layout.offsets != std::vector<uint64_t>{ 0, 0, 0 }) {
        std::cerr << "union layout mismatch\n";
        return 1;
    }
#ifdef _MSC_VER
    if (layout.size != sizeof(NativeUnionLayout) || layout.alignment != alignof(NativeUnionLayout) ||
        layout.offsets != std::vector<uint64_t>{ offsetof(NativeUnionLayout, a),
                                                 offsetof(NativeUnionLayout, b),
                                                 offsetof(NativeUnionLayout, c) }) {
        std::cerr << "MSVC union oracle mismatch\n";
        return 1;
    }
    const std::array<AggregateMemberLayout, 3> long_pointer = { { { 1, 1 }, { 4, 4 }, { 8, 8 } } };
    if (!layout_aggregate(long_pointer, AggregateKind::Structure, layout) ||
        layout.size != sizeof(NativeLongPointerLayout) ||
        layout.alignment != alignof(NativeLongPointerLayout) ||
        layout.offsets != std::vector<uint64_t>{ offsetof(NativeLongPointerLayout, a),
                                                 offsetof(NativeLongPointerLayout, b),
                                                 offsetof(NativeLongPointerLayout, c) }) {
        std::cerr << "MSVC LLP64 structure oracle mismatch\n";
        return 1;
    }
#endif
    if (!layout_aggregate(union_members, AggregateKind::Union, layout, 1) || layout.size != 8 ||
        layout.alignment != 1 || layout.offsets != std::vector<uint64_t>{ 0, 0, 0 }) {
        std::cerr << "packed union layout mismatch\n";
        return 1;
    }
    const std::array<AggregateMemberLayout, 6> bitfields = {{
        { 4, 4, 3 }, { 4, 4, 5 }, { 4, 4, 0 }, { 4, 4, 4 }, { 2, 2, 6 }, { 1, 1 }
    }};
    if (!layout_aggregate(bitfields, AggregateKind::Structure, layout) || layout.size != 12 ||
        layout.alignment != 4 || layout.offsets != std::vector<uint64_t>{ 0, 0, 4, 4, 8, 10 } ||
        layout.bit_offsets != std::vector<uint32_t>{ 0, 3, 0, 0, 0, 0 }) {
        std::cerr << "bit-field storage-unit layout mismatch\n";
        return 1;
    }
#ifdef _MSC_VER
    if (layout.size != sizeof(NativeBitFieldLayout) ||
        layout.alignment != alignof(NativeBitFieldLayout) ||
        layout.offsets.back() != offsetof(NativeBitFieldLayout, end)) {
        std::cerr << "MSVC bit-field structure oracle mismatch\n";
        return 1;
    }
    NativeBitFieldLayout native_bits{};
    native_bits.a = 5;
    native_bits.b = 17;
    uint8_t native_bytes[sizeof(native_bits)]{};
    std::memcpy(native_bytes, &native_bits, sizeof(native_bits));
    if (native_bytes[0] != (5 | (17 << 3))) {
        std::cerr << "MSVC bit-field bit order oracle mismatch\n";
        return 1;
    }
#endif
    const std::array<AggregateMemberLayout, 1> bit_union = {{ { 4, 4, 4 } }};
    if (!layout_aggregate(bit_union, AggregateKind::Union, layout) || layout.size != 4 ||
        layout.alignment != 1 || layout.offsets != std::vector<uint64_t>{ 0 } ||
        layout.bit_offsets != std::vector<uint32_t>{ 0 }) {
        std::cerr << "union bit-field layout mismatch\n";
        return 1;
    }
#ifdef _MSC_VER
    if (layout.size != sizeof(NativeBitFieldUnion) || layout.alignment != alignof(NativeBitFieldUnion)) {
        std::cerr << "MSVC bit-field union oracle mismatch\n";
        return 1;
    }
#endif
    const std::array<AggregateMemberLayout, 3> zero_separator = {{
        { 4, 4, 0 }, { 1, 1 }, { 4, 4, 0 }
    }};
    if (!layout_aggregate(zero_separator, AggregateKind::Structure, layout) || layout.size != 1 ||
        layout.alignment != 1) {
        std::cerr << "ignored zero-width separator mismatch\n";
        return 1;
    }
    const std::array<AggregateMemberLayout, 1> bad_width = {{ { 1, 1, 9 } }};
    AggregateLayout invalid_width;
    if (layout_aggregate(bad_width, AggregateKind::Structure, invalid_width)) {
        std::cerr << "oversized bit-field accepted\n";
        return 1;
    }
    AggregateLayout sentinel{ 77, 2, { 13 } };
    const auto unchanged = [&]() {
        return sentinel.size == 77 && sentinel.alignment == 2 &&
               sentinel.offsets == std::vector<uint64_t>{ 13 };
    };
    const std::array<AggregateMemberLayout, 1> zero_size = { { { 0, 1 } } };
    const std::array<AggregateMemberLayout, 1> bad_alignment = { { { 1, 3 } } };
    const std::array<AggregateMemberLayout, 1> zero_alignment = { { { 1, 0 } } };
    const std::array<AggregateMemberLayout, 2> addition_overflow = { { { UINT64_MAX, 1 }, { 1, 1 } } };
    const std::array<AggregateMemberLayout, 2> padding_overflow = { { { UINT64_MAX, 1 }, { 1, 8 } } };
    const std::array<AggregateMemberLayout, 1> final_padding_overflow = { { { UINT64_MAX, 8 } } };
    if (layout_aggregate({}, AggregateKind::Structure, sentinel) || !unchanged() ||
        layout_aggregate(ordinary, AggregateKind::Structure, sentinel, 0) || !unchanged() ||
        layout_aggregate(ordinary, AggregateKind::Structure, sentinel, 3) || !unchanged() ||
        layout_aggregate(ordinary, AggregateKind::Structure, sentinel, 32) || !unchanged() ||
        layout_aggregate(ordinary, static_cast<AggregateKind>(99), sentinel) || !unchanged() ||
        layout_aggregate(zero_size, AggregateKind::Structure, sentinel) || !unchanged() ||
        layout_aggregate(bad_alignment, AggregateKind::Structure, sentinel) || !unchanged() ||
        layout_aggregate(zero_alignment, AggregateKind::Structure, sentinel) || !unchanged() ||
        layout_aggregate(addition_overflow, AggregateKind::Structure, sentinel) || !unchanged() ||
        layout_aggregate(padding_overflow, AggregateKind::Structure, sentinel) || !unchanged() ||
        layout_aggregate(final_padding_overflow, AggregateKind::Structure, sentinel) || !unchanged() ||
        layout_aggregate(final_padding_overflow, AggregateKind::Union, sentinel) || !unchanged()) {
        std::cerr << "invalid or overflowing aggregate layout accepted\n";
        return 1;
    }

    uint8_t bytes[24]{};
    uint64_t value = 0;
    constexpr uint64_t pattern = 0xfedcba9876543210ULL;
    if (!write_le(bytes, sizeof(bytes), 3, 8, pattern) || !read_le(bytes, sizeof(bytes), 3, 8, value) ||
        value != pattern || bytes[3] != 0x10 || bytes[10] != 0xfe ||
        !read_le(bytes, sizeof(bytes), 3, 4, value) || value != 0x76543210ULL ||
        !contains(bytes, sizeof(bytes), 0, sizeof(bytes))) {
        std::cerr << "64-bit read/write failed\n";
        return 1;
    }

    // Range checks can represent an address above 4 GiB without narrowing.
    // This is only arithmetic validation: no memory is dereferenced here.
    if (std::numeric_limits<size_t>::max() >= 0x100000007ULL &&
        !contains(bytes, 0x100000008ULL, 0x100000000ULL, 8)) {
        std::cerr << "64-bit address was truncated\n";
        return 1;
    }

    value = 0xfeed;
    if (read_le(bytes, sizeof(bytes), 20, 8, value) || value != 0xfeed ||
        write_le(bytes, sizeof(bytes), std::numeric_limits<uint64_t>::max() - 3, 8, pattern) ||
        read_le(bytes, sizeof(bytes), 0, 0, value) || read_le(bytes, sizeof(bytes), 0, 9, value) ||
        contains(nullptr, sizeof(bytes), 0, 8) || contains(bytes, sizeof(bytes), 0x100000000ULL, 8) ||
        contains(bytes, sizeof(bytes), 1, std::numeric_limits<uint64_t>::max())) {
        std::cerr << "invalid 64-bit memory access accepted\n";
        return 1;
    }
#ifdef _MSC_VER
    std::cout << "MSVC x64 scalar and aggregate layout oracle passed\n";
#endif
    std::cout << "LLP64 scalar and aggregate models and 64-bit memory checks passed\n";
    return 0;
}
