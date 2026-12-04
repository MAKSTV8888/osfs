#include <oscc/frontend/lexer.h>

#include <cctype>

namespace oscc::frontend {

    Lexer::Lexer(
        std::string_view source_code,
        std::string file_name,
        uint32_t start_line,
        uint32_t start_column
    )
        : _source(source_code),
        _file_name(std::move(file_name)),
        _position(0),
        _line(start_line),
        _column(start_column) {
    }

    char Lexer::peek(size_t offset) const {
        const size_t index = _position + offset;
        if (index >= _source.size()) {
            return '\0';
        }

        return _source[index];
    }

    char Lexer::advance() {
        const char current = peek();
        if (current == '\0') {
            return '\0';
        }

        ++_position;

        if (current == '\n') {
            ++_line;
            _column = 1;
        }
        else {
            ++_column;
        }

        return current;
    }

    bool Lexer::match(char expected) {
        if (peek() != expected) {
            return false;
        }

        advance();
        return true;
    }

    void Lexer::skip_whitespace() {
        while (true) {
            const char current = peek();
            if (current == '\0') {
                return;
            }

            if (!std::isspace(static_cast<unsigned char>(current))) {
                return;
            }

            advance();
        }
    }

    void Lexer::skip_line_comment() {
        while (peek() != '\0' && peek() != '\n') {
            advance();
        }
    }

    bool Lexer::skip_block_comment() {
        while (peek() != '\0') {
            if (peek() == '*' && peek(1) == '/') {
                advance();
                advance();
                return true;
            }

            advance();
        }
        return false;
    }

    bool Lexer::skip_ignored(uint32_t& error_line, uint32_t& error_column) {
        while (true) {
            skip_whitespace();

            if (peek() == '/' && peek(1) == '/') {
                advance();
                advance();
                skip_line_comment();
                continue;
            }

            if (peek() == '/' && peek(1) == '*') {
                error_line = _line;
                error_column = _column;
                advance();
                advance();
                if (!skip_block_comment()) {
                    return false;
                }
                continue;
            }

            return true;
        }
    }

    TokenType Lexer::keyword_type(std::string_view text) const {
        static const struct {
            std::string_view text;
            TokenType type;
        } keywords[] = {
            // Type keywords
            { "void",     TokenType::VOID },
            { "bool",     TokenType::BOOL },
            { "_Bool",    TokenType::BOOL },
            { "char",     TokenType::CHAR },
            { "short",    TokenType::SHORT },
            { "int",      TokenType::INT },
            { "long",     TokenType::LONG },
            { "float",    TokenType::FLOAT },
            { "double",   TokenType::DOUBLE },
            { "unsigned", TokenType::UNSIGNED },
            { "signed",   TokenType::SIGNED },

            // Type qualifiers and storage
            { "const",    TokenType::CONST },
            { "volatile", TokenType::VOLATILE },
            { "static",   TokenType::STATIC },
            { "extern",   TokenType::EXTERN },
            { "typedef",  TokenType::TYPEDEF },

            // Composite types
            { "struct",   TokenType::STRUCT },
            { "union",    TokenType::UNION },
            { "enum",     TokenType::ENUM },
            { "class",    TokenType::CLASS },

            // Control flow
            { "if",       TokenType::IF },
            { "else",     TokenType::ELSE },
            { "while",    TokenType::WHILE },
            { "do",       TokenType::DO },
            { "for",      TokenType::FOR },
            { "break",    TokenType::BREAK },
            { "continue", TokenType::CONTINUE },
            { "return",   TokenType::RETURN },
            { "goto",     TokenType::GOTO },
            { "switch",   TokenType::SWITCH },
            { "case",     TokenType::CASE },
            { "default",  TokenType::DEFAULT },

            // Literals
            { "true",     TokenType::TRUE },
            { "false",    TokenType::FALSE },
            { "nullptr",  TokenType::NULLPTR },
            { "sizeof",   TokenType::SIZEOF },
            { "alignof",  TokenType::ALIGNOF },
            { "_Alignof", TokenType::ALIGNOF },
            { "static_assert", TokenType::STATIC_ASSERT },
            { "_Static_assert", TokenType::STATIC_ASSERT },
        };

        for (const auto& keyword : keywords) {
            if (text == keyword.text) {
                return keyword.type;
            }
        }

        return TokenType::IDENTIFIER;
    }

    Token Lexer::make_token(TokenType type, std::string value, uint32_t line, uint32_t column) const {
        return Token{ type, std::move(value), _file_name, line, column };
    }

    Token Lexer::make_error_token(std::string value, uint32_t line, uint32_t column) const {
        return make_token(TokenType::ERROR_TOKEN, std::move(value), line, column);
    }

    Token Lexer::identifier_or_keyword() {
        const uint32_t start_line = _line;
        const uint32_t start_column = _column;

        std::string value;

        while (true) {
            const char current = peek();
            if (std::isalnum(static_cast<unsigned char>(current)) || current == '_') {
                value.push_back(advance());
            }
            else {
                break;
            }
        }

        TokenType type = keyword_type(value);

        return make_token(type, std::move(value), start_line, start_column);
    }

    Token Lexer::number() {
        const uint32_t start_line = _line;
        const uint32_t start_column = _column;
        std::string value;
        bool floating = false;

        const bool hex = peek() == '0' && (peek(1) == 'x' || peek(1) == 'X');
        const bool binary = peek() == '0' && (peek(1) == 'b' || peek(1) == 'B');

        if (hex || binary) {
            value.push_back(advance());
            value.push_back(advance());
        }

        const auto digit = [&](char c) {
            return hex
                ? std::isxdigit(static_cast<unsigned char>(c)) != 0
                : std::isdigit(static_cast<unsigned char>(c)) != 0;
        };

        while (digit(peek())) {
            value.push_back(advance());
        }

        if (!binary && peek() == '.') {
            floating = true;
            value.push_back(advance());

            while (digit(peek())) {
                value.push_back(advance());
            }
        }

        const bool exponent = hex ? (peek() == 'p' || peek() == 'P') : (peek() == 'e' || peek() == 'E');
        if (!binary && exponent) {
            floating = true;
            value.push_back(advance());

            if (peek() == '+' || peek() == '-') {
                value.push_back(advance());
            }
            while (std::isdigit(static_cast<unsigned char>(peek()))) {
                value.push_back(advance());
            }
        }

        while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_') {
            value.push_back(advance());
        }

        return make_token(
            floating ? TokenType::FLOAT_LITERAL : TokenType::INT_LITERAL,
            std::move(value),
            start_line,
            start_column
        );
    }

    Token Lexer::character() {
        const uint32_t start_line = _line;
        const uint32_t start_column = _column;

        std::string value;
        value.push_back(advance());

        if (peek() == '\0' || peek() == '\n' || peek() == '\r') {
            return make_error_token(std::move(value), start_line, start_column);
        }

        if (peek() == '\\') {
            value.push_back(advance());

            if (peek() == '\0' || peek() == '\n' || peek() == '\r') {
                return make_error_token(std::move(value), start_line, start_column);
            }

            const char escape = advance();
            value.push_back(escape);
            if (escape == 'x') {
                while (std::isxdigit(static_cast<unsigned char>(peek()))) {
                    value.push_back(advance());
                }
            }
            else if (escape == 'u' || escape == 'U') {
                const int digits = escape == 'u' ? 4 : 8;
                for (int i = 0; i < digits && std::isxdigit(static_cast<unsigned char>(peek())); ++i) {
                    value.push_back(advance());
                }
            }
            else if (escape >= '0' && escape <= '7') {
                for (int i = 0; i < 2 && peek() >= '0' && peek() <= '7'; ++i) {
                    value.push_back(advance());
                }
            }
        }
        else {
            value.push_back(advance());
        }

        if (peek() != '\'') {
            return make_error_token(std::move(value), start_line, start_column);
        }

        value.push_back(advance());

        return make_token(TokenType::CHAR_LITERAL, std::move(value), start_line, start_column);
    }

    Token Lexer::string_literal() {
        const uint32_t start_line = _line;
        const uint32_t start_column = _column;

        std::string value;
        value.push_back(advance());

        while (peek() != '\0' && peek() != '\n' && peek() != '\r' && peek() != '"') {
            if (peek() == '\\') {
                value.push_back(advance());

                if (peek() == '\0' || peek() == '\n' || peek() == '\r') {
                    break;
                }

                value.push_back(advance());
            }
            else {
                value.push_back(advance());
            }
        }

        if (peek() != '"') {
            return make_error_token(std::move(value), start_line, start_column);
        }

        value.push_back(advance());

        return make_token(TokenType::STRING_LITERAL, std::move(value), start_line, start_column);
    }

    Token Lexer::get_next_token() {
        uint32_t error_line = 0, error_column = 0;
        if (!skip_ignored(error_line, error_column)) {
            return make_error_token("unterminated block comment", error_line, error_column);
        }

        const uint32_t start_line = _line;
        const uint32_t start_column = _column;
        const char current = peek();

        if (current == '\0') {
            if (_position < _source.size()) {
                // advance() treats NUL as end-of-input; consume this byte
                // explicitly so callers can continue after the error.
                ++_position;
                ++_column;
                return make_error_token("NUL byte", start_line, start_column);
            }
            return make_token(TokenType::END_OF_FILE, "", start_line, start_column);
        }

        // A C11 UTF-8 string prefix is part of the preprocessing token,
        // including for macro stringification and token pasting.
        if (current == 'u' && peek(1) == '8' && peek(2) == '"') {
            advance();
            advance();
            Token token = string_literal();
            token.value.insert(0, "u8");
            token.line = start_line;
            token.column = start_column;
            return token;
        }

        if (std::isalpha(static_cast<unsigned char>(current)) || current == '_') {
            return identifier_or_keyword();
        }

        if (std::isdigit(static_cast<unsigned char>(current))) {
            return number();
        }

        if (current == '\'') {
            return character();
        }

        if (current == '"') {
            return string_literal();
        }

        if (current == '.' && std::isdigit(static_cast<unsigned char>(peek(1)))) {
            return number();
        }

        // Alternative C punctuator spellings retain their original spelling
        // for macro stringification while sharing the ordinary token kinds.
        if (current == '%' && peek(1) == ':' && peek(2) == '%' && peek(3) == ':') {
            advance(); advance(); advance(); advance();
            return make_token(TokenType::PP_PASTE, "%:%:", start_line, start_column);
        }
        if (current == '%' && peek(1) == ':') {
            advance(); advance();
            return make_token(TokenType::PP_HASH, "%:", start_line, start_column);
        }
        if (current == '<' && (peek(1) == ':' || peek(1) == '%')) {
            const char next = peek(1);
            advance(); advance();
            return make_token(next == ':' ? TokenType::LBRACKET : TokenType::LBRACE,
                              next == ':' ? "<:" : "<%", start_line, start_column);
        }
        if ((current == ':' || current == '%') && peek(1) == '>') {
            advance(); advance();
            return make_token(current == ':' ? TokenType::RBRACKET : TokenType::RBRACE,
                              current == ':' ? ":>" : "%>", start_line, start_column);
        }

        switch (current) {
        case '#':
            advance();
            if (match('#')) {
                return make_token(TokenType::PP_PASTE, "##", start_line, start_column);
            }
            return make_token(TokenType::PP_HASH, "#", start_line, start_column);

        case '+':
            advance();
            if (match('+')) {
                return make_token(TokenType::PLUS_PLUS, "++", start_line, start_column);
            }
            if (match('=')) {
                return make_token(TokenType::PLUS_ASSIGN, "+=", start_line, start_column);
            }
            return make_token(TokenType::PLUS, "+", start_line, start_column);

        case '-':
            advance();
            if (match('>')) {
                return make_token(TokenType::ARROW, "->", start_line, start_column);
            }
            if (match('-')) {
                return make_token(TokenType::MINUS_MINUS, "--", start_line, start_column);
            }
            if (match('=')) {
                return make_token(TokenType::MINUS_ASSIGN, "-=", start_line, start_column);
            }
            return make_token(TokenType::MINUS, "-", start_line, start_column);

        case '*':
            advance();
            if (match('=')) {
                return make_token(TokenType::STAR_ASSIGN, "*=", start_line, start_column);
            }
            return make_token(TokenType::STAR, "*", start_line, start_column);

        case '/':
            advance();
            if (match('=')) {
                return make_token(TokenType::SLASH_ASSIGN, "/=", start_line, start_column);
            }
            return make_token(TokenType::SLASH, "/", start_line, start_column);

        case '%':
            advance();
            if (match('=')) {
                return make_token(TokenType::PERCENT_ASSIGN, "%=", start_line, start_column);
            }
            return make_token(TokenType::PERCENT, "%", start_line, start_column);

        case '(':
            advance();
            return make_token(TokenType::LPAREN, "(", start_line, start_column);

        case ')':
            advance();
            return make_token(TokenType::RPAREN, ")", start_line, start_column);

        case '{':
            advance();
            return make_token(TokenType::LBRACE, "{", start_line, start_column);

        case '}':
            advance();
            return make_token(TokenType::RBRACE, "}", start_line, start_column);

        case '[':
            advance();
            return make_token(TokenType::LBRACKET, "[", start_line, start_column);

        case ']':
            advance();
            return make_token(TokenType::RBRACKET, "]", start_line, start_column);

        case ';':
            advance();
            return make_token(TokenType::SEMICOLON, ";", start_line, start_column);

        case ',':
            advance();
            return make_token(TokenType::COMMA, ",", start_line, start_column);

        case '.':
            if (peek(1) == '.' && peek(2) == '.') {
                advance();
                advance();
                advance();
                return make_token(TokenType::ELLIPSIS, "...", start_line, start_column);
            }
            advance();
            return make_token(TokenType::DOT, ".", start_line, start_column);

        case '=':
            advance();
            if (match('=')) {
                return make_token(TokenType::EQ, "==", start_line, start_column);
            }
            return make_token(TokenType::ASSIGN, "=", start_line, start_column);

        case '!':
            advance();
            if (match('=')) {
                return make_token(TokenType::NEQ, "!=", start_line, start_column);
            }
            return make_token(TokenType::BANG, "!", start_line, start_column);

        case '<':
            advance();
            if (match('<')) {
                if (match('=')) {
                    return make_token(TokenType::SHIFT_LEFT_ASSIGN, "<<=", start_line, start_column);
                }
                return make_token(TokenType::SHIFT_LEFT, "<<", start_line, start_column);
            }
            if (match('=')) {
                return make_token(TokenType::LTE, "<=", start_line, start_column);
            }
            return make_token(TokenType::LT, "<", start_line, start_column);

        case '>':
            advance();
            if (match('>')) {
                if (match('=')) {
                    return make_token(TokenType::SHIFT_RIGHT_ASSIGN, ">>=", start_line, start_column);
                }
                return make_token(TokenType::SHIFT_RIGHT, ">>", start_line, start_column);
            }
            if (match('=')) {
                return make_token(TokenType::GTE, ">=", start_line, start_column);
            }
            return make_token(TokenType::GT, ">", start_line, start_column);

        case '&':
            advance();
            if (match('&')) {
                return make_token(TokenType::AND_AND, "&&", start_line, start_column);
            }
            if (match('=')) {
                return make_token(TokenType::AMP_ASSIGN, "&=", start_line, start_column);
            }
            return make_token(TokenType::AMPERSAND, "&", start_line, start_column);

        case '|':
            advance();
            if (match('|')) {
                return make_token(TokenType::OR_OR, "||", start_line, start_column);
            }
            if (match('=')) {
                return make_token(TokenType::PIPE_ASSIGN, "|=", start_line, start_column);
            }
            return make_token(TokenType::PIPE, "|", start_line, start_column);

        case '^':
            advance();
            if (match('=')) {
                return make_token(TokenType::CARET_ASSIGN, "^=", start_line, start_column);
            }
            return make_token(TokenType::CARET, "^", start_line, start_column);

        case '~':
            advance();
            return make_token(TokenType::TILDE, "~", start_line, start_column);

        case ':':
            advance();
            if (match(':')) {
                return make_token(TokenType::COLON_COLON, "::", start_line, start_column);
            }
            return make_token(TokenType::COLON, ":", start_line, start_column);

        case '?':
            advance();
            return make_token(TokenType::QUESTION, "?", start_line, start_column);

        default:
            advance();
            return make_error_token(std::string(1, current), start_line, start_column);
        }
    }

} // namespace oscc::frontend