#include "lsp_server.h"

#include <windows.h>
#include <io.h>
#include <fcntl.h>

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace oslsp {

    namespace {

        void move_diagnostic_to_document_end(const std::string& text, Diagnostic& diagnostic) {
            uint32_t line = 0;
            size_t line_start = 0;

            for (size_t i = 0; i < text.size(); ++i) {
                if (text[i] == '\n') {
                    ++line;
                    line_start = i + 1;
                }
            }

            diagnostic.line = line;
            diagnostic.column = static_cast<uint32_t>(text.size() - line_start);
            diagnostic.token_length = 0;
        }

        void clamp_diagnostic_position(const std::string& text, Diagnostic& diagnostic) {
            if (text.empty()) {
                diagnostic.line = 0;
                diagnostic.column = 0;
                diagnostic.token_length = 0;
                return;
            }

            if (diagnostic.token_length == 0 &&
                diagnostic.line == 0 &&
                diagnostic.column == 0) {
                move_diagnostic_to_document_end(text, diagnostic);
                return;
            }

            uint32_t current_line = 0;
            size_t line_start = 0;
            size_t i = 0;

            while (i < text.size() && current_line < diagnostic.line) {
                if (text[i] == '\n') {
                    ++current_line;
                    line_start = i + 1;
                }

                ++i;
            }

            size_t line_end = line_start;
            while (line_end < text.size() && text[line_end] != '\n') {
                ++line_end;
            }

            const uint32_t line_length = static_cast<uint32_t>(line_end - line_start);

            if (current_line != diagnostic.line) {
                diagnostic.line = current_line;
                diagnostic.column = line_length;
                diagnostic.token_length = 0;
                return;
            }

            if (diagnostic.column > line_length) {
                diagnostic.column = line_length;
                diagnostic.token_length = 0;
            }
        }

        std::string get_string_member(const Json& object, const char* name) {
            if (!object.is_object()) {
                return "";
            }

            auto it = object.find(name);
            if (it == object.end() || !it->is_string()) {
                return "";
            }

            return it->get<std::string>();
        }

        const Json* get_object_member(const Json& object, const char* name) {
            if (!object.is_object()) {
                return nullptr;
            }

            auto it = object.find(name);
            if (it == object.end() || !it->is_object()) {
                return nullptr;
            }

            return &(*it);
        }

        const Json* get_array_member(const Json& object, const char* name) {
            if (!object.is_object()) {
                return nullptr;
            }

            auto it = object.find(name);
            if (it == object.end() || !it->is_array()) {
                return nullptr;
            }

            return &(*it);
        }

    } // namespace

    LspServer::LspServer(std::istream& input, std::ostream& output)
        : _transport(input, output), _log_file(nullptr) {
    }

    int LspServer::run() {
        log_init();

        _oscc_path = find_oscc_path();

        log_write("oslsp started");
        log_write("oscc path: %s", _oscc_path.c_str());

        bool running = true;

        while (running) {
            std::string body;

            if (!_transport.read_message(body)) {
                if (_transport.is_eof()) {
                    break;
                }

                continue;
            }

            try {
                Json message = Json::parse(body);
                handle_message(message, running);
            }
            catch (const std::exception& exception) {
                log_write("json parse failed: %s", exception.what());
            }
        }

        log_write("oslsp stopped");
        log_shutdown();

        return 0;
    }

    void LspServer::log_init() {
        char temp_dir[MAX_PATH]{};
        GetTempPathA(MAX_PATH, temp_dir);

        std::string log_path = std::string(temp_dir) + "oslsp.log";
        fopen_s(&_log_file, log_path.c_str(), "w");
    }

    void LspServer::log_shutdown() {
        if (_log_file != nullptr) {
            fclose(_log_file);
            _log_file = nullptr;
        }
    }

    void LspServer::log_write(const char* format, ...) {
        if (_log_file == nullptr) {
            return;
        }

        va_list args;
        va_start(args, format);
        vfprintf(_log_file, format, args);
        va_end(args);

        fprintf(_log_file, "\n");
        fflush(_log_file);
    }

    std::string LspServer::find_oscc_path() const {
        char buffer[MAX_PATH]{};
        GetModuleFileNameA(nullptr, buffer, MAX_PATH);

        std::string exe_path = buffer;
        size_t pos = exe_path.find_last_of("\\/");

        if (pos != std::string::npos) {
            return exe_path.substr(0, pos + 1) + "oscc.exe";
        }

        return "oscc.exe";
    }

    void LspServer::handle_message(const Json& message, bool& running) {
        const std::string method = get_string_member(message, "method");
        const bool has_id = message.contains("id");
        const Json id = has_id ? message["id"] : Json();

        log_write("method=%s", method.c_str());

        if (method == "initialize") {
            handle_initialize(id);
        }
        else if (method == "initialized") {
        }
        else if (method == "shutdown") {
            handle_shutdown(id);
        }
        else if (method == "exit") {
            running = false;
        }
        else if (method == "textDocument/didOpen") {
            auto params_it = message.find("params");
            if (params_it != message.end()) {
                handle_did_open(*params_it);
            }
        }
        else if (method == "textDocument/didChange") {
            auto params_it = message.find("params");
            if (params_it != message.end()) {
                handle_did_change(*params_it);
            }
        }
        else if (method == "textDocument/didClose") {
            auto params_it = message.find("params");
            if (params_it != message.end()) {
                handle_did_close(*params_it);
            }
        }
        else if (has_id) {
            send_null_response(id);
        }
    }

    void LspServer::handle_initialize(const Json& id) {
        Json result = {
            {
                "capabilities",
                {
                    { "textDocumentSync", 1 }
                }
            }
        };

        send_response(id, result);
    }

    void LspServer::handle_shutdown(const Json& id) {
        send_null_response(id);
    }

    void LspServer::handle_did_open(const Json& params) {
        const Json* text_document = get_object_member(params, "textDocument");
        if (text_document == nullptr) {
            return;
        }

        const std::string uri = get_string_member(*text_document, "uri");
        const std::string text = get_string_member(*text_document, "text");

        if (uri.empty()) {
            return;
        }

        log_write("didOpen uri=%s text_len=%d", uri.c_str(), static_cast<int>(text.size()));

        _documents[uri] = text;
        check_and_publish(uri);
    }

    void LspServer::handle_did_change(const Json& params) {
        const Json* text_document = get_object_member(params, "textDocument");
        const Json* content_changes = get_array_member(params, "contentChanges");

        if (text_document == nullptr || content_changes == nullptr || content_changes->empty()) {
            return;
        }

        const std::string uri = get_string_member(*text_document, "uri");
        if (uri.empty()) {
            return;
        }

        const Json& first_change = (*content_changes)[0];
        const std::string text = get_string_member(first_change, "text");

        log_write("didChange uri=%s text_len=%d", uri.c_str(), static_cast<int>(text.size()));

        _documents[uri] = text;
        check_and_publish(uri);
    }

    void LspServer::handle_did_close(const Json& params) {
        const Json* text_document = get_object_member(params, "textDocument");
        if (text_document == nullptr) {
            return;
        }

        const std::string uri = get_string_member(*text_document, "uri");
        if (uri.empty()) {
            return;
        }

        log_write("didClose uri=%s", uri.c_str());

        _documents.erase(uri);
        publish_diagnostics(uri, {});
    }

    void LspServer::send_response(const Json& id, const Json& result) {
        Json message = {
            { "jsonrpc", "2.0" },
            { "id", id },
            { "result", result }
        };

        _transport.send_message(message.dump());
    }

    void LspServer::send_null_response(const Json& id) {
        send_response(id, nullptr);
    }

    void LspServer::publish_diagnostics(const std::string& uri, const std::vector<Diagnostic>& diagnostics) {
        Json diagnostics_json = Json::array();

        for (const auto& diagnostic : diagnostics) {
            diagnostics_json.push_back({
                {
                    "range",
                    {
                        {
                            "start",
                            {
                                { "line", diagnostic.line },
                                { "character", diagnostic.column }
                            }
                        },
                        {
                            "end",
                            {
                                { "line", diagnostic.line },
                                { "character", diagnostic.column + diagnostic.token_length }
                            }
                        }
                    }
                },
                { "severity", 1 },
                { "source", "oscc" },
                { "message", diagnostic.message }
                });
        }

        Json message = {
            { "jsonrpc", "2.0" },
            { "method", "textDocument/publishDiagnostics" },
            {
                "params",
                {
                    { "uri", uri },
                    { "diagnostics", diagnostics_json }
                }
            }
        };

        _transport.send_message(message.dump());
    }

    void LspServer::check_and_publish(const std::string& uri) {
        log_write("check_and_publish: %s", uri.c_str());

        auto it = _documents.find(uri);
        if (it == _documents.end()) {
            log_write("document not found");
            return;
        }

        std::vector<Diagnostic> diagnostics = run_check(it->second);

        for (auto& diagnostic : diagnostics) {
            clamp_diagnostic_position(it->second, diagnostic);

            if (diagnostic.token_length > 0) {
                diagnostic.token_length = compute_token_length(
                    it->second,
                    diagnostic.line,
                    diagnostic.column
                );
            }
        }

        log_write("publishing diagnostics: %d", static_cast<int>(diagnostics.size()));

        publish_diagnostics(uri, diagnostics);
    }

    std::vector<Diagnostic> LspServer::run_check(const std::string& file_content) {
        std::vector<Diagnostic> diagnostics;

        char temp_dir[MAX_PATH]{};
        GetTempPathA(MAX_PATH, temp_dir);

        const std::string temp_path = std::string(temp_dir) + "oslsp_check.cp";

        FILE* temp_file = nullptr;
        fopen_s(&temp_file, temp_path.c_str(), "wb");
        if (temp_file == nullptr) {
            log_write("failed to create temp file: %s", temp_path.c_str());
            return diagnostics;
        }

        fwrite(file_content.c_str(), 1, file_content.size(), temp_file);
        fclose(temp_file);

        std::string oscc_dir = _oscc_path;
        size_t last_sep = oscc_dir.find_last_of("\\/");
        if (last_sep != std::string::npos) {
            oscc_dir.resize(last_sep);
        }
        else {
            oscc_dir = ".";
        }

        const std::string command =
            "cd /d \"" + oscc_dir + "\" && \"" + _oscc_path + "\" --check \"" + temp_path + "\" 2>&1";

        log_write("run_check cmd: %s", command.c_str());

        FILE* pipe = _popen(command.c_str(), "r");
        if (pipe == nullptr) {
            log_write("failed to spawn oscc");
            DeleteFileA(temp_path.c_str());
            return diagnostics;
        }

        std::string output;
        char buffer[4096]{};

        while (true) {
            const size_t read_count = fread(buffer, 1, sizeof(buffer), pipe);
            if (read_count == 0) {
                break;
            }

            output.append(buffer, read_count);
        }

        const int exit_code = _pclose(pipe);
        DeleteFileA(temp_path.c_str());

        log_write("oscc exit code: %d", exit_code);
        log_write("oscc json: %s", output.c_str());

        try {
            Json parsed = Json::parse(output);

            if (!parsed.is_array()) {
                log_write("oscc output is not a json array");
                return diagnostics;
            }

            for (const auto& item : parsed) {
                if (!item.is_object()) {
                    continue;
                }

                uint32_t line = 0;
                uint32_t column = 0;
                std::string message = get_string_member(item, "message");

                auto line_it = item.find("line");
                if (line_it != item.end() && line_it->is_number_unsigned()) {
                    line = line_it->get<uint32_t>();
                }
                else if (line_it != item.end() && line_it->is_number_integer()) {
                    const int32_t signed_line = line_it->get<int32_t>();
                    line = (signed_line > 0) ? static_cast<uint32_t>(signed_line) : 0;
                }

                auto column_it = item.find("column");
                if (column_it != item.end() && column_it->is_number_unsigned()) {
                    column = column_it->get<uint32_t>();
                }
                else if (column_it != item.end() && column_it->is_number_integer()) {
                    const int32_t signed_column = column_it->get<int32_t>();
                    column = (signed_column > 0) ? static_cast<uint32_t>(signed_column) : 0;
                }

                const bool has_source_position = line > 0 && column > 0;

                Diagnostic diagnostic{};
                diagnostic.line = has_source_position ? line - 1 : 0;
                diagnostic.column = has_source_position ? column - 1 : 0;
                diagnostic.token_length = has_source_position ? 1u : 0u;
                diagnostic.message = std::move(message);

                diagnostics.push_back(std::move(diagnostic));
            }
        }
        catch (const std::exception& exception) {
            log_write("failed to parse oscc json: %s", exception.what());
        }

        log_write("diagnostics count: %d", static_cast<int>(diagnostics.size()));

        return diagnostics;
    }

    bool LspServer::is_identifier_char(char ch) {
        return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_';
    }

    uint32_t LspServer::compute_token_length(const std::string& text, uint32_t line, uint32_t column) {
        uint32_t current_line = 0;
        size_t line_start = 0;

        for (size_t i = 0; i < text.size(); ++i) {
            if (current_line == line) {
                break;
            }

            if (text[i] == '\n') {
                ++current_line;
                line_start = i + 1;
            }
        }

        if (current_line != line) {
            return 1;
        }

        const size_t pos = line_start + column;
        if (pos >= text.size()) {
            return 1;
        }

        const char ch = text[pos];

        if (is_identifier_char(ch)) {
            size_t end = pos;
            while (end < text.size() &&
                text[end] != '\n' &&
                is_identifier_char(text[end])) {
                ++end;
            }

            const size_t len = end - pos;
            return (len > 0) ? static_cast<uint32_t>(len) : 1;
        }

        return 1;
    }

} // namespace oslsp