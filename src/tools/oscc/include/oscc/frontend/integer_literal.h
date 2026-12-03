#pragma once

#include <oscc/frontend/ast.h>
#include <bit>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <string>
#include <system_error>

namespace oscc::frontend {
    // Parse magnitude and choose the first representable LLP64 integer type.
    // No host long/unsigned long widths enter the calculation.
    inline bool parse_integer_literal(const std::string& text, int64_t& bits, Type& type) {
        size_t pos = 0;
        unsigned base = 10;
        if (text.size() >= 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
            base = 16;
            pos = 2;
        }
        else if (text.size() >= 2 && text[0] == '0' && (text[1] == 'b' || text[1] == 'B')) {
            base = 2;
            pos = 2;
        }
        else if (text.size() > 1 && text[0] == '0') {
            base = 8;
        }
        const size_t digit_start = pos;
        auto valid_digit = [&](char c) {
            if (c >= '0' && c <= '9') {
                return static_cast<unsigned>(c - '0') < base;
            }
            if (c >= 'a' && c <= 'f') {
                return base == 16;
            }
            if (c >= 'A' && c <= 'F') {
                return base == 16;
            }
            return false;
        };
        while (pos < text.size() && valid_digit(text[pos])) {
            ++pos;
        }
        if (pos == digit_start) {
            return false;
        }
        uint64_t value = 0;
        auto parsed =
            std::from_chars(text.data() + digit_start, text.data() + pos, value, static_cast<int>(base));
        if (parsed.ec != std::errc{} || parsed.ptr != text.data() + pos) {
            return false;
        }
        std::string suffix;
        for (; pos < text.size(); ++pos) {
            suffix += static_cast<char>(std::tolower(static_cast<unsigned char>(text[pos])));
        }
        bool uns = false;
        unsigned longs = 0;
        if (suffix == "u") {
            uns = true;
        }
        else if (suffix == "l") {
            longs = 1;
        }
        else if (suffix == "ll") {
            longs = 2;
        }
        else if (suffix == "ul" || suffix == "lu") {
            uns = true;
            longs = 1;
        }
        else if (suffix == "ull" || suffix == "llu") {
            uns = true;
            longs = 2;
        }
        else if (!suffix.empty()) {
            return false;
        }

        const bool decimal = base == 10;
        const bool fits_i32 = value <= INT32_MAX, fits_u32 = value <= UINT32_MAX,
                   fits_i64 = value <= INT64_MAX;
        TypeKind kind = TypeKind::INT;
        bool result_unsigned = false;
        if (longs == 2) {
            kind = TypeKind::LONG_LONG;
            result_unsigned = uns || (!decimal && !fits_i64);
            if (!result_unsigned && !fits_i64) {
                return false;
            }
        }
        else if (longs == 1) {
            if (uns && fits_u32) {
                kind = TypeKind::LONG;
                result_unsigned = true;
            }
            else if (!uns && fits_i32) {
                kind = TypeKind::LONG;
            }
            else if (!uns && !decimal && fits_u32) {
                kind = TypeKind::LONG;
                result_unsigned = true;
            }
            else {
                kind = TypeKind::LONG_LONG;
                result_unsigned = uns || (!decimal && !fits_i64);
                if (!result_unsigned && !fits_i64) {
                    return false;
                }
            }
        }
        else if (uns) {
            kind = fits_u32 ? TypeKind::INT : TypeKind::LONG_LONG;
            result_unsigned = true;
        }
        else if (fits_i32) {
            kind = TypeKind::INT;
        }
        else if (!decimal && fits_u32) {
            kind = TypeKind::INT;
            result_unsigned = true;
        }
        else {
            kind = TypeKind::LONG_LONG;
            result_unsigned = !decimal && !fits_i64;
            if (!result_unsigned && !fits_i64) {
                return false;
            }
        }
        type = Type{ kind, 0 };
        type.is_unsigned = result_unsigned;
        bits = std::bit_cast<int64_t>(value);
        return true;
    }
} // namespace oscc::frontend
