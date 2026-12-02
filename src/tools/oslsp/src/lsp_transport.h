#pragma once

#include <istream>
#include <ostream>
#include <string>

namespace oslsp {

    class LspTransport {
    public:
        LspTransport(std::istream& input, std::ostream& output);

        bool read_message(std::string& body);
        void send_message(const std::string& body);
        bool is_eof() const;

    private:
        std::istream& _input;
        std::ostream& _output;
    };

} // namespace oslsp