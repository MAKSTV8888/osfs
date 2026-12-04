#pragma once
#include <cctype>
#include <string>

namespace oscc::frontend {
    // Decode ordinary and C11 u8 literals to target UTF-8 bytes. Numeric byte
    // escapes remain single bytes; universal character names encode scalars.
    inline bool decode_literal(const std::string& raw, std::string& decoded) {
        const size_t prefix = raw.size() >= 3 && raw[0] == 'u' && raw[1] == '8' && raw[2] == '"' ? 2 : 0;
        if (raw.size() < prefix + 2 || (raw[prefix] != '"' && raw[prefix] != '\'') ||
            raw.back() != raw[prefix]) {
            return false;
        }
        for (size_t i = prefix + 1; i + 1 < raw.size(); ++i) {
            if (raw[i] != '\\') {
                decoded.push_back(raw[i]);
                continue;
            }
            if (++i + 1 >= raw.size()) {
                return false;
            }
            char c = raw[i];
            switch (c) {
            case '\'':
            case '"':
            case '?':
            case '\\':
                decoded.push_back(c);
                continue;
            case 'a':
                decoded.push_back('\a');
                continue;
            case 'b':
                decoded.push_back('\b');
                continue;
            case 'f':
                decoded.push_back('\f');
                continue;
            case 'n':
                decoded.push_back('\n');
                continue;
            case 'r':
                decoded.push_back('\r');
                continue;
            case 't':
                decoded.push_back('\t');
                continue;
            case 'v':
                decoded.push_back('\v');
                continue;
            default:
                break;
            }
            unsigned value = 0;
            if (c == 'u' || c == 'U') {
                const unsigned digits = c == 'u' ? 4 : 8;
                for (unsigned n = 0; n < digits; ++n) {
                    if (i + 2 >= raw.size() || !std::isxdigit(static_cast<unsigned char>(raw[i + 1]))) return false;
                    const char d = raw[++i];
                    value = (value << 4) | static_cast<unsigned>(d >= '0' && d <= '9' ? d - '0' : (d | 32) - 'a' + 10);
                }
                // C11 universal-character-name restrictions, including the
                // three permitted basic characters and Unicode scalar bounds.
                if (value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff) ||
                    (value < 0xa0 && value != 0x24 && value != 0x40 && value != 0x60)) return false;
                if (value < 0x80) decoded.push_back(static_cast<char>(value));
                else if (value < 0x800) {
                    decoded.push_back(static_cast<char>(0xc0 | (value >> 6)));
                    decoded.push_back(static_cast<char>(0x80 | (value & 0x3f)));
                } else if (value < 0x10000) {
                    decoded.push_back(static_cast<char>(0xe0 | (value >> 12)));
                    decoded.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3f)));
                    decoded.push_back(static_cast<char>(0x80 | (value & 0x3f)));
                } else {
                    decoded.push_back(static_cast<char>(0xf0 | (value >> 18)));
                    decoded.push_back(static_cast<char>(0x80 | ((value >> 12) & 0x3f)));
                    decoded.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3f)));
                    decoded.push_back(static_cast<char>(0x80 | (value & 0x3f)));
                }
                continue;
            }
            if (c == 'x') {
                size_t count = 0;
                while (i + 2 < raw.size() && std::isxdigit(static_cast<unsigned char>(raw[i + 1]))) {
                    char d = raw[++i];
                    unsigned digit = d >= '0' && d <= '9' ? d - '0' : (d | 32) - 'a' + 10;
                    if (value > (255 - digit) / 16) {
                        return false;
                    }
                    value = value * 16 + digit;
                    ++count;
                }
                if (!count) {
                    return false;
                }
            }
            else if (c >= '0' && c <= '7') {
                value = c - '0';
                for (int n = 1; n < 3 && i + 2 < raw.size() && raw[i + 1] >= '0' && raw[i + 1] <= '7'; ++n) {
                    value = value * 8 + (raw[++i] - '0');
                }
                if (value > 255) {
                    return false;
                }
            }
            else {
                return false;
            }
            decoded.push_back(static_cast<char>(value));
        }
        return true;
    }
} // namespace oscc::frontend
