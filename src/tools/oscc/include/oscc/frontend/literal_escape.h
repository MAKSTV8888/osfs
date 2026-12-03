#pragma once
#include <cctype>
#include <string>

namespace oscc::frontend {
    // Decode an ordinary byte string/character token. Reject unknown escapes
    // and escapes that cannot be represented in one target byte.
    inline bool decode_literal(const std::string& raw, std::string& decoded) {
        if (raw.size() < 2) {
            return false;
        }
        for (size_t i = 1; i + 1 < raw.size(); ++i) {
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
