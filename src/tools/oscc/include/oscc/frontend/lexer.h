#pragma once

#include <oscc/frontend/token.h>

#include <string>
#include <string_view>

namespace oscc::frontend {

    // Converts source code into a stream of tokens
    class Lexer {
    public:
        // Initializes lexer state for the given source code and file name
        Lexer(
            std::string_view source_code,
            std::string file_name,
            uint32_t start_line = 1,
            uint32_t start_column = 1
        );

        // Returns the next token from the input stream
        Token get_next_token();

    private:
        // Returns the current character without consuming it
        char peek(size_t offset = 0) const;

        // Consumes and returns the current character
        char advance();

        // Consumes the current character if it matches the expected one
        bool match(char expected);

        // Skips whitespace characters
        void skip_whitespace();

        // Skips a single-line comment
        void skip_line_comment();

        // Skips a block comment
        bool skip_block_comment();

        // Skips all ignored input such as spaces and comments
        bool skip_ignored(uint32_t& error_line, uint32_t& error_column);

        // Reads an identifier or keyword token
        Token identifier_or_keyword();

        // Reads an integer literal token
        Token number();

        // Reads a character literal token
        Token character();

        // Reads a string literal token
        Token string_literal();

        // Resolves identifier text into a keyword token when applicable
        TokenType keyword_type(std::string_view text) const;

        // Creates a regular token
        Token make_token(TokenType type, std::string value, uint32_t line, uint32_t column) const;

        // Creates an error token
        Token make_error_token(std::string value, uint32_t line, uint32_t column) const;

    private:
        std::string_view _source;
        std::string _file_name;
        size_t _position;
        uint32_t _line;
        uint32_t _column;
    };

} // namespace oscc::frontend