#pragma once

#include "lsp_transport.h"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace oslsp {

    using Json = nlohmann::json;

    struct Diagnostic {
        uint32_t line;
        uint32_t column;
        uint32_t token_length;
        std::string message;
    };

    class LspServer {
    public:
        LspServer(std::istream& input, std::ostream& output);

        int run();

    private:
        void log_init();
        void log_shutdown();
        void log_write(const char* format, ...);

        std::string find_oscc_path() const;

        void handle_message(const Json& message, bool& running);
        void handle_initialize(const Json& id);
        void handle_shutdown(const Json& id);
        void handle_did_open(const Json& params);
        void handle_did_change(const Json& params);
        void handle_did_close(const Json& params);

        void send_response(const Json& id, const Json& result);
        void send_null_response(const Json& id);

        void publish_diagnostics(const std::string& uri, const std::vector<Diagnostic>& diagnostics);
        void check_and_publish(const std::string& uri);
        std::vector<Diagnostic> run_check(const std::string& file_content);

        static bool is_identifier_char(char ch);
        static uint32_t compute_token_length(const std::string& text, uint32_t line, uint32_t column);

    private:
        LspTransport _transport;
        FILE* _log_file;
        std::unordered_map<std::string, std::string> _documents;
        std::string _oscc_path;
    };

} // namespace oslsp