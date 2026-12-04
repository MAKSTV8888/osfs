#pragma once

#include <oscc/frontend/ast.h>

#include <cstdint>
#include <limits>
#include <string_view>
#include <vector>

namespace oscc::codegen {
    namespace detail {
        // Parse only the deterministic ABI description emitted by ObjectWriter.
        // Bounds checks are important: these strings come from object files.
        struct AbiReader {
            std::string_view text;
            size_t pos = 0;

            bool take(char c) {
                if (pos >= text.size() || text[pos] != c) return false;
                ++pos;
                return true;
            }
            bool peek(char c) const { return pos < text.size() && text[pos] == c; }
            bool number(uint64_t& out) {
                if (pos >= text.size() || text[pos] < '0' || text[pos] > '9') return false;
                out = 0;
                do {
                    const uint64_t digit = static_cast<uint64_t>(text[pos++] - '0');
                    if (out > (std::numeric_limits<uint64_t>::max() - digit) / 10) return false;
                    out = out * 10 + digit;
                } while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9');
                return take(':');
            }
            bool name(std::string_view& out) {
                uint64_t size = 0;
                if (!number(size) || size > text.size() - pos) return false;
                out = text.substr(pos, static_cast<size_t>(size));
                pos += static_cast<size_t>(size);
                return true;
            }
        };

        inline bool equal_number(AbiReader& a, AbiReader& b) {
            uint64_t x = 0, y = 0;
            return a.number(x) && b.number(y) && x == y;
        }
        inline bool equal_name(AbiReader& a, AbiReader& b) {
            std::string_view x, y;
            return a.name(x) && b.name(y) && x == y;
        }
        inline bool equal_flag(AbiReader& a, AbiReader& b, char flag) {
            const bool x = a.peek(flag), y = b.peek(flag);
            if (x != y) return false;
            return !x || (a.take(flag) && b.take(flag));
        }

        inline bool compatible_type(AbiReader& a, AbiReader& b, unsigned depth) {
            using frontend::TypeKind;
            if (depth > 128 || !a.take('T') || !b.take('T')) return false;
            uint64_t kind = 0, other_kind = 0, pointers = 0, other_pointers = 0;
            uint64_t before = 0, other_before = 0, count = 0, other_count = 0;
            if (!a.number(kind) || !b.number(other_kind) || kind != other_kind ||
                kind > static_cast<uint64_t>(TypeKind::FUNCTION_POINTER) ||
                !a.number(pointers) || !b.number(other_pointers) || pointers != other_pointers ||
                !a.number(before) || !b.number(other_before) || before != other_before || before > pointers ||
                !a.number(count) || !b.number(other_count) || count != other_count ||
                count > a.text.size() - a.pos || count > b.text.size() - b.pos ||
                pointers > a.text.size() || pointers > b.text.size() || count > 4096 || pointers > 4096) return false;
            std::vector<uint64_t> x(static_cast<size_t>(count)), y(static_cast<size_t>(count));
            for (size_t i = 0; i < x.size(); ++i)
                if (!a.number(x[i]) || !b.number(y[i])) return false;
            std::vector<uint64_t> gaps_x(x.size(), 0), gaps_y(x.size(), 0);
            if (a.take('G')) {
                for (size_t i = 0; i + 1 < x.size(); ++i) if (!a.number(gaps_x[i])) return false;
            }
            if (b.take('G')) {
                for (size_t i = 0; i + 1 < y.size(); ++i) if (!b.number(gaps_y[i])) return false;
            }
            if (gaps_x != gaps_y) return false;
            for (size_t i = 0; i < x.size(); ++i) {
                const bool behind_pointer = i == 0 ? before != 0 : gaps_x[i - 1] != 0;
                if (x[i] != y[i] && ((x[i] && y[i]) || !behind_pointer)) return false;
            }
            // Signedness and qualifiers, then the deeper pointer qualifiers.
            for (unsigned i = 0; i < 5; ++i) {
                uint64_t q = 0, r = 0;
                if (!a.number(q) || !b.number(r) || q != r || q > 1) return false;
            }
            for (uint64_t i = 1; i < pointers; ++i)
                if (!equal_number(a, b) || !equal_number(a, b)) return false;
            if (!equal_name(a, b)) return false;
            if (kind == static_cast<uint64_t>(TypeKind::FUNCTION_POINTER)) {
                if (!compatible_type(a, b, depth + 1) || !equal_flag(a, b, 'V')) return false;
                uint64_t params = 0, other_params = 0;
                if (!a.number(params) || !b.number(other_params) || params != other_params ||
                    params > a.text.size() - a.pos || params > b.text.size() - b.pos || params > 4096) return false;
                for (uint64_t i = 0; i < params; ++i)
                    if (!compatible_type(a, b, depth + 1)) return false;
            }
            if (!pointers && (kind == static_cast<uint64_t>(TypeKind::STRUCT) ||
                              kind == static_cast<uint64_t>(TypeKind::UNION))) {
                const bool pack_a = a.take('P'), pack_b = b.take('P');
                if (pack_a != pack_b || (pack_a && !equal_number(a, b))) return false;
                uint64_t fields = 0, other_fields = 0;
                if (!a.number(fields) || !b.number(other_fields) || fields != other_fields ||
                    fields > a.text.size() - a.pos || fields > b.text.size() - b.pos || fields > 4096) return false;
                for (uint64_t i = 0; i < fields; ++i) {
                    if (!equal_name(a, b) || !equal_number(a, b) || !equal_flag(a, b, 'F')) return false;
                    const bool bit_a = a.take('B'), bit_b = b.take('B');
                    if (bit_a != bit_b || (bit_a && !equal_number(a, b)) ||
                        !compatible_type(a, b, depth + 1)) return false;
                }
            }
            return true;
        }
    } // namespace detail

    inline bool compatible_abi_signatures(std::string_view first, std::string_view second) {
        if (first == second) return true; // preserves existing exact-signature behavior
        if (first.size() > 1024 * 1024 || second.size() > 1024 * 1024) return false;
        detail::AbiReader a{first}, b{second};
        if (a.take('F')) {
            if (!b.take('F') || !detail::equal_flag(a, b, 'V') || !detail::compatible_type(a, b, 0)) return false;
            uint64_t n = 0, m = 0;
            if (!a.number(n) || !b.number(m) || n != m || n > first.size() || n > second.size() || n > 4096) return false;
            for (uint64_t i = 0; i < n; ++i) if (!detail::compatible_type(a, b, 0)) return false;
        } else if (a.take('G')) {
            if (!b.take('G')) return false;
            const bool unknown_a = a.take('?'), unknown_b = b.take('?');
            uint64_t n = 0, m = 0;
            if (!(unknown_a ? a.take(':') : a.number(n)) || !(unknown_b ? b.take(':') : b.number(m))) return false;
            // An incomplete outer array is compatible only with another array,
            // never with a scalar (whose existing encoding is G0:).
            if (unknown_a ? (!unknown_b && m == 0) : (unknown_b ? n == 0 : n != m)) return false;
            if (!detail::compatible_type(a, b, 0)) return false;
        } else return false;
        return a.pos == first.size() && b.pos == second.size();
    }
} // namespace oscc::codegen
