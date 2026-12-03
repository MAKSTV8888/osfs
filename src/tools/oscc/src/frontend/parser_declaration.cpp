#include <oscc/frontend/parser.h>
#include <oscc/frontend/integer_literal.h>
#include <charconv>
#include <system_error>
#include <limits>

namespace oscc::frontend {

    std::unique_ptr<Function> Parser::parse_function(
        Type return_type,
        std::string name,
        uint32_t line,
        uint32_t column
    ) {
        std::vector<Parameter> parameters = parse_parameter_list();

        if (!expect(TokenType::RPAREN)) {
            return nullptr;
        }

        std::unique_ptr<BlockStmt> body = parse_block_statement();
        if (!body) {
            return nullptr;
        }

        auto function = std::make_unique<Function>();
        function->return_type = return_type;
        function->name = std::move(name);
        function->parameters = std::move(parameters);
        function->body = std::move(body);
        function->line = line;
        function->column = column;

        return function;
    }

    std::vector<Parameter> Parser::parse_parameter_list() {
        std::vector<Parameter> parameters;

        if (check(TokenType::RPAREN)) {
            return parameters;
        }

        while (true) {
            if (!is_current_type_start()) {
                add_error(
                    "expected parameter type",
                    _current_token.line,
                    _current_token.column
                );
                parameters.clear();
                return parameters;
            }

            Type type = parse_type();

            if (!check(TokenType::IDENTIFIER)) {
                add_error(
                    "expected parameter name",
                    _current_token.line,
                    _current_token.column
                );
                parameters.clear();
                return parameters;
            }

            std::string name = _current_token.value;
            advance();

            parameters.push_back(Parameter{ type, std::move(name) });

            if (!match(TokenType::COMMA)) {
                break;
            }
        }

        return parameters;
    }

    bool Parser::parse_field_array_bound(uint32_t& size) {
        size = 0;
        if (!match(TokenType::LBRACKET)) return true;
        if (!check(TokenType::INT_LITERAL)) {
            add_error("expected fixed array size for field", _current_token.line, _current_token.column);
            return false;
        }
        int64_t bits = 0;
        Type literal_type{};
        if (!parse_integer_literal(_current_token.value, bits, literal_type) ||
            std::bit_cast<uint64_t>(bits) == 0 || std::bit_cast<uint64_t>(bits) > UINT32_MAX) {
            add_error("field array size must be positive and in range", _current_token.line, _current_token.column);
            return false;
        }
        size = static_cast<uint32_t>(std::bit_cast<uint64_t>(bits));
        advance();
        return expect(TokenType::RBRACKET);
    }

    std::unique_ptr<StructDef> Parser::parse_struct_definition() {
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        if (!expect(TokenType::STRUCT)) {
            return nullptr;
        }

        if (!check(TokenType::IDENTIFIER)) {
            add_error(
                "expected struct name",
                _current_token.line,
                _current_token.column
            );
            return nullptr;
        }

        std::string name = _current_token.value;
        advance();

        if (!expect(TokenType::LBRACE)) {
            return nullptr;
        }

        std::vector<StructField> fields;

        while (!check(TokenType::RBRACE) && !check(TokenType::END_OF_FILE)) {
            Type field_type = parse_type();

            if (!check(TokenType::IDENTIFIER)) {
                add_error(
                    "expected field name",
                    _current_token.line,
                    _current_token.column
                );
                return nullptr;
            }

            std::string field_name = _current_token.value;
            advance();
            uint32_t array_size = 0;
            if (!parse_field_array_bound(array_size)) return nullptr;
            if (!expect(TokenType::SEMICOLON)) return nullptr;

            fields.push_back(StructField{ field_type, std::move(field_name), array_size });
        }

        if (!expect(TokenType::RBRACE)) {
            return nullptr;
        }

        if (!expect(TokenType::SEMICOLON)) {
            return nullptr;
        }

        auto struct_def = std::make_unique<StructDef>();
        struct_def->name = std::move(name);
        struct_def->fields = std::move(fields);
        struct_def->line = line;
        struct_def->column = column;

        return struct_def;
    }

    std::unique_ptr<EnumDef> Parser::parse_enum_definition() {
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        if (!expect(TokenType::ENUM)) {
            return nullptr;
        }

        bool is_class = false;
        if (match(TokenType::CLASS)) {
            is_class = true;
        }

        if (!check(TokenType::IDENTIFIER)) {
            add_error(
                "expected enum name",
                _current_token.line,
                _current_token.column
            );
            return nullptr;
        }

        std::string name = _current_token.value;
        advance();

        if (!expect(TokenType::LBRACE)) {
            return nullptr;
        }

        std::vector<EnumValue> values;
        int64_t next_value = 0;

        while (!check(TokenType::RBRACE) && !check(TokenType::END_OF_FILE)) {
            if (!check(TokenType::IDENTIFIER)) {
                add_error(
                    "expected enum value name",
                    _current_token.line,
                    _current_token.column
                );
                return nullptr;
            }

            std::string value_name = _current_token.value;
            advance();

            int64_t value = next_value;

            if (match(TokenType::ASSIGN)) {
                bool negative = false;

                if (match(TokenType::MINUS)) {
                    negative = true;
                }
                else {
                    match(TokenType::PLUS);
                }

                if (!check(TokenType::INT_LITERAL)) {
                    add_error(
                        "expected integer literal in enum value",
                        _current_token.line,
                        _current_token.column
                    );
                    return nullptr;
                }

                int64_t literal_bits = 0;
                Type literal_type{};
                const bool valid = parse_integer_literal(_current_token.value, literal_bits, literal_type);
                const uint64_t magnitude = std::bit_cast<uint64_t>(literal_bits);
                const uint64_t limit = negative ? uint64_t{INT64_MAX} + 1 : uint64_t{INT64_MAX};
                if (!valid || magnitude > limit) {
                    add_error("enum integer literal is out of range", _current_token.line, _current_token.column);
                    return nullptr;
                }
                value = negative && magnitude == uint64_t{INT64_MAX} + 1 ? INT64_MIN :
                    negative ? -static_cast<int64_t>(magnitude) : static_cast<int64_t>(magnitude);

                advance();
            }

            values.push_back(EnumValue{ std::move(value_name), value });
            const bool at_limit = value == (std::numeric_limits<int64_t>::max)();
            next_value = at_limit ? value : value + 1;

            if (match(TokenType::COMMA)) {
                if (check(TokenType::RBRACE)) {
                    break;
                }
                if (at_limit && check(TokenType::IDENTIFIER)) {
                    // An explicit following value may reset the sequence.
                    const bool has_explicit = _token_index < _tokens.size() && _tokens[_token_index].type == TokenType::ASSIGN;
                    if (!has_explicit) {
                        add_error("enum value is out of range", _current_token.line, _current_token.column);
                        return nullptr;
                    }
                }
                continue;
            }

            break;
        }

        if (!expect(TokenType::RBRACE)) {
            return nullptr;
        }

        if (!expect(TokenType::SEMICOLON)) {
            return nullptr;
        }

        auto enum_def = std::make_unique<EnumDef>();
        enum_def->name = std::move(name);
        enum_def->is_class = is_class;
        enum_def->values = std::move(values);
        enum_def->line = line;
        enum_def->column = column;

        return enum_def;
    }

    std::unique_ptr<UnionDef> Parser::parse_union_definition() {
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        if (!expect(TokenType::UNION)) {
            return nullptr;
        }

        if (!check(TokenType::IDENTIFIER)) {
            add_error(
                "expected union name",
                _current_token.line,
                _current_token.column
            );
            return nullptr;
        }

        std::string name = _current_token.value;
        advance();

        if (!expect(TokenType::LBRACE)) {
            return nullptr;
        }

        std::vector<StructField> fields;

        while (!check(TokenType::RBRACE) && !check(TokenType::END_OF_FILE)) {
            Type field_type = parse_type();

            if (!check(TokenType::IDENTIFIER)) {
                add_error(
                    "expected field name",
                    _current_token.line,
                    _current_token.column
                );
                return nullptr;
            }

            std::string field_name = _current_token.value;
            advance();
            uint32_t array_size = 0;
            if (!parse_field_array_bound(array_size)) return nullptr;
            if (!expect(TokenType::SEMICOLON)) return nullptr;

            fields.push_back(StructField{ field_type, std::move(field_name), array_size });
        }

        if (!expect(TokenType::RBRACE)) {
            return nullptr;
        }

        if (!expect(TokenType::SEMICOLON)) {
            return nullptr;
        }

        auto union_def = std::make_unique<UnionDef>();
        union_def->name = std::move(name);
        union_def->fields = std::move(fields);
        union_def->line = line;
        union_def->column = column;

        return union_def;
    }

    bool Parser::parse_typedef() {
        if (!expect(TokenType::TYPEDEF)) {
            return false;
        }

        Type type = parse_type();

        const bool is_function_pointer_typedef =
            check(TokenType::LPAREN) &&
            _token_index < _tokens.size() &&
            _tokens[_token_index].type == TokenType::STAR;

        if (is_function_pointer_typedef) {
            Type fp_type{ TypeKind::FUNCTION_POINTER, 0, "", false, false, false };
            fp_type.fn_return_type = std::make_shared<Type>(type);

            if (!expect(TokenType::LPAREN)) {
                return false;
            }

            if (!expect(TokenType::STAR)) {
                return false;
            }

            if (!check(TokenType::IDENTIFIER)) {
                add_error(
                    "expected alias name",
                    _current_token.line,
                    _current_token.column
                );
                return false;
            }

            std::string alias = _current_token.value;
            advance();

            if (!expect(TokenType::RPAREN)) {
                return false;
            }

            if (!try_parse_function_pointer_type(fp_type)) {
                return false;
            }

            if (!expect(TokenType::SEMICOLON)) {
                return false;
            }

            _type_aliases.emplace(std::move(alias), std::move(fp_type));
            return true;
        }

        if (!check(TokenType::IDENTIFIER)) {
            add_error(
                "expected alias name",
                _current_token.line,
                _current_token.column
            );
            return false;
        }

        std::string alias = _current_token.value;
        advance();

        if (!expect(TokenType::SEMICOLON)) {
            return false;
        }

        _type_aliases.emplace(std::move(alias), type);
        return true;
    }

} // namespace oscc::frontend