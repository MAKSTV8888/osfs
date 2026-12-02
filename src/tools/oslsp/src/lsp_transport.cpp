#include "lsp_transport.h"

#include <cctype>
#include <cstdlib>

namespace oslsp {

    namespace {

        bool try_parse_content_length(const std::string& header_line, size_t& content_length) {
            static const std::string prefix = "Content-Length:";

            if (header_line.rfind(prefix, 0) != 0) {
                return false;
            }

            size_t pos = prefix.size();

            while (pos < header_line.size() &&
                std::isspace(static_cast<unsigned char>(header_line[pos]))) {
                ++pos;
            }

            if (pos >= header_line.size()) {
                return false;
            }

            const char* number_text = header_line.c_str() + pos;
            char* end_ptr = nullptr;
            const unsigned long value = std::strtoul(number_text, &end_ptr, 10);

            if (end_ptr == number_text) {
                return false;
            }

            while (*end_ptr != '\0') {
                if (!std::isspace(static_cast<unsigned char>(*end_ptr))) {
                    return false;
                }

                ++end_ptr;
            }

            content_length = static_cast<size_t>(value);
            return true;
        }

    } // namespace

    LspTransport::LspTransport(std::istream& input, std::ostream& output)
        : _input(input), _output(output) {
    }

    bool LspTransport::read_message(std::string& body) {
        body.clear();

        std::string header_line;
        size_t content_length = 0;
        bool has_content_length = false;

        while (std::getline(_input, header_line)) {
            if (!header_line.empty() && header_line.back() == '\r') {
                header_line.pop_back();
            }

            if (header_line.empty()) {
                break;
            }

            size_t parsed_length = 0;
            if (try_parse_content_length(header_line, parsed_length)) {
                content_length = parsed_length;
                has_content_length = true;
            }
        }

        if (!has_content_length) {
            return false;
        }

        body.resize(content_length);
        _input.read(body.data(), static_cast<std::streamsize>(content_length));

        if (!_input) {
            body.clear();
            return false;
        }

        return true;
    }

    void LspTransport::send_message(const std::string& body) {
        _output << "Content-Length: " << body.size() << "\r\n\r\n";
        _output.write(body.data(), static_cast<std::streamsize>(body.size()));
        _output.flush();
    }

    bool LspTransport::is_eof() const {
        return _input.eof();
    }

} // namespace oslsp