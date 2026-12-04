#pragma once

#include <oscc/frontend/ast.h>

#include <cstdint>
#include <utility>

namespace oscc::target {

    // Target properties are explicit: they must not depend on the compiler
    // used to build oscc (e.g. sizeof(long) differs on Linux and Windows).
    struct ScalarLayout {
        uint32_t size;
        uint32_t alignment;
    };

    enum class ScalarKind {
        CHAR,
        BOOL,
        SHORT,
        INT,
        LONG,
        LONG_LONG,
        FLOAT,
        DOUBLE,
        LONG_DOUBLE,
        WCHAR,
        POINTER,
        ENUM
    };

    // MSVC x64 defaults. Aggregate layout and custom packing are separate.
    constexpr ScalarLayout msvc_x64_scalar_layout(ScalarKind kind) {
        switch (kind) {
        case ScalarKind::CHAR:
        case ScalarKind::BOOL:
            return { 1, 1 };
        case ScalarKind::SHORT:
        case ScalarKind::WCHAR:
            return { 2, 2 };
        case ScalarKind::INT:
        case ScalarKind::LONG:
        case ScalarKind::FLOAT:
        case ScalarKind::ENUM:
            return { 4, 4 };
        case ScalarKind::LONG_LONG:
        case ScalarKind::DOUBLE:
        case ScalarKind::LONG_DOUBLE:
        case ScalarKind::POINTER:
            return { 8, 8 };
        }
        return { 0, 0 };
    }

    // Aggregate layout is separate; wchar is not yet represented in the frontend.
    inline bool scalar_kind(const frontend::Type& type, ScalarKind& result) {
        if (type.pointer_depth > 0 || type.kind == frontend::TypeKind::FUNCTION_POINTER) {
            result = ScalarKind::POINTER;
            return true;
        }
        switch (type.kind) {
        case frontend::TypeKind::CHAR:
            result = ScalarKind::CHAR;
            return true;
        case frontend::TypeKind::BOOL:
            result = ScalarKind::BOOL;
            return true;
        case frontend::TypeKind::SHORT:
            result = ScalarKind::SHORT;
            return true;
        case frontend::TypeKind::INT:
            result = ScalarKind::INT;
            return true;
        case frontend::TypeKind::LONG:
            result = ScalarKind::LONG;
            return true;
        case frontend::TypeKind::LONG_LONG:
            result = ScalarKind::LONG_LONG;
            return true;
        case frontend::TypeKind::FLOAT:
            result = ScalarKind::FLOAT;
            return true;
        case frontend::TypeKind::DOUBLE:
            result = ScalarKind::DOUBLE;
            return true;
        case frontend::TypeKind::ENUM:
            result = ScalarKind::ENUM;
            return true;
        default:
            return false;
        }
    }

    // Integer promotions and usual arithmetic conversions for LLP64 scalar
    // integers. The caller must exclude pointers, floating types and scoped enums.
    inline frontend::Type promote_integer(frontend::Type type) {
        using frontend::TypeKind;
        if (type.kind == TypeKind::BOOL || type.kind == TypeKind::CHAR || type.kind == TypeKind::SHORT ||
            type.kind == TypeKind::ENUM ||
            (type.kind == TypeKind::INT && type.bit_field_width > 0 && type.bit_field_width < 32)) {
            return frontend::Type{ TypeKind::INT, 0 };
        }
        return type;
    }

    inline frontend::Type common_integer_type(frontend::Type left, frontend::Type right) {
        using frontend::TypeKind;
        left = promote_integer(left);
        right = promote_integer(right);
        const auto rank = [](TypeKind kind) {
            return kind == TypeKind::LONG_LONG ? 3 : kind == TypeKind::LONG ? 2 : 1;
        };
        if (rank(left.kind) < rank(right.kind)) {
            std::swap(left, right);
        }
        frontend::Type result{ left.kind, 0 };
        if (left.is_unsigned == right.is_unsigned) {
            result.is_unsigned = left.is_unsigned;
        }
        else if (left.is_unsigned) {
            result.is_unsigned = true;
        }
        else if (rank(left.kind) == rank(right.kind) || left.kind != TypeKind::LONG_LONG) {
            result.is_unsigned = true;
        }
        return result;
    }

    // Scalar storage model used by the current compiler (aggregate layout is separate).
    inline bool current_scalar_size(const frontend::Type& type, uint32_t& size) {
        ScalarKind kind{};
        if (!scalar_kind(type, kind)) {
            return false;
        }
        size = msvc_x64_scalar_layout(kind).size;
        return true;
    }

} // namespace oscc::target
