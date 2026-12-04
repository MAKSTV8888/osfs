#pragma once

#include <cstdint>
#include <string>

namespace oscc::frontend {

    // Represents all token kinds supported by the current language version
    enum class TokenType {
        // Type keywords
        VOID,
        BOOL,
        CHAR,
        SHORT,
        INT,
        LONG,
        FLOAT,
        DOUBLE,
        UNSIGNED,
        SIGNED,

        // Type qualifiers and storage
        CONST,
        VOLATILE,
        STATIC,
        EXTERN,
        TYPEDEF,

        // Composite types
        STRUCT,
        UNION,
        ENUM,
        CLASS,

        // Control flow
        IF,
        ELSE,
        WHILE,
        DO,
        FOR,
        BREAK,
        CONTINUE,
        RETURN,
        GOTO,
        SWITCH,
        CASE,
        DEFAULT,

        // Literals
        TRUE,
        FALSE,
        NULLPTR,
        SIZEOF,
        ALIGNOF,
        STATIC_ASSERT,

        // Identifiers and literal values
        IDENTIFIER,
        INT_LITERAL,
        FLOAT_LITERAL,
        CHAR_LITERAL,
        STRING_LITERAL,

        // Arithmetic operators
        PLUS,
        PLUS_ASSIGN,
        PLUS_PLUS,
        MINUS,
        MINUS_ASSIGN,
        MINUS_MINUS,
        STAR,
        STAR_ASSIGN,
        SLASH,
        SLASH_ASSIGN,
        PERCENT,
        PERCENT_ASSIGN,

        // Assignment and comparison
        ASSIGN,
        EQ,
        NEQ,
        LT,
        GT,
        LTE,
        GTE,

        // Logical operators
        AND_AND,
        OR_OR,
        BANG,
        AMPERSAND,
        PIPE, CARET, TILDE,
        SHIFT_LEFT, SHIFT_RIGHT,
        AMP_ASSIGN, PIPE_ASSIGN, CARET_ASSIGN, SHIFT_LEFT_ASSIGN, SHIFT_RIGHT_ASSIGN,

        // Punctuation
        LPAREN,
        RPAREN,
        LBRACE,
        RBRACE,
        LBRACKET,
        RBRACKET,
        SEMICOLON,
        COMMA,
        DOT,
        ELLIPSIS,
        ARROW,
        COLON_COLON,
        COLON,
        QUESTION,

        // Preprocessor operators (not valid in ordinary C+ expressions)
        PP_HASH,
        PP_PASTE,

        // Special
        FILE_END,
        END_OF_FILE,
        ERROR_TOKEN
    };

    // Represents a single token extracted from source code
    struct Token {
        // Token kind
        TokenType type;

        // Raw token text
        std::string value;

        // Source file path
        std::string file;

        // 1-based source line
        uint32_t line;

        // 1-based source column
        uint32_t column;

        // Whitespace preceding this token, used by macro stringification.
        bool leading_space = false;

        // Active aggregate packing at this token's expansion site.
        uint8_t packing = 8;
    };

} // namespace oscc::frontend