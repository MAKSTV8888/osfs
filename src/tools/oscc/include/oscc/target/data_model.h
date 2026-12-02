#pragma once

#include <oscc/frontend/ast.h>

#include <cstdint>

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
        case ScalarKind::BOOL: return { 1, 1 };
        case ScalarKind::SHORT:
        case ScalarKind::WCHAR: return { 2, 2 };
        case ScalarKind::INT:
        case ScalarKind::LONG:
        case ScalarKind::FLOAT:
        case ScalarKind::ENUM: return { 4, 4 };
        case ScalarKind::LONG_LONG:
        case ScalarKind::DOUBLE:
        case ScalarKind::LONG_DOUBLE:
        case ScalarKind::POINTER: return { 8, 8 };
        }
        return { 0, 0 };
    }

    // Currently representable frontend scalars. Long long, double and wchar
    // still need parser/type-system work; aggregate layout is not a scalar.
    inline bool scalar_kind(const frontend::Type& type, ScalarKind& result) {
        if (type.pointer_depth > 0 || type.kind == frontend::TypeKind::FUNCTION_POINTER) {
            result = ScalarKind::POINTER;
            return true;
        }
        switch (type.kind) {
        case frontend::TypeKind::CHAR: result = ScalarKind::CHAR; return true;
        case frontend::TypeKind::BOOL: result = ScalarKind::BOOL; return true;
        case frontend::TypeKind::SHORT: result = ScalarKind::SHORT; return true;
        case frontend::TypeKind::INT: result = ScalarKind::INT; return true;
        case frontend::TypeKind::LONG: result = ScalarKind::LONG; return true;
        case frontend::TypeKind::FLOAT: result = ScalarKind::FLOAT; return true;
        case frontend::TypeKind::ENUM: result = ScalarKind::ENUM; return true;
        default: return false;
        }
    }

    // Transitional OSVM v2 size model, used until the compiler and both VM
    // backends move together. This is not the target ABI or a product mode.
    inline bool current_scalar_size(const frontend::Type& type, uint32_t& size) {
        ScalarKind kind{};
        if (!scalar_kind(type, kind)) return false;
        size = kind == ScalarKind::POINTER ? 4 : msvc_x64_scalar_layout(kind).size;
        return true;
    }

} // namespace oscc::target
