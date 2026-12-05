#include <oscc/frontend/preprocessor.h>

#include <oscc/frontend/lexer.h>
#include <oscc/frontend/integer_literal.h>
#include <oscc/frontend/literal_escape.h>

#include <algorithm>
#include <bit>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

namespace oscc::frontend {

    namespace {

        std::string_view trim_left(std::string_view text) {
            size_t i = 0;

            while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) {
                ++i;
            }

            return text.substr(i);
        }

        std::string_view trim_right(std::string_view text) {
            size_t i = text.size();

            while (i > 0 && std::isspace(static_cast<unsigned char>(text[i - 1]))) {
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
            if (files.count(path) != 0) {
                return true;
            }
            for (const auto& existing : files) {
                std::error_code error;
                if (std::filesystem::equivalent(existing, path, error) && !error) {
                    return true;
                }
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

    Preprocessor::Preprocessor(std::string sysroot) : _sysroot(std::move(sysroot)) {
    }

    bool Preprocessor::process(const std::string& input_path) {
        reset();

        if (has_extension(input_path, ".hp")) {
            add_error("cannot compile header file directly", input_path, 0, 0);
            return false;
        }

        if (!process_file(input_path, false)) {
            return false;
        }

        _tokens.push_back(Token{ TokenType::END_OF_FILE, "", normalize_path(input_path), 0, 0 });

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
        _active_versions.clear();
        _macro_revision = 0;
        _conditionals.clear();
        _conditional_bases.clear();
        _line_maps.clear();
        _source_maps.clear();
        _include_depth = 0;
        _conditional_expansion = false;
        _packing = 8;
        _packing_stack.clear();
    }

    bool Preprocessor::process_file(const std::string& path, bool is_system_include) {
        (void)is_system_include;

        const std::string normalized_path = normalize_path(path);

        if (normalized_path.empty()) {
            add_error("failed to normalize path", path, 0, 0);
            return false;
        }

        if (contains_file(_once_files, normalized_path)) {
            return true;
        }

        // An active file can be re-entered after a guard macro is defined.
        // Re-entering it with unchanged macro state cannot make progress.
        for (const auto& active : _active_versions) {
            if (active.second != _macro_revision) {
                continue;
            }
            std::error_code error;
            if (active.first == normalized_path ||
                (std::filesystem::equivalent(active.first, normalized_path, error) && !error)) {
                add_error("cyclic include detected", normalized_path, 0, 0);
                return false;
            }
        }
        if (_include_depth >= 64) {
            add_error("cyclic include or maximum include depth exceeded", normalized_path, 0, 0);
            return false;
        }

        std::string source;
        if (!read_file(normalized_path, source)) {
            add_error("cannot open file", normalized_path, 0, 0);
            return false;
        }

        ++_include_depth;
        _active_versions.emplace_back(normalized_path, _macro_revision);
        _conditional_bases.push_back(_conditionals.size());
        _source_maps.push_back(SourceMap{ normalized_path, normalized_path, 1, 1 });
        bool success = process_source(source, normalized_path);
        const size_t base = _conditional_bases.back();
        if (_conditionals.size() != base) {
            add_error("unterminated conditional directive", _conditionals[base].file, _conditionals[base].line, 1);
            _conditionals.resize(base);
            success = false;
        }
        _source_maps.pop_back();
        _conditional_bases.pop_back();
        _active_versions.pop_back();
        --_include_depth;

        if (success) {
            const uint32_t file_end_line =
                static_cast<uint32_t>(std::count(source.begin(), source.end(), '\n')) + 1;

            _tokens.push_back(Token{ TokenType::FILE_END, "", normalized_path, file_end_line, 1 });
        }

        return success;
    }

    bool Preprocessor::process_source(const std::string& source, const std::string& file_path) {
        // Phase 1 trigraph replacement precedes phase 2 line splicing,
        // including inside comments and literals. Track original columns as
        // well as physical lines when multiple source characters become one.
        std::string spliced;
        LineSegments lines{ { { 1, 1, 1 } } };
        uint32_t physical = 1;
        uint32_t physical_col = 1;
        uint32_t logical_column = 1;
        for (size_t i = 0; i < source.size();) {
            char c = source[i];
            size_t width = 1;
            if (c == '?' && i + 2 < source.size() && source[i + 1] == '?') {
                switch (source[i + 2]) {
                case '=': c = '#'; break;
                case '/': c = '\\'; break;
                case '\'': c = '^'; break;
                case '(': c = '['; break;
                case ')': c = ']'; break;
                case '!': c = '|'; break;
                case '<': c = '{'; break;
                case '>': c = '}'; break;
                case '-': c = '~'; break;
                default: break;
                }
                if (c != '?') width = 3;
            }
            const size_t next = i + width;
            if (c == '\\' && next < source.size() &&
                (source[next] == '\n' || (source[next] == '\r' && next + 1 < source.size() &&
                                           source[next + 1] == '\n'))) {
                i = next + (source[next] == '\r' ? 2 : 1);
                ++physical;
                physical_col = 1;
                lines.back().push_back({ logical_column, physical, physical_col });
                continue;
            }
            spliced.push_back(c);
            i = next;
            if (c == '\n') {
                ++physical;
                physical_col = 1;
                logical_column = 1;
                lines.push_back({ { 1, physical, 1 } });
            } else {
                physical_col += static_cast<uint32_t>(width);
                ++logical_column;
                if (width != 1) lines.back().push_back({ logical_column, physical, physical_col });
            }
        }
        _line_maps.push_back(std::move(lines));
        struct LineMapGuard {
            std::vector<LineSegments>& maps;
            ~LineMapGuard() {
                maps.pop_back();
            }
        } guard{ _line_maps };

        // Comments are replaced before directive recognition. Preserve newlines
        // and columns, and do not treat comment markers inside literals as syntax.
        std::string clean = spliced;
        bool block = false, line_comment = false, escaped = false;
        char quote = 0;
        uint32_t line = 1, column = 1, block_line = 0, block_column = 0;
        uint32_t scan_error_line = 0, scan_error_column = 0;
        const char* scan_error = nullptr;
        for (size_t i = 0; i < spliced.size(); ++i) {
            const char c = spliced[i];
            if (c == '\0') {
                scan_error = "NUL byte in source";
                scan_error_line = line;
                scan_error_column = column;
                break;
            }
            const char next = i + 1 < spliced.size() ? spliced[i + 1] : '\0';
            if (block) {
                if (c == '*' && next == '/') {
                    clean[i] = clean[i + 1] = ' ';
                    ++i;
                    ++column;
                    block = false;
                }
                else if (c != '\n' && c != '\r') {
                    clean[i] = ' ';
                }
            }
            else if (line_comment) {
                if (c == '\n') {
                    line_comment = false;
                }
                else if (c != '\r') {
                    clean[i] = ' ';
                }
            }
            else if (quote) {
                if (escaped) {
                    escaped = false;
                }
                else if (c == '\\') {
                    escaped = true;
                }
                else if (c == quote) {
                    quote = 0;
                }
                else if (c == '\n') {
                    quote = 0;
                }
            }
            else if (c == '\"' || c == '\'') {
                quote = c;
            }
            else if (c == '/' && next == '*') {
                block = true;
                block_line = line;
                block_column = column;
                clean[i] = clean[i + 1] = ' ';
                ++i;
                ++column;
            }
            else if (c == '/' && next == '/') {
                line_comment = true;
                clean[i] = clean[i + 1] = ' ';
                ++i;
                ++column;
            }
            if (c == '\n') {
                ++line;
                column = 1;
            }
            else {
                ++column;
            }
        }
        if (!scan_error && block) {
            scan_error = "unterminated block comment";
            scan_error_line = block_line;
            scan_error_column = block_column;
        }

        std::string pending_text;
        uint32_t pending_start_line = 0;

        size_t line_start = 0;
        uint32_t line_number = 1;

        while (line_start <= clean.size()) {
            // Wait until directives on preceding lines have established the
            // presumed location. The failing line itself is not processed.
            if (scan_error && line_number == scan_error_line) {
                add_source_error(scan_error, file_path,
                                 physical_line(scan_error_line, scan_error_column),
                                 physical_column(scan_error_line, scan_error_column));
                return false;
            }
            size_t line_end = clean.find('\n', line_start);
            if (line_end == std::string::npos) {
                line_end = clean.size();
            }

            std::string_view line_text(clean.data() + line_start, line_end - line_start);

            if (!line_text.empty() && line_text.back() == '\r') {
                line_text.remove_suffix(1);
            }

            const std::string_view trimmed = trim(line_text);
            const bool hash_directive = !trimmed.empty() && trimmed.front() == '#';
            const bool digraph_directive = trimmed.starts_with("%:") && !trimmed.starts_with("%:%:");
            const bool is_directive = hash_directive || digraph_directive;

            if (is_directive) {
                if (!pending_text.empty()) {
                    if (!append_tokens_from_text(pending_text, file_path, pending_start_line)) {
                        return false;
                    }

                    pending_text.clear();
                    pending_start_line = 0;
                }

                if (!process_directive(trimmed.substr(digraph_directive ? 2 : 1), file_path,
                                       physical_line(line_number), physical_line(line_number, UINT32_MAX))) {
                    return false;
                }
            }
            else if (active()) {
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

    bool Preprocessor::active() const {
        return _conditionals.empty() || _conditionals.back().active;
    }

    uint32_t Preprocessor::physical_line(uint32_t logical, uint32_t column) const {
        if (_line_maps.empty() || logical == 0 || logical > _line_maps.back().size()) {
            return logical;
        }
        const auto& segments = _line_maps.back()[logical - 1];
        const auto after = std::upper_bound(segments.begin(), segments.end(), column,
            [](uint32_t value, const LineSegment& segment) { return value < segment.logical_column; });
        return (after == segments.begin() ? *after : *std::prev(after)).physical_line;
    }

    uint32_t Preprocessor::physical_column(uint32_t logical, uint32_t column) const {
        if (_line_maps.empty() || logical == 0 || logical > _line_maps.back().size()) {
            return column;
        }
        const auto& segments = _line_maps.back()[logical - 1];
        const auto after = std::upper_bound(segments.begin(), segments.end(), column,
            [](uint32_t value, const LineSegment& segment) { return value < segment.logical_column; });
        const auto& segment = after == segments.begin() ? *after : *std::prev(after);
        return column - segment.logical_column + segment.physical_column;
    }

    void Preprocessor::presumed_location(std::string& file, uint32_t& line) const {
        if (_source_maps.empty()) return;
        const auto& map = _source_maps.back();
        if (file != map.physical_file || line < map.physical_base || line == 0) return;
        const uint64_t mapped = uint64_t{ map.presumed_base } + line - map.physical_base;
        file = map.presumed_file;
        line = mapped > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(mapped);
    }

    void Preprocessor::add_source_error(
        const std::string& message, const std::string& file, uint32_t line, uint32_t column
    ) {
        std::string mapped_file = file;
        presumed_location(mapped_file, line);
        add_error(message, mapped_file, line, column);
    }

    bool Preprocessor::is_defined(const std::string& name) const {
        return name == "__LINE__" || name == "__FILE__" || name == "__has_include" ||
               _macros.count(name) != 0;
    }

    bool Preprocessor::process_directive(
        std::string_view line_text, const std::string& file_path, uint32_t line_number,
        uint32_t directive_end_line
    ) {
        const std::string_view text = trim(line_text);
        if (text.empty()) {
            return true;
        }
        size_t split = 0;
        while (split < text.size() && is_identifier_char(text[split])) {
            ++split;
        }
        const std::string directive(text.substr(0, split));
        const std::string_view argument = trim(text.substr(split));
        const size_t base = _conditional_bases.empty() ? 0 : _conditional_bases.back();
        auto bad = [&](const std::string& message) {
            add_source_error(message, file_path, line_number, 1);
            return true;
        };
        auto name_argument = [&](std::string& name) {
            if (argument.empty() || !is_identifier_start(argument.front())) {
                return false;
            }
            size_t n = 1;
            while (n < argument.size() && is_identifier_char(argument[n])) {
                ++n;
            }
            if (!trim(argument.substr(n)).empty()) {
                return false;
            }
            name = std::string(argument.substr(0, n));
            return true;
        };
        if (directive == "if" || directive == "ifdef" || directive == "ifndef") {
            const bool parent = active();
            bool selected = false;
            if (parent) {
                if (directive == "if") {
                    if (!evaluate_condition(argument, file_path, line_number, selected)) {
                        return false;
                    }
                }
                else {
                    std::string name;
                    if (!name_argument(name)) {
                        return bad("expected one identifier after #" + directive);
                    }
                    selected = is_defined(name);
                    if (directive == "ifndef") {
                        selected = !selected;
                    }
                }
            }
            std::string condition_file = file_path;
            uint32_t condition_line = line_number;
            presumed_location(condition_file, condition_line);
            _conditionals.push_back(
                Conditional{ parent, parent && selected, parent && selected, false,
                             condition_line, std::move(condition_file) }
            );
            return true;
        }
        if (directive == "elif" || directive == "elifdef" || directive == "elifndef") {
            if (_conditionals.size() <= base) {
                return bad("#" + directive + " without #if");
            }
            auto& condition = _conditionals.back();
            if (condition.seen_else) {
                return bad("#" + directive + " after #else");
            }
            bool selected = false;
            if (condition.parent_active && !condition.taken) {
                if (directive == "elif") {
                    if (!evaluate_condition(argument, file_path, line_number, selected)) {
                        return false;
                    }
                }
                else {
                    std::string name;
                    if (!name_argument(name)) {
                        return bad("expected one identifier after #" + directive);
                    }
                    selected = is_defined(name);
                    if (directive == "elifndef") {
                        selected = !selected;
                    }
                }
            }
            condition.active = condition.parent_active && !condition.taken && selected;
            condition.taken = condition.taken || condition.active;
            return true;
        }
        if (directive == "else" || directive == "endif") {
            if (_conditionals.size() <= base) {
                return bad("#" + directive + " without #if");
            }
            if (!argument.empty()) {
                return bad("unexpected tokens after #" + directive);
            }
            if (directive == "endif") {
                _conditionals.pop_back();
                return true;
            }
            auto& condition = _conditionals.back();
            if (condition.seen_else) {
                return bad("duplicate #else");
            }
            condition.active = condition.parent_active && !condition.taken;
            condition.taken = condition.taken || condition.active;
            condition.seen_else = true;
            return true;
        }
        if (!active()) {
            return true;
        }
        if (directive == "line") {
            return process_line(argument, file_path, line_number, directive_end_line);
        }
        if (directive == "include") {
            return process_include(argument, file_path, line_number);
        }
        if (directive == "pragma") {
            return process_pragma(argument, file_path, line_number);
        }
        if (directive == "define") {
            return process_define(argument, file_path, line_number);
        }
        if (directive == "undef") {
            std::string name;
            if (!name_argument(name)) {
                return bad("expected one identifier after #undef");
            }
            if (name == "__FILE__" || name == "__LINE__" || name == "__has_include") {
                return bad("cannot undefine predefined macro " + name);
            }
            if (_macros.erase(name) != 0) {
                ++_macro_revision;
            }
            return true;
        }
        if (directive == "error") {
            return bad("#error " + std::string(argument));
        }
        return bad("unknown preprocessor directive '#" + directive + "'");
    }

    bool Preprocessor::process_line(
        std::string_view argument, const std::string& file_path, uint32_t line_number,
        uint32_t directive_end_line
    ) {
        std::vector<Token> tokens;
        if (!tokenize(argument, file_path, line_number, tokens) || !expand_macros(tokens)) return false;
        auto invalid = [&]() {
            add_source_error("invalid #line directive", file_path, line_number, 1);
            return false;
        };
        if (tokens.empty() || tokens.size() > 2 || tokens[0].type != TokenType::INT_LITERAL ||
            tokens[0].value.empty()) return invalid();
        uint64_t number = 0;
        for (char c : tokens[0].value) {
            if (c < '0' || c > '9') return invalid();
            const unsigned digit = static_cast<unsigned>(c - '0');
            if (number > (UINT64_C(2147483647) - digit) / 10) return invalid();
            number = number * 10 + digit;
        }
        if (!number || directive_end_line == UINT32_MAX || _source_maps.empty()) return invalid();
        std::string filename = _source_maps.back().presumed_file;
        if (tokens.size() == 2) {
            if (tokens[1].type != TokenType::STRING_LITERAL || tokens[1].value.empty() ||
                tokens[1].value.front() != '"') return invalid();
            filename.clear();
            if (!decode_literal(tokens[1].value, filename) || filename.find('\0') != std::string::npos)
                return invalid();
        }
        auto& map = _source_maps.back();
        map.physical_base = directive_end_line + 1;
        map.presumed_base = static_cast<uint32_t>(number);
        map.presumed_file = std::move(filename);
        return true;
    }

    bool Preprocessor::process_include(
        std::string_view argument, const std::string& file_path, uint32_t line_number
    ) {
        std::string expanded_text;
        std::string_view text = trim(argument);
        if (!text.empty() && text.front() != '"' && text.front() != '<') {
            std::vector<Token> tokens;
            if (!tokenize(text, file_path, line_number, tokens) || !expand_macros(tokens)) {
                return false;
            }
            for (const auto& token : tokens) {
                expanded_text += token.value;
            }
            text = trim(expanded_text);
        }

        if (text.size() < 3) {
            add_source_error("invalid include path", file_path, line_number, 1);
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
            add_source_error("invalid include path", file_path, line_number, 1);
            return false;
        }

        std::string resolved_path;
        if (!resolve_include_path(include_path, file_path, system_only, resolved_path)) {
            add_source_error("cannot resolve include '" + include_path + "'", file_path, line_number, 1);
            return false;
        }

        return process_file(resolved_path, system_only);
    }

    bool Preprocessor::process_pragma(
        std::string_view argument, const std::string& file_path, uint32_t line_number,
        const Token* invocation
    ) {
        const std::string_view text = trim(argument);

        if (text == "once") {
            _once_files.insert(normalize_path(file_path));
            return true;
        }

        std::vector<Token> parts;
        if (!tokenize(text, file_path, line_number, parts)) return false;
        if (invocation) {
            for (auto& part : parts) {
                part.file = invocation->file;
                part.line = invocation->line;
                part.column = invocation->column;
            }
        }
        if (!expand_macros(parts)) return false;
        if (!parts.empty() && parts[0].value == "pack") {
            auto invalid = [&]() {
                add_source_error("invalid #pragma pack", file_path, line_number, 1);
                return false;
            };
            if (parts.size() < 3 || parts[1].type != TokenType::LPAREN ||
                parts.back().type != TokenType::RPAREN) {
                return invalid();
            }
            if (parts.size() == 3) {
                _packing = 8;
                return true;
            }
            const auto value = [](const Token& token) -> uint8_t {
                if (token.value == "1") return 1;
                if (token.value == "2") return 2;
                if (token.value == "4") return 4;
                if (token.value == "8") return 8;
                if (token.value == "16") return 16;
                return 0;
            };
            if (parts.size() == 4 && value(parts[2])) {
                _packing = value(parts[2]);
                return true;
            }
            if (parts[2].value == "push" || parts[2].value == "pop") {
                const bool push = parts[2].value == "push";
                std::string label;
                uint8_t new_packing = 0;
                size_t index = 3;
                while (index + 1 < parts.size()) {
                    if (parts[index].type != TokenType::COMMA || index + 2 >= parts.size()) return invalid();
                    const Token& arg = parts[index + 1];
                    if (arg.type == TokenType::IDENTIFIER && label.empty() && !new_packing) {
                        label = arg.value;
                    }
                    else if (arg.type == TokenType::INT_LITERAL && !new_packing && value(arg)) {
                        new_packing = value(arg);
                    }
                    else return invalid();
                    index += 2;
                }
                if (index != parts.size() - 1) return invalid();
                if (push) {
                    _packing_stack.emplace_back(label, _packing);
                }
                else if (!label.empty()) {
                    size_t found = _packing_stack.size();
                    while (found && _packing_stack[found - 1].first != label) --found;
                    if (found) {
                        _packing = _packing_stack[found - 1].second;
                        _packing_stack.resize(found - 1);
                    }
                }
                else {
                    if (_packing_stack.empty()) {
                        add_source_error("#pragma pack(pop) without push", file_path, line_number, 1);
                        return false;
                    }
                    _packing = _packing_stack.back().second;
                    _packing_stack.pop_back();
                }
                if (new_packing) _packing = new_packing;
                return true;
            }
            return invalid();
        }

        add_source_error("unsupported pragma", file_path, line_number, 1);
        return true;
    }

    bool Preprocessor::tokenize(
        std::string_view text,
        const std::string& file,
        uint32_t line,
        std::vector<Token>& result,
        bool logical_lines
    ) {
        Lexer lexer(text, file, line, 1);
        bool ok = true;
        uint32_t previous_line = line;
        uint32_t previous_end = 1;
        bool first = true;
        while (true) {
            Token token = lexer.get_next_token();
            if (token.type == TokenType::END_OF_FILE) {
                break;
            }
            token.leading_space = !first && (token.line != previous_line || token.column > previous_end);
            previous_line = token.line;
            previous_end = token.column + static_cast<uint32_t>(token.value.size());
            first = false;
            if (logical_lines) {
                const uint32_t line_number = physical_line(token.line, token.column);
                token.column = physical_column(token.line, token.column);
                token.line = line_number;
            }
            presumed_location(token.file, token.line);
            if (token.type == TokenType::ERROR_TOKEN) {
                add_error("invalid token '" + token.value + "'", token.file, token.line, token.column);
                ok = false;
                continue;
            }
            result.push_back(std::move(token));
        }
        return ok;
    }

    bool Preprocessor::process_define(
        std::string_view argument, const std::string& file_path, uint32_t line_number
    ) {
        const std::string_view text = trim(argument);
        if (text.empty() || !is_identifier_start(text.front())) {
            add_source_error("expected macro name", file_path, line_number, 1);
            return true;
        }
        size_t pos = 1;
        while (pos < text.size() && is_identifier_char(text[pos])) {
            ++pos;
        }
        const std::string name(text.substr(0, pos));
        if (name == "__FILE__" || name == "__LINE__" || name == "defined" || name == "__VA_ARGS__" ||
            name == "__VA_OPT__" || name == "__has_include") {
            add_source_error("reserved macro name: " + name, file_path, line_number, 1);
            return true;
        }
        Macro macro{};
        if (pos < text.size() && text[pos] == '(') {
            macro.function_like = true;
            ++pos;
            auto skip_space = [&]() {
                while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos]))) {
                    ++pos;
                }
            };
            skip_space();
            if (pos < text.size() && text[pos] == ')') {
                ++pos;
            }
            else {
                while (true) {
                    skip_space();
                    if (text.substr(pos, 3) == "...") {
                        macro.variadic = true;
                        pos += 3;
                        skip_space();
                        if (pos >= text.size() || text[pos++] != ')') {
                            add_source_error(
                                "expected ')' after ... in macro parameters", file_path, line_number, 1
                            );
                            return true;
                        }
                        break;
                    }
                    if (pos >= text.size() || !is_identifier_start(text[pos])) {
                        add_source_error("invalid macro parameter", file_path, line_number, 1);
                        return true;
                    }
                    size_t start = pos++;
                    while (pos < text.size() && is_identifier_char(text[pos])) {
                        ++pos;
                    }
                    std::string parameter(text.substr(start, pos - start));
                    if (parameter == "__VA_ARGS__" || parameter == "__VA_OPT__" ||
                        std::find(macro.parameters.begin(), macro.parameters.end(), parameter) !=
                            macro.parameters.end()) {
                        add_source_error(
                            "duplicate or reserved macro parameter: " + parameter, file_path, line_number, 1
                        );
                        return true;
                    }
                    macro.parameters.push_back(std::move(parameter));
                    skip_space();
                    if (pos < text.size() && text[pos] == ')') {
                        ++pos;
                        break;
                    }
                    if (pos >= text.size() || text[pos++] != ',') {
                        add_source_error("expected ',' or ')' in macro parameters", file_path, line_number, 1);
                        return true;
                    }
                }
            }
        }
        else if (pos < text.size() && !std::isspace(static_cast<unsigned char>(text[pos]))) {
            add_source_error("expected whitespace after macro name", file_path, line_number, 1);
            return true;
        }
        if (!tokenize(trim(text.substr(pos)), file_path, line_number, macro.replacement)) {
            add_source_error("invalid macro replacement", file_path, line_number, 1);
            return true;
        }
        const auto& replacement = macro.replacement;
        for (size_t i = 0; i < replacement.size(); ++i) {
            const auto& tok = replacement[i];
            if (tok.type == TokenType::PP_PASTE && (i == 0 || i + 1 == replacement.size())) {
                add_source_error("## cannot appear at either end of a macro", file_path, line_number, 1);
                return true;
            }
            if (tok.type == TokenType::PP_HASH) {
                bool parameter =
                    i + 1 < replacement.size() &&
                    (std::find(macro.parameters.begin(), macro.parameters.end(), replacement[i + 1].value) !=
                         macro.parameters.end() ||
                     (macro.variadic && (replacement[i + 1].value == "__VA_ARGS__" ||
                                         replacement[i + 1].value == "__VA_OPT__")));
                if (macro.function_like && !parameter) {
                    add_source_error("# must be followed by a macro parameter", file_path, line_number, 1);
                    return true;
                }
            }
            if (!macro.variadic && (tok.value == "__VA_ARGS__" || tok.value == "__VA_OPT__")) {
                add_source_error(tok.value + " requires a variadic macro", file_path, line_number, 1);
                return true;
            }
            if (tok.value == "__VA_OPT__") {
                if (i + 1 >= replacement.size() || replacement[i + 1].type != TokenType::LPAREN) {
                    add_source_error("expected '(' after __VA_OPT__", file_path, line_number, 1);
                    return true;
                }
                size_t cursor = i + 2;
                unsigned level = 1;
                while (cursor < replacement.size() && level) {
                    if (replacement[cursor].value == "__VA_OPT__") {
                        add_source_error("nested __VA_OPT__ is not allowed", file_path, line_number, 1);
                        return true;
                    }
                    if (replacement[cursor].type == TokenType::LPAREN) {
                        ++level;
                    }
                    if (replacement[cursor].type == TokenType::RPAREN) {
                        --level;
                    }
                    ++cursor;
                }
                if (level) {
                    add_source_error("unterminated __VA_OPT__", file_path, line_number, 1);
                    return true;
                }
            }
        }
        auto existing = _macros.find(name);
        if (existing != _macros.end()) {
            const auto& old = existing->second;
            bool same = old.function_like == macro.function_like && old.variadic == macro.variadic &&
                        old.parameters == macro.parameters &&
                        old.replacement.size() == macro.replacement.size();
            for (size_t i = 0; same && i < old.replacement.size(); ++i) {
                same = old.replacement[i].type == macro.replacement[i].type &&
                       old.replacement[i].value == macro.replacement[i].value &&
                       (i == 0 || old.replacement[i].leading_space == macro.replacement[i].leading_space);
            }
            if (!same) {
                add_source_error("incompatible macro redefinition: " + name, file_path, line_number, 1);
            }
            return true;
        }
        _macros[name] = std::move(macro);
        ++_macro_revision;
        return true;
    }

    bool Preprocessor::append_tokens_from_text(
        std::string_view text, const std::string& file_path, uint32_t line_number
    ) {
        std::vector<Token> tokens;
        tokenize(text, file_path, line_number, tokens, true);
        if (!expand_macros(tokens)) {
            return false;
        }
        for (size_t i = 0; i < tokens.size(); ++i) {
            Token& token = tokens[i];
            if (token.type == TokenType::IDENTIFIER && token.value == "_Pragma") {
                if (i + 3 >= tokens.size() || tokens[i + 1].type != TokenType::LPAREN ||
                    tokens[i + 2].type != TokenType::STRING_LITERAL ||
                    tokens[i + 2].value.size() < 2 || tokens[i + 2].value.front() != '"' ||
                    tokens[i + 3].type != TokenType::RPAREN) {
                    add_error("_Pragma requires one ordinary string literal in parentheses",
                              token.file, token.line, token.column);
                    return false;
                }
                const std::string& literal = tokens[i + 2].value;
                std::string argument;
                // Destringization removes only escapes for backslash and quote;
                // other escape sequences remain part of the pragma text.
                for (size_t j = 1; j + 1 < literal.size(); ++j) {
                    if (literal[j] == '\\' && j + 2 < literal.size() &&
                        (literal[j + 1] == '\\' || literal[j + 1] == '"')) ++j;
                    argument += literal[j];
                }
                const size_t before = _errors.size();
                // Keep the physical file for pragma once. The token already
                // holds the presumed location, so use it for any diagnostics.
                const bool ok = process_pragma(argument, file_path, 0, &token);
                for (size_t e = before; e < _errors.size(); ++e) {
                    _errors[e].file = token.file;
                    _errors[e].line = token.line;
                    _errors[e].column = token.column;
                }
                if (!ok) return false;
                i += 3;
                continue;
            }
            token.packing = _packing;
            _tokens.push_back(std::move(token));
        }
        return true;
    }

    bool Preprocessor::expand_macros(std::vector<Token>& tokens) {
        std::vector<ExpansionToken> work;
        for (auto& token : tokens) {
            work.push_back(ExpansionToken{ std::move(token), {} });
        }
        if (!expand_sequence(work, 0)) {
            return false;
        }
        tokens.clear();
        for (auto& token : work) {
            tokens.push_back(std::move(token.token));
        }
        return true;
    }

    bool Preprocessor::expand_sequence(std::vector<ExpansionToken>& tokens, unsigned depth) {
        if (tokens.empty()) {
            return true;
        }
        if (depth > 128) {
            if (!tokens.empty()) {
                add_error(
                    "macro expansion nesting limit exceeded",
                    tokens.front().token.file,
                    tokens.front().token.line,
                    tokens.front().token.column
                );
            }
            return false;
        }
        size_t steps = 0;
        for (size_t i = 0; i < tokens.size();) {
            if (++steps > 1000000 || tokens.size() > 1000000) {
                const auto& t = tokens[i].token;
                add_error("macro expansion limit exceeded", t.file, t.line, t.column);
                return false;
            }
            const ExpansionToken invocation = tokens[i];
            const std::string name = invocation.token.value;
            if (name.empty() || !is_identifier_start(name.front()) ||
                !std::all_of(name.begin(), name.end(), is_identifier_char) || invocation.hidden.count(name)) {
                ++i;
                continue;
            }
            // defined operands are names, not macro arguments to expand.
            if (_conditional_expansion && name == "defined" && i + 1 < tokens.size()) {
                if (tokens[i + 1].token.type == TokenType::LPAREN) {
                    size_t end = i + 2;
                    while (end < tokens.size() && tokens[end].token.type != TokenType::RPAREN) {
                        ++end;
                    }
                    i = end < tokens.size() ? end + 1 : end;
                }
                else {
                    i += 2;
                }
                continue;
            }
            // __has_include has special header-name tokenization. Preserve its
            // operand until the conditional evaluator resolves it; otherwise a
            // macro named like a component of <some/path> would be expanded.
            if (_conditional_expansion && name == "__has_include" && i + 1 < tokens.size() &&
                tokens[i + 1].token.type == TokenType::LPAREN) {
                size_t end = i + 2;
                unsigned nesting = 1;
                while (end < tokens.size() && nesting) {
                    if (tokens[end].token.type == TokenType::LPAREN) {
                        ++nesting;
                    }
                    else if (tokens[end].token.type == TokenType::RPAREN) {
                        --nesting;
                    }
                    ++end;
                }
                i = end;
                continue;
            }
            if (name == "__LINE__" || name == "__FILE__") {
                Token out = invocation.token;
                if (name == "__LINE__") {
                    out.type = TokenType::INT_LITERAL;
                    out.value = std::to_string(out.line);
                }
                else {
                    out.type = TokenType::STRING_LITERAL;
                    out.value = "\"";
                    for (char c : invocation.token.file) {
                        const auto byte = static_cast<unsigned char>(c);
                        if (c == '\\' || c == '"') {
                            out.value += '\\';
                            out.value += c;
                        } else if (byte < 0x20 || byte == 0x7f) {
                            // Three fixed octal digits cannot absorb a following digit.
                            out.value += '\\';
                            out.value += static_cast<char>('0' + ((byte >> 6) & 7));
                            out.value += static_cast<char>('0' + ((byte >> 3) & 7));
                            out.value += static_cast<char>('0' + (byte & 7));
                        } else {
                            out.value += c;
                        }
                    }
                    out.value += '"';
                }
                tokens[i].token = std::move(out);
                ++i;
                continue;
            }
            auto found = _macros.find(name);
            if (found == _macros.end() ||
                (found->second.function_like &&
                 (i + 1 == tokens.size() || tokens[i + 1].token.type != TokenType::LPAREN))) {
                ++i;
                continue;
            }
            const Macro& macro = found->second;
            size_t end = i + 1;
            std::vector<std::vector<ExpansionToken>> args;
            if (macro.function_like) {
                end = i + 2;
                unsigned nesting = 0;
                std::vector<ExpansionToken> current;
                bool closed = false;
                while (end < tokens.size()) {
                    auto t = tokens[end++];
                    if (t.token.type == TokenType::LPAREN) {
                        ++nesting;
                    }
                    else if (t.token.type == TokenType::RPAREN) {
                        if (nesting == 0) {
                            args.push_back(std::move(current));
                            closed = true;
                            break;
                        }
                        --nesting;
                    }
                    else if (t.token.type == TokenType::COMMA && nesting == 0) {
                        args.push_back(std::move(current));
                        current.clear();
                        continue;
                    }
                    current.push_back(std::move(t));
                }
                if (!closed) {
                    add_error(
                        "unterminated macro invocation: " + name,
                        invocation.token.file,
                        invocation.token.line,
                        invocation.token.column
                    );
                    return false;
                }
                if (args.size() == 1 && args[0].empty() && macro.parameters.empty()) {
                    args.clear();
                }
                if ((!macro.variadic && args.size() != macro.parameters.size()) ||
                    (macro.variadic && args.size() < macro.parameters.size())) {
                    add_error(
                        "wrong number of arguments to macro " + name,
                        invocation.token.file,
                        invocation.token.line,
                        invocation.token.column
                    );
                    return false;
                }
            }
            std::unordered_map<std::string, std::vector<ExpansionToken>> raw;
            std::unordered_map<std::string, std::vector<ExpansionToken>> prescanned;
            for (size_t n = 0; n < macro.parameters.size(); ++n) {
                raw[macro.parameters[n]] = args[n];
            }
            if (macro.variadic) {
                std::vector<ExpansionToken> rest;
                for (size_t n = macro.parameters.size(); n < args.size(); ++n) {
                    if (n != macro.parameters.size()) {
                        Token comma{ TokenType::COMMA,
                                     ",",
                                     invocation.token.file,
                                     invocation.token.line,
                                     invocation.token.column };
                        rest.push_back(ExpansionToken{ std::move(comma), {} });
                    }
                    rest.insert(rest.end(), args[n].begin(), args[n].end());
                }
                raw["__VA_ARGS__"] = std::move(rest);
            }
            auto prescan = [&](const std::string& parameter) -> bool {
                if (prescanned.count(parameter)) {
                    return true;
                }
                auto expanded = raw.at(parameter);
                if (!expand_sequence(expanded, depth + 1)) {
                    return false;
                }
                prescanned.emplace(parameter, std::move(expanded));
                return true;
            };
            std::vector<Token> replacement;
            // Expand __VA_OPT__ structurally before substituting parameters.
            for (size_t n = 0; n < macro.replacement.size(); ++n) {
                const Token& t = macro.replacement[n];
                if (t.value != "__VA_OPT__") {
                    replacement.push_back(t);
                    continue;
                }
                if (!macro.variadic || n + 1 >= macro.replacement.size() ||
                    macro.replacement[n + 1].type != TokenType::LPAREN) {
                    add_error(
                        "invalid __VA_OPT__",
                        invocation.token.file,
                        invocation.token.line,
                        invocation.token.column
                    );
                    return false;
                }
                size_t start = n + 2;
                size_t cursor = start;
                unsigned level = 1;
                while (cursor < macro.replacement.size() && level) {
                    if (macro.replacement[cursor].type == TokenType::LPAREN) {
                        ++level;
                    }
                    else if (macro.replacement[cursor].type == TokenType::RPAREN) {
                        --level;
                    }
                    ++cursor;
                }
                if (level) {
                    add_error(
                        "unterminated __VA_OPT__",
                        invocation.token.file,
                        invocation.token.line,
                        invocation.token.column
                    );
                    return false;
                }
                if (!prescan("__VA_ARGS__")) {
                    return false;
                }
                const bool stringify = !replacement.empty() && replacement.back().type == TokenType::PP_HASH;
                if (stringify) {
                    Token marker = replacement.back();
                    replacement.pop_back();
                    marker.type = TokenType::ERROR_TOKEN;
                    marker.value = "<vaopt-string-begin>";
                    replacement.push_back(marker);
                    if (!prescanned.at("__VA_ARGS__").empty()) {
                        replacement.insert(
                            replacement.end(),
                            macro.replacement.begin() + start,
                            macro.replacement.begin() + cursor - 1
                        );
                    }
                    marker.value = "<vaopt-string-end>";
                    replacement.push_back(std::move(marker));
                }
                else if (!prescanned.at("__VA_ARGS__").empty() && start != cursor - 1) {
                    replacement.insert(
                        replacement.end(),
                        macro.replacement.begin() + start,
                        macro.replacement.begin() + cursor - 1
                    );
                }
                else {
                    Token empty{ TokenType::END_OF_FILE,  "",
                                 invocation.token.file,   invocation.token.line,
                                 invocation.token.column, t.leading_space };
                    replacement.push_back(std::move(empty));
                }
                n = cursor - 1;
            }
            std::vector<ExpansionToken> substituted;
            for (size_t n = 0; n < replacement.size(); ++n) {
                Token t = replacement[n];
                if (t.type == TokenType::PP_HASH && macro.function_like) {
                    if (n + 1 >= replacement.size() || !raw.count(replacement[n + 1].value)) {
                        add_error(
                            "invalid # in macro",
                            invocation.token.file,
                            invocation.token.line,
                            invocation.token.column
                        );
                        return false;
                    }
                    const auto& arg = raw.at(replacement[++n].value);
                    std::string value = "\"";
                    bool first = true;
                    for (const auto& part : arg) {
                        if (!first && part.token.leading_space) {
                            value += ' ';
                        }
                        for (char c : part.token.value) {
                            if (c == '\\' || c == '"') {
                                value += '\\';
                            }
                            value += c;
                        }
                        first = false;
                    }
                    value += '"';
                    t.type = TokenType::STRING_LITERAL;
                    t.value = std::move(value);
                    t.file = invocation.token.file;
                    t.line = invocation.token.line;
                    t.column = invocation.token.column;
                    substituted.push_back(ExpansionToken{ std::move(t), {} });
                    continue;
                }
                auto param = raw.find(t.value);
                if (param != raw.end()) {
                    const bool paste =
                        (n > 0 && replacement[n - 1].type == TokenType::PP_PASTE) ||
                        (n + 1 < replacement.size() && replacement[n + 1].type == TokenType::PP_PASTE);
                    if (!paste && !prescan(t.value)) {
                        return false;
                    }
                    const auto& value = paste ? param->second : prescanned.at(t.value);
                    if (value.empty()) {
                        t.type = TokenType::END_OF_FILE;
                        t.value.clear();
                        substituted.push_back(ExpansionToken{ std::move(t), {} });
                    }
                    else {
                        size_t start = substituted.size();
                        substituted.insert(substituted.end(), value.begin(), value.end());
                        substituted[start].token.leading_space = t.leading_space;
                    }
                }
                else {
                    t.file = invocation.token.file;
                    t.line = invocation.token.line;
                    t.column = invocation.token.column;
                    const bool paste_operator = t.type == TokenType::PP_PASTE;
                    substituted.push_back(ExpansionToken{ std::move(t), {}, paste_operator });
                }
            }
            for (size_t n = 0; n < substituted.size();) {
                if (!substituted[n].paste_operator) {
                    ++n;
                    continue;
                }
                if (n == 0 || n + 1 >= substituted.size() ||
                    substituted[n - 1].paste_operator || substituted[n + 1].paste_operator) {
                    add_error(
                        "invalid ## in macro",
                        invocation.token.file,
                        invocation.token.line,
                        invocation.token.column
                    );
                    return false;
                }
                auto left = substituted[n - 1];
                auto right = substituted[n + 1];
                if (left.token.type == TokenType::END_OF_FILE) {
                    right.token.leading_space = left.token.leading_space;
                    left = std::move(right);
                }
                else if (right.token.type != TokenType::END_OF_FILE) {
                    std::string spelling = left.token.value + right.token.value;
                    Lexer lexer(
                        spelling, invocation.token.file, invocation.token.line, invocation.token.column
                    );
                    Token combined = lexer.get_next_token();
                    if (combined.type == TokenType::ERROR_TOKEN ||
                        lexer.get_next_token().type != TokenType::END_OF_FILE || combined.value != spelling) {
                        add_error(
                            "token paste does not form one token: " + spelling,
                            invocation.token.file,
                            invocation.token.line,
                            invocation.token.column
                        );
                        return false;
                    }
                    combined.leading_space = left.token.leading_space;
                    left.token = std::move(combined);
                    for (auto it = left.hidden.begin(); it != left.hidden.end();) {
                        if (!right.hidden.count(*it)) {
                            it = left.hidden.erase(it);
                        }
                        else {
                            ++it;
                        }
                    }
                }
                // Rebuild instead of mutating a vector of hide sets in place:
                // the latter stalled with MSVC Debug iterator checks.
                std::vector<ExpansionToken> pasted;
                pasted.reserve(substituted.size() - 2);
                for (size_t part = 0; part < n - 1; ++part) {
                    pasted.push_back(std::move(substituted[part]));
                }
                pasted.push_back(std::move(left));
                for (size_t part = n + 2; part < substituted.size(); ++part) {
                    pasted.push_back(std::move(substituted[part]));
                }
                substituted = std::move(pasted);
                // The newly pasted token is data, even if its spelling is ##.
                // Continue at the next original paste operator.
            }
            substituted.erase(
                std::remove_if(
                    substituted.begin(),
                    substituted.end(),
                    [](const ExpansionToken& t) { return t.token.type == TokenType::END_OF_FILE; }
                ),
                substituted.end()
            );
            for (size_t n = 0; n < substituted.size(); ++n) {
                if (substituted[n].token.type != TokenType::ERROR_TOKEN ||
                    substituted[n].token.value != "<vaopt-string-begin>") {
                    continue;
                }
                size_t end_marker = n + 1;
                std::string value = "\"";
                bool first = true;
                while (end_marker < substituted.size() &&
                       !(substituted[end_marker].token.type == TokenType::ERROR_TOKEN &&
                         substituted[end_marker].token.value == "<vaopt-string-end>")) {
                    const Token& part = substituted[end_marker++].token;
                    if (!first && part.leading_space) {
                        value += ' ';
                    }
                    for (char c : part.value) {
                        if (c == '\\' || c == '"') {
                            value += '\\';
                        }
                        value += c;
                    }
                    first = false;
                }
                if (end_marker == substituted.size()) {
                    add_error(
                        "invalid __VA_OPT__ stringification",
                        invocation.token.file,
                        invocation.token.line,
                        invocation.token.column
                    );
                    return false;
                }
                value += '"';
                ExpansionToken string = substituted[n];
                string.token.type = TokenType::STRING_LITERAL;
                string.token.value = std::move(value);
                substituted.erase(substituted.begin() + n, substituted.begin() + end_marker + 1);
                substituted.insert(substituted.begin() + n, std::move(string));
            }
            // For function-like macros the hide set is the intersection of the
            // name and closing parenthesis, allowing a replacement to combine
            // with following source tokens without suppressing unrelated rescans.
            auto inherited = invocation.hidden;
            if (macro.function_like) {
                const auto& closing = tokens[end - 1].hidden;
                for (auto it = inherited.begin(); it != inherited.end();) {
                    if (!closing.count(*it)) {
                        it = inherited.erase(it);
                    }
                    else {
                        ++it;
                    }
                }
            }
            for (auto& t : substituted) {
                t.hidden.insert(inherited.begin(), inherited.end());
                t.hidden.insert(name);
            }
            if (!substituted.empty()) {
                substituted.front().token.leading_space = invocation.token.leading_space;
            }
            tokens.erase(tokens.begin() + i, tokens.begin() + end);
            tokens.insert(
                tokens.begin() + i,
                std::make_move_iterator(substituted.begin()),
                std::make_move_iterator(substituted.end())
            );
        }
        return true;
    }

    namespace {

        struct PPValue {
            uint64_t bits = 0;
            bool is_unsigned = false;
        };

        class ConditionalExpression {
        public:
            explicit ConditionalExpression(const std::vector<Token>& tokens) : _tokens(tokens) {
            }

            bool evaluate(bool& result, std::string& error) {
                PPValue value = expression(0, true);
                if (_error.empty() && _position != _tokens.size()) {
                    _error = "unexpected token in #if expression";
                }
                if (!_error.empty()) {
                    error = _error;
                    return false;
                }
                result = value.bits != 0;
                return true;
            }

        private:
            struct DepthGuard {
                explicit DepthGuard(unsigned& depth) : depth(depth) {
                    ++depth;
                }
                ~DepthGuard() {
                    --depth;
                }
                unsigned& depth;
            };

            static int precedence(TokenType type) {
                switch (type) {
                case TokenType::OR_OR:
                    return 1;
                case TokenType::AND_AND:
                    return 2;
                case TokenType::PIPE:
                    return 3;
                case TokenType::CARET:
                    return 4;
                case TokenType::AMPERSAND:
                    return 5;
                case TokenType::EQ:
                case TokenType::NEQ:
                    return 6;
                case TokenType::LT:
                case TokenType::LTE:
                case TokenType::GT:
                case TokenType::GTE:
                    return 7;
                case TokenType::SHIFT_LEFT:
                case TokenType::SHIFT_RIGHT:
                    return 8;
                case TokenType::PLUS:
                case TokenType::MINUS:
                    return 9;
                case TokenType::STAR:
                case TokenType::SLASH:
                case TokenType::PERCENT:
                    return 10;
                default:
                    return -1;
                }
            }

            PPValue primary(bool execute) {
                if (_depth >= 256) {
                    _error = "#if expression nesting limit exceeded";
                    return {};
                }
                DepthGuard guard(_depth);
                if (_position >= _tokens.size()) {
                    _error = "expected operand in #if expression";
                    return {};
                }
                const Token t = _tokens[_position++];
                if (t.type == TokenType::LPAREN) {
                    PPValue result = expression(0, execute);
                    if (_error.empty() &&
                        (_position >= _tokens.size() || _tokens[_position++].type != TokenType::RPAREN)) {
                        _error = "expected ')' in #if expression";
                    }
                    return result;
                }
                if (t.type == TokenType::PLUS || t.type == TokenType::MINUS || t.type == TokenType::BANG ||
                    t.type == TokenType::TILDE) {
                    PPValue v = primary(execute);
                    if (t.type == TokenType::MINUS) {
                        if (execute && !v.is_unsigned && v.bits == (uint64_t{ 1 } << 63)) {
                            _error = "signed overflow in #if expression";
                        }
                        v.bits = uint64_t{ 0 } - v.bits;
                    }
                    if (t.type == TokenType::TILDE) {
                        v.bits = ~v.bits;
                    }
                    if (t.type == TokenType::BANG) {
                        v = PPValue{ v.bits == 0, false };
                    }
                    return v;
                }
                if (t.type == TokenType::INT_LITERAL) {
                    int64_t bits = 0;
                    Type type{};
                    if (!parse_integer_literal(t.value, bits, type)) {
                        _error = "invalid integer literal in #if expression";
                        return {};
                    }
                    const bool suffix_unsigned = t.value.find_first_of("uU") != std::string::npos;
                    return PPValue{ std::bit_cast<uint64_t>(bits), suffix_unsigned || bits < 0 };
                }
                if (t.type == TokenType::CHAR_LITERAL) {
                    std::string value;
                    if (!decode_literal(t.value, value) || value.size() != 1) {
                        _error = "invalid character literal in #if expression";
                        return {};
                    }
                    const unsigned byte = static_cast<unsigned char>(value[0]);
                    const int64_t character = byte < 128 ? byte : static_cast<int64_t>(byte) - 256;
                    return PPValue{ std::bit_cast<uint64_t>(character), false };
                }
                if (!t.value.empty() && is_identifier_start(t.value.front()) &&
                    std::all_of(t.value.begin(), t.value.end(), is_identifier_char)) {
                    return PPValue{ t.value == "true" ? 1u : 0u, false };
                }
                _error = "invalid operand in #if expression";
                return {};
            }

            PPValue expression(int minimum, bool execute) {
                if (_depth >= 256) {
                    _error = "#if expression nesting limit exceeded";
                    return {};
                }
                DepthGuard guard(_depth);
                PPValue left = primary(execute);
                while (_error.empty() && _position < _tokens.size()) {
                    TokenType op = _tokens[_position].type;
                    if (op == TokenType::QUESTION && minimum <= 0) {
                        ++_position;
                        PPValue yes = expression(0, execute && left.bits != 0);
                        if (!_error.empty()) {
                            return {};
                        }
                        if (_position >= _tokens.size() || _tokens[_position++].type != TokenType::COLON) {
                            _error = "expected ':' in #if conditional expression";
                            return {};
                        }
                        PPValue no = expression(0, execute && left.bits == 0);
                        bool unsigned_result = yes.is_unsigned || no.is_unsigned;
                        left = left.bits ? yes : no;
                        left.is_unsigned = unsigned_result;
                        continue;
                    }
                    int prec = precedence(op);
                    if (prec < minimum) {
                        break;
                    }
                    ++_position;
                    bool evaluate_right = execute;
                    if (op == TokenType::AND_AND && !left.bits) {
                        evaluate_right = false;
                    }
                    if (op == TokenType::OR_OR && left.bits) {
                        evaluate_right = false;
                    }
                    PPValue right = expression(prec + 1, evaluate_right);
                    bool uns = left.is_unsigned || right.is_unsigned;
                    int64_t a = std::bit_cast<int64_t>(left.bits);
                    int64_t b = std::bit_cast<int64_t>(right.bits);
                    uint64_t x = left.bits, y = right.bits;
                    if (execute && !uns) {
                        bool overflow = false;
                        if (op == TokenType::PLUS) {
                            overflow = (b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b);
                        }
                        else if (op == TokenType::MINUS) {
                            overflow = (b > 0 && a < INT64_MIN + b) || (b < 0 && a > INT64_MAX + b);
                        }
                        else if (op == TokenType::STAR) {
                            if (a > 0) {
                                overflow = b > 0 ? a > INT64_MAX / b : b < INT64_MIN / a;
                            }
                            else if (a < 0) {
                                overflow = b > 0 ? a < INT64_MIN / b : b < 0 && b < INT64_MAX / a;
                            }
                        }
                        if (overflow) {
                            _error = "signed overflow in #if expression";
                            return {};
                        }
                    }
                    switch (op) {
                    case TokenType::PLUS:
                        left.bits = x + y;
                        break;
                    case TokenType::MINUS:
                        left.bits = x - y;
                        break;
                    case TokenType::STAR:
                        left.bits = x * y;
                        break;
                    case TokenType::SLASH:
                    case TokenType::PERCENT:
                        if (execute && (y == 0 || (!uns && a == INT64_MIN && b == -1))) {
                            _error = "invalid division in #if expression";
                            return {};
                        }
                        if (y == 0 || (!uns && a == INT64_MIN && b == -1)) {
                            left.bits = 0;
                        }
                        else if (uns) {
                            left.bits = op == TokenType::SLASH ? x / y : x % y;
                        }
                        else {
                            left.bits = std::bit_cast<uint64_t>(op == TokenType::SLASH ? a / b : a % b);
                        }
                        break;
                    case TokenType::SHIFT_LEFT:
                    case TokenType::SHIFT_RIGHT:
                        if (execute &&
                            (y >= 64 || (op == TokenType::SHIFT_LEFT && !left.is_unsigned &&
                                         (a < 0 || x > (static_cast<uint64_t>(INT64_MAX) >> y))))) {
                            _error = "invalid shift in #if expression";
                            return {};
                        }
                        if (y >= 64) {
                            left.bits = 0;
                        }
                        else if (op == TokenType::SHIFT_LEFT) {
                            left.bits = x << y;
                        }
                        else if (!left.is_unsigned && a < 0 && y) {
                            left.bits = (x >> y) | (~uint64_t{ 0 } << (64 - y));
                        }
                        else {
                            left.bits = x >> y;
                        }
                        uns = left.is_unsigned;
                        break;
                    case TokenType::AMPERSAND:
                        left.bits = x & y;
                        break;
                    case TokenType::PIPE:
                        left.bits = x | y;
                        break;
                    case TokenType::CARET:
                        left.bits = x ^ y;
                        break;
                    case TokenType::EQ:
                        left.bits = x == y;
                        uns = false;
                        break;
                    case TokenType::NEQ:
                        left.bits = x != y;
                        uns = false;
                        break;
                    case TokenType::LT:
                        left.bits = uns ? x < y : a < b;
                        uns = false;
                        break;
                    case TokenType::LTE:
                        left.bits = uns ? x <= y : a <= b;
                        uns = false;
                        break;
                    case TokenType::GT:
                        left.bits = uns ? x > y : a > b;
                        uns = false;
                        break;
                    case TokenType::GTE:
                        left.bits = uns ? x >= y : a >= b;
                        uns = false;
                        break;
                    case TokenType::AND_AND:
                        left.bits = x && y;
                        uns = false;
                        break;
                    case TokenType::OR_OR:
                        left.bits = x || y;
                        uns = false;
                        break;
                    default:
                        _error = "invalid operator in #if expression";
                        return {};
                    }
                    left.is_unsigned = uns;
                }
                return left;
            }

            const std::vector<Token>& _tokens;
            size_t _position = 0;
            unsigned _depth = 0;
            std::string _error;
        };

    } // namespace

    bool Preprocessor::evaluate_condition(
        std::string_view text, const std::string& file, uint32_t line, bool& result
    ) {
        std::vector<Token> tokens;
        if (!tokenize(text, file, line, tokens)) {
            return false;
        }
        // Expansion preserves defined and __has_include operands. Doing it
        // first also avoids evaluating operators in unused macro arguments.
        struct ConditionExpansionGuard {
            bool& state;
            bool previous;
            ~ConditionExpansionGuard() {
                state = previous;
            }
        } guard{ _conditional_expansion, _conditional_expansion };
        _conditional_expansion = true;
        if (!expand_macros(tokens)) {
            return false;
        }
        for (size_t i = 0; i < tokens.size();) {
            if (tokens[i].value != "defined") {
                ++i;
                continue;
            }
            size_t end = i + 1;
            bool paren = end < tokens.size() && tokens[end].type == TokenType::LPAREN;
            if (paren) {
                ++end;
            }
            if (end >= tokens.size() || tokens[end].value.empty() ||
                !is_identifier_start(tokens[end].value.front()) ||
                !std::all_of(tokens[end].value.begin(), tokens[end].value.end(), is_identifier_char)) {
                add_source_error("expected identifier after defined", file, line, 1);
                return false;
            }
            bool value = is_defined(tokens[end++].value);
            if (paren && (end >= tokens.size() || tokens[end++].type != TokenType::RPAREN)) {
                add_source_error("expected ')' after defined", file, line, 1);
                return false;
            }
            Token replacement = tokens[i];
            replacement.type = TokenType::INT_LITERAL;
            replacement.value = value ? "1" : "0";
            tokens.erase(tokens.begin() + i, tokens.begin() + end);
            tokens.insert(tokens.begin() + i, std::move(replacement));
            ++i;
        }
        auto resolve_has_include = [&]() -> bool {
            for (size_t i = 0; i < tokens.size();) {
                if (tokens[i].value != "__has_include") {
                    ++i;
                    continue;
                }
                if (i + 1 >= tokens.size() || tokens[i + 1].type != TokenType::LPAREN) {
                    add_source_error("expected '(' after __has_include", file, line, 1);
                    return false;
                }
                size_t end = i + 2;
                unsigned level = 1;
                while (end < tokens.size() && level) {
                    if (tokens[end].type == TokenType::LPAREN) {
                        ++level;
                    }
                    if (tokens[end].type == TokenType::RPAREN) {
                        --level;
                    }
                    ++end;
                }
                if (level) {
                    add_source_error("unterminated __has_include", file, line, 1);
                    return false;
                }
                std::vector<Token> arg(tokens.begin() + i + 2, tokens.begin() + end - 1);
                if (!arg.empty() && arg.front().type != TokenType::STRING_LITERAL &&
                    arg.front().type != TokenType::LT && !expand_macros(arg)) {
                    return false;
                }
                std::string path;
                bool system = false;
                if (arg.size() == 1 && arg[0].type == TokenType::STRING_LITERAL &&
                    !arg[0].value.empty() && arg[0].value.front() == '"') {
                    path = arg[0].value.substr(1, arg[0].value.size() - 2);
                }
                else if (
                    arg.size() >= 3 && arg.front().type == TokenType::LT && arg.back().type == TokenType::GT
                ) {
                    system = true;
                    for (size_t j = 1; j + 1 < arg.size(); ++j) {
                        path += arg[j].value;
                    }
                }
                else {
                    add_source_error("invalid __has_include argument", file, line, 1);
                    return false;
                }
                std::string resolved;
                bool found = resolve_include_path(path, file, system, resolved);
                Token replacement = tokens[i];
                replacement.type = TokenType::INT_LITERAL;
                replacement.value = found ? "1" : "0";
                tokens.erase(tokens.begin() + i, tokens.begin() + end);
                tokens.insert(tokens.begin() + i, std::move(replacement));
                ++i;
            }
            return true;
        };
        if (!resolve_has_include()) {
            return false;
        }
        std::string error;
        ConditionalExpression parser(tokens);
        if (!parser.evaluate(result, error)) {
            add_source_error(error, file, line, 1);
            return false;
        }
        return true;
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
            const fs::path local_path = fs::path(get_directory(including_file)) / fs::path(include_text);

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

        out_source.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());

        return true;
    }

    void Preprocessor::add_error(
        const std::string& message, const std::string& file, uint32_t line, uint32_t column
    ) {
        _errors.push_back(CompileError{ message, file, line, column });
    }

} // namespace oscc::frontend