#include <oscc/frontend/preprocessor.h>

#include <oscc/frontend/lexer.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

namespace oscc::frontend {

    namespace {

        std::string_view trim_left(std::string_view text) {
            size_t i = 0;

            while (i < text.size() &&
                std::isspace(static_cast<unsigned char>(text[i]))) {
                ++i;
            }

            return text.substr(i);
        }

        std::string_view trim_right(std::string_view text) {
            size_t i = text.size();

            while (i > 0 &&
                std::isspace(static_cast<unsigned char>(text[i - 1]))) {
                --i;
            }

            return text.substr(0, i);
        }

        std::string_view trim(std::string_view text) {
            return trim_right(trim_left(text));
        }

        bool is_identifier_start(char ch) {
            return std::isalpha(static_cast<unsigned char>(ch)) || ch == '_';
        }

        bool is_identifier_char(char ch) {
            return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_';
        }

        // Preserve the spelling used for file access. Identity checks must
        // still recognize case aliases on case-insensitive filesystems and
        // hard links without conflating distinct case-sensitive paths. The
        // fallback is linear in tracked files; the exact-path case stays fast.
        bool contains_file(const std::unordered_set<std::string>& files, const std::string& path) {
            if (files.count(path) != 0) return true;
            for (const auto& existing : files) {
                std::error_code error;
                if (std::filesystem::equivalent(existing, path, error) && !error) return true;
            }
            return false;
        }

        bool has_extension(std::string_view path, std::string_view extension) {
            if (path.size() < extension.size()) {
                return false;
            }

            return path.substr(path.size() - extension.size()) == extension;
        }

    } // namespace

    Preprocessor::Preprocessor(std::string sysroot)
        : _sysroot(std::move(sysroot)) {
    }

    bool Preprocessor::process(const std::string& input_path) {
        reset();

        if (has_extension(input_path, ".hp")) {
            add_error(
                "cannot compile header file directly",
                input_path,
                0,
                0
            );
            return false;
        }

        if (!process_file(input_path, false)) {
            return false;
        }

        _tokens.push_back(Token{
            TokenType::END_OF_FILE,
            "",
            normalize_path(input_path),
            0,
            0
            });

        return !has_errors();
    }

    const std::vector<Token>& Preprocessor::get_tokens() const {
        return _tokens;
    }

    bool Preprocessor::has_errors() const {
        return !_errors.empty();
    }

    const std::vector<CompileError>& Preprocessor::get_errors() const {
        return _errors;
    }

    void Preprocessor::reset() {
        _tokens.clear();
        _errors.clear();

        _macros.clear();
        _once_files.clear();
        _active_files.clear();
    }

    bool Preprocessor::process_file(const std::string& path, bool is_system_include) {
        (void)is_system_include;

        const std::string normalized_path = normalize_path(path);

        if (normalized_path.empty()) {
            add_error(
                "failed to normalize path",
                path,
                0,
                0
            );
            return false;
        }

        if (contains_file(_once_files, normalized_path)) {
            return true;
        }

        if (contains_file(_active_files, normalized_path)) {
            add_error(
                "cyclic include detected",
                normalized_path,
                0,
                0
            );
            return false;
        }

        std::string source;
        if (!read_file(normalized_path, source)) {
            add_error(
                "cannot open file",
                normalized_path,
                0,
                0
            );
            return false;
        }

        _active_files.insert(normalized_path);

        const bool success = process_source(source, normalized_path);

        if (success) {
            const uint32_t file_end_line =
                static_cast<uint32_t>(std::count(source.begin(), source.end(), '\n')) + 1;

            _tokens.push_back(Token{
                TokenType::FILE_END,
                "",
                normalized_path,
                file_end_line,
                1
                });
        }

        _active_files.erase(normalized_path);
        return success;
    }

    bool Preprocessor::process_source(const std::string& source, const std::string& file_path) {
        // Comments are replaced before directive recognition. Preserve newlines
        // and columns, and do not treat comment markers inside literals as syntax.
        std::string clean = source;
        bool block = false, line_comment = false, escaped = false;
        char quote = 0;
        uint32_t line = 1, column = 1, block_line = 0, block_column = 0;
        for (size_t i = 0; i < source.size(); ++i) {
            const char c = source[i];
            if (c == '\0') {
                add_error("NUL byte in source", file_path, line, column);
                return false;
            }
            const char next = i + 1 < source.size() ? source[i + 1] : '\0';
            if (block) {
                if (c == '*' && next == '/') {
                    clean[i] = clean[i + 1] = ' ';
                    ++i; ++column;
                    block = false;
                }
                else if (c != '\n' && c != '\r') clean[i] = ' ';
            }
            else if (line_comment) {
                if (c == '\n') line_comment = false;
                else if (c != '\r') clean[i] = ' ';
            }
            else if (quote) {
                if (escaped) escaped = false;
                else if (c == '\\') escaped = true;
                else if (c == quote) quote = 0;
                else if (c == '\n') quote = 0;
            }
            else if (c == '\"' || c == '\'') quote = c;
            else if (c == '/' && next == '*') {
                block = true;
                block_line = line; block_column = column;
                clean[i] = clean[i + 1] = ' ';
                ++i; ++column;
            }
            else if (c == '/' && next == '/') {
                line_comment = true;
                clean[i] = clean[i + 1] = ' ';
                ++i; ++column;
            }
            if (c == '\n') { ++line; column = 1; }
            else ++column;
        }
        if (block) {
            add_error("unterminated block comment", file_path, block_line, block_column);
            return false;
        }

        std::string pending_text;
        uint32_t pending_start_line = 0;

        size_t line_start = 0;
        uint32_t line_number = 1;

        while (line_start <= clean.size()) {
            size_t line_end = clean.find('\n', line_start);
            if (line_end == std::string::npos) {
                line_end = clean.size();
            }

            std::string_view line_text(
                clean.data() + line_start,
                line_end - line_start
            );

            if (!line_text.empty() && line_text.back() == '\r') {
                line_text.remove_suffix(1);
            }

            const std::string_view trimmed = trim(line_text);
            const bool is_directive =
                !trimmed.empty() &&
                trimmed.front() == '#';

            if (is_directive) {
                if (!pending_text.empty()) {
                    if (!append_tokens_from_text(pending_text, file_path, pending_start_line)) {
                        return false;
                    }

                    pending_text.clear();
                    pending_start_line = 0;
                }

                if (!process_directive(trimmed.substr(1), file_path, line_number)) {
                    return false;
                }
            }
            else {
                if (pending_text.empty()) {
                    pending_start_line = line_number;
                }

                pending_text.append(line_text.data(), line_text.size());
                pending_text.push_back('\n');
            }

            if (line_end == clean.size()) {
                break;
            }

            line_start = line_end + 1;
            ++line_number;
        }

        if (!pending_text.empty()) {
            if (!append_tokens_from_text(pending_text, file_path, pending_start_line)) {
                return false;
            }
        }

        return true;
    }

    bool Preprocessor::process_line(
        std::string_view line_text,
        const std::string& file_path,
        uint32_t line_number
    ) {
        const std::string_view trimmed = trim(line_text);

        if (trimmed.empty()) {
            return true;
        }

        if (trimmed.front() == '#') {
            return process_directive(trimmed.substr(1), file_path, line_number);
        }

        return append_tokens_from_text(line_text, file_path, line_number);
    }

    bool Preprocessor::process_directive(
        std::string_view line_text,
        const std::string& file_path,
        uint32_t line_number
    ) {
        const std::string_view text = trim(line_text);

        if (text.empty()) {
            return true;
        }

        size_t split = 0;
        while (split < text.size() &&
            !std::isspace(static_cast<unsigned char>(text[split]))) {
            ++split;
        }

        const std::string directive(text.substr(0, split));
        const std::string_view argument = trim(text.substr(split));

        if (directive == "include") {
            return process_include(argument, file_path, line_number);
        }

        if (directive == "pragma") {
            return process_pragma(argument, file_path, line_number);
        }

        if (directive == "define") {
            return process_define(argument, file_path, line_number);
        }

        add_error(
            "unknown preprocessor directive '#" + directive + "'",
            file_path,
            line_number,
            1
        );
        return true;
    }

    bool Preprocessor::process_include(
        std::string_view argument,
        const std::string& file_path,
        uint32_t line_number
    ) {
        const std::string_view text = trim(argument);

        if (text.size() < 3) {
            add_error(
                "invalid include path",
                file_path,
                line_number,
                1
            );
            return false;
        }

        bool system_only = false;
        std::string include_path;

        if (text.front() == '"' && text.back() == '"') {
            include_path = std::string(text.substr(1, text.size() - 2));
        }
        else if (text.front() == '<' && text.back() == '>') {
            include_path = std::string(text.substr(1, text.size() - 2));
            system_only = true;
        }
        else {
            add_error(
                "invalid include path",
                file_path,
                line_number,
                1
            );
            return false;
        }

        std::string resolved_path;
        if (!resolve_include_path(include_path, file_path, system_only, resolved_path)) {
            add_error(
                "cannot resolve include '" + include_path + "'",
                file_path,
                line_number,
                1
            );
            return false;
        }

        return process_file(resolved_path, system_only);
    }

    bool Preprocessor::process_pragma(
        std::string_view argument,
        const std::string& file_path,
        uint32_t line_number
    ) {
        const std::string_view text = trim(argument);

        if (text == "once") {
            _once_files.insert(normalize_path(file_path));
            return true;
        }

        add_error(
            "unsupported pragma",
            file_path,
            line_number,
            1
        );
        return true;
    }

    bool Preprocessor::process_define(
        std::string_view argument,
        const std::string& file_path,
        uint32_t line_number
    ) {
        const std::string_view text = trim(argument);

        if (text.empty()) {
            add_error(
                "expected macro name",
                file_path,
                line_number,
                1
            );
            return false;
        }

        if (!is_identifier_start(text.front())) {
            add_error(
                "invalid macro name",
                file_path,
                line_number,
                1
            );
            return true;
        }

        size_t name_end = 1;
        while (name_end < text.size() && is_identifier_char(text[name_end])) {
            ++name_end;
        }

        const std::string macro_name(text.substr(0, name_end));
        const std::string_view replacement_text = trim(text.substr(name_end));

        Macro macro{};

        if (!replacement_text.empty()) {
            Lexer lexer(
                replacement_text,
                file_path,
                line_number,
                1
            );

            while (true) {
                Token token = lexer.get_next_token();

                if (token.type == TokenType::ERROR_TOKEN) {
                    add_error(
                        "invalid macro replacement",
                        token.file,
                        token.line,
                        token.column
                    );
                    return true;
                }

                if (token.type == TokenType::END_OF_FILE) {
                    break;
                }

                macro.replacement.push_back(std::move(token));
            }
        }

        _macros[macro_name] = std::move(macro);
        return true;
    }

    bool Preprocessor::append_tokens_from_text(
        std::string_view text,
        const std::string& file_path,
        uint32_t line_number
    ) {
        if (text.empty()) {
            return true;
        }

        Lexer lexer(
            text,
            file_path,
            line_number,
            1
        );

        std::vector<Token> tokens;

        while (true) {
            Token token = lexer.get_next_token();

            if (token.type == TokenType::ERROR_TOKEN) {
                add_error(
                    "invalid token '" + token.value + "'",
                    token.file,
                    token.line,
                    token.column
                );
                continue;
            }

            if (token.type == TokenType::END_OF_FILE) {
                break;
            }

            tokens.push_back(std::move(token));
        }

        expand_macros(tokens);

        _tokens.insert(
            _tokens.end(),
            std::make_move_iterator(tokens.begin()),
            std::make_move_iterator(tokens.end())
        );

        return true;
    }

    void Preprocessor::expand_macros(std::vector<Token>& tokens) const {
        for (uint32_t pass = 0; pass < 32; ++pass) {
            bool changed = false;
            std::vector<Token> expanded;

            for (const auto& token : tokens) {
                if (token.type == TokenType::IDENTIFIER) {
                    auto found = _macros.find(token.value);
                    if (found != _macros.end()) {
                        for (const auto& replacement : found->second.replacement) {
                            Token out = replacement;
                            out.file = token.file;
                            out.line = token.line;
                            out.column = token.column;
                            expanded.push_back(std::move(out));
                        }

                        changed = true;
                        continue;
                    }
                }

                expanded.push_back(token);
            }

            tokens = std::move(expanded);

            if (!changed) {
                break;
            }
        }
    }

    bool Preprocessor::resolve_include_path(
        std::string_view include_text,
        const std::string& including_file,
        bool system_only,
        std::string& out_path
    ) const {
        namespace fs = std::filesystem;

        std::error_code ec;

        if (!system_only) {
            const fs::path local_path =
                fs::path(get_directory(including_file)) / fs::path(include_text);

            if (fs::exists(local_path, ec) && !ec) {
                out_path = normalize_path(local_path.string());
                return true;
            }
        }

        const fs::path system_path = fs::path(_sysroot) / fs::path(include_text);
        if (fs::exists(system_path, ec) && !ec) {
            out_path = normalize_path(system_path.string());
            return true;
        }

        return false;
    }

    std::string Preprocessor::normalize_path(const std::string& path) const {
        namespace fs = std::filesystem;

        std::error_code ec;
        fs::path normalized = fs::weakly_canonical(fs::path(path), ec);

        if (ec) {
            ec.clear();
            normalized = fs::absolute(fs::path(path), ec);

            if (ec) {
                normalized = fs::path(path);
            }
        }

        return normalized.lexically_normal().string();
    }

    std::string Preprocessor::get_directory(const std::string& path) const {
        return std::filesystem::path(path).parent_path().string();
    }

    bool Preprocessor::read_file(const std::string& path, std::string& out_source) const {
        std::ifstream input(path, std::ios::binary);
        if (!input.is_open()) {
            return false;
        }

        out_source.assign(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>()
        );

        return true;
    }

    void Preprocessor::add_error(
        const std::string& message,
        const std::string& file,
        uint32_t line,
        uint32_t column
    ) {
        _errors.push_back(CompileError{ message, file, line, column });
    }

} // namespace oscc::frontend