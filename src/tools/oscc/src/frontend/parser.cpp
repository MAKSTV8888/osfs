#include <oscc/frontend/parser.h>

#include <utility>

namespace oscc::frontend {

    namespace {

        const char* token_name(TokenType type) {
            switch (type) {
            case TokenType::SEMICOLON:
                return ";";

            case TokenType::RPAREN:
                return ")";

            case TokenType::LPAREN:
                return "(";

            case TokenType::RBRACE:
                return "}";

            case TokenType::LBRACE:
                return "{";

            case TokenType::RBRACKET:
                return "]";

            case TokenType::LBRACKET:
                return "[";

            case TokenType::COMMA:
                return ",";

            case TokenType::COLON:
                return ":";

            case TokenType::QUESTION:
                return "?";

            case TokenType::DOT:
                return ".";

            case TokenType::STAR:
                return "*";

            case TokenType::IDENTIFIER:
                return "identifier";

            default:
                return "token";
            }
        }

    } // namespace

    Parser::Parser(std::vector<Token> tokens)
        : _tokens(std::move(tokens)),
        _token_index(0),
        _current_token{ TokenType::END_OF_FILE, "", "", 0, 0 } {
        advance();
    }

    bool Parser::has_errors() const {
        return !_errors.empty();
    }

    const std::vector<CompileError>& Parser::get_errors() const {
        return _errors;
    }

    void Parser::advance() {
        if (_token_index >= _tokens.size()) {
            _current_token = Token{
                TokenType::END_OF_FILE,
                "",
                "",
                0,
                0
            };
            return;
        }

        _current_token = _tokens[_token_index];
        ++_token_index;
    }

    bool Parser::check(TokenType type) const {
        return _current_token.type == type;
    }

    bool Parser::match(TokenType type) {
        if (!check(type)) {
            return false;
        }

        advance();
        return true;
    }

    bool Parser::expect(TokenType type) {
        if (!check(type)) {
            const char* expected_name = token_name(type);

            if (check(TokenType::FILE_END)) {
                add_error(
                    "expected '" + std::string(expected_name) + "' before end of included file",
                    _current_token.line,
                    _current_token.column
                );
                return false;
            }

            if (check(TokenType::END_OF_FILE)) {
                add_error(
                    "expected '" + std::string(expected_name) + "' before end of file",
                    _current_token.line,
                    _current_token.column
                );
                return false;
            }

            add_error(
                "expected '" + std::string(expected_name) + "' before '" + _current_token.value + "'",
                _current_token.line,
                _current_token.column
            );
            return false;
        }

        advance();
        return true;
    }

    Type Parser::parse_type() {
        Type type{ TypeKind::INT, 0, "", false };

        bool has_const = false;
        bool is_alias = false;

        if (match(TokenType::CONST)) {
            has_const = true;
        }

        bool has_unsigned = false;
        bool has_signed = false;

        if (match(TokenType::UNSIGNED)) {
            has_unsigned = true;
        }
        else if (match(TokenType::SIGNED)) {
            has_signed = true;
        }

        if (has_unsigned && has_signed) {
            add_error(
                "type cannot be both signed and unsigned",
                _current_token.line,
                _current_token.column
            );
        }

        if (match(TokenType::INT)) {
            type.kind = TypeKind::INT;
        }
        else if (match(TokenType::CHAR)) {
            type.kind = TypeKind::CHAR;
        }
        else if (match(TokenType::SHORT)) {
            type.kind = TypeKind::SHORT;
            match(TokenType::INT);
        }
        else if (match(TokenType::LONG)) {
            if (match(TokenType::LONG)) {
                type.kind = TypeKind::LONG_LONG;
                match(TokenType::INT);
            } else if (match(TokenType::DOUBLE)) {
                if (has_unsigned || has_signed) add_error("double cannot be signed or unsigned", _current_token.line, _current_token.column);
                type.kind = TypeKind::DOUBLE; // MSVC x64 long double has the same representation.
            } else {
                type.kind = TypeKind::LONG;
                match(TokenType::INT);
            }
        }
        else if (match(TokenType::VOID)) {
            if (has_unsigned || has_signed) {
                add_error(
                    "void cannot be signed or unsigned",
                    _current_token.line,
                    _current_token.column
                );
            }

            type.kind = TypeKind::VOID;
        }
        else if (match(TokenType::BOOL)) {
            if (has_unsigned || has_signed) {
                add_error(
                    "bool cannot be signed or unsigned",
                    _current_token.line,
                    _current_token.column
                );
            }

            type.kind = TypeKind::BOOL;
        }
        else if (match(TokenType::FLOAT)) {
            if (has_unsigned || has_signed) {
                add_error(
                    "float cannot be signed or unsigned",
                    _current_token.line,
                    _current_token.column
                );
            }

            type.kind = TypeKind::FLOAT;
        }
        else if (match(TokenType::DOUBLE)) {
            if (has_unsigned || has_signed) add_error("double cannot be signed or unsigned", _current_token.line, _current_token.column);
            type.kind = TypeKind::DOUBLE;
        }
        else if (has_unsigned || has_signed) {
            type.kind = TypeKind::INT;
        }
        else if (match(TokenType::STRUCT)) {
            if (!check(TokenType::IDENTIFIER)) {
                add_error(
                    "expected struct name after 'struct'",
                    _current_token.line,
                    _current_token.column
                );
            }
            else {
                type.kind = TypeKind::STRUCT;
                type.struct_name = _current_token.value;
                advance();
            }
        }
        else if (match(TokenType::ENUM)) {
            if (!check(TokenType::IDENTIFIER)) {
                add_error(
                    "expected enum name after 'enum'",
                    _current_token.line,
                    _current_token.column
                );
            }
            else {
                type.kind = TypeKind::ENUM;
                type.struct_name = _current_token.value;
                advance();
            }
        }
        else if (match(TokenType::UNION)) {
            if (!check(TokenType::IDENTIFIER)) {
                add_error(
                    "expected union name after 'union'",
                    _current_token.line,
                    _current_token.column
                );
            }
            else {
                type.kind = TypeKind::UNION;
                type.struct_name = _current_token.value;
                advance();
            }
        }
        else if (check(TokenType::IDENTIFIER)) {
            auto alias_it = _type_aliases.find(_current_token.value);
            if (alias_it != _type_aliases.end()) {
                type = alias_it->second;
                is_alias = true;
                advance();
            }
            else if (_enum_names.count(_current_token.value) > 0) {
                type.kind = TypeKind::ENUM;
                type.struct_name = _current_token.value;
                advance();
            }
            else if (_union_names.count(_current_token.value) > 0) {
                type.kind = TypeKind::UNION;
                type.struct_name = _current_token.value;
                advance();
            }
            else {
                type.kind = TypeKind::STRUCT;
                type.struct_name = _current_token.value;
                advance();
            }
        }

        // A typedef carries signedness and qualifiers. A leading const
        // qualifies the named type, before any additional pointer declarator.
        if (!is_alias) type.is_unsigned = has_unsigned;
        if (has_const) type.is_const = true;

        while (match(TokenType::STAR)) {
            if (type.is_const) {
                type.is_pointee_const = true;
                type.is_const = false;
            }
            ++type.pointer_depth;
        }

        if (type.pointer_depth > 0 && match(TokenType::CONST)) {
            type.is_const = true;
        }

        return type;
    }

    bool Parser::try_parse_function_pointer_type(Type& out_type) {
        // Called after parsing: return_type (*name)
        // Current token must be the parameter list '('.
        // Parse only the function parameter types: (int, float, ...)

        if (!expect(TokenType::LPAREN)) {
            return false;
        }

        std::vector<Type> param_types;

        if (!check(TokenType::RPAREN)) {
            while (true) {
                if (!is_current_type_start()) {
                    add_error(
                        "expected parameter type in function pointer declaration",
                        _current_token.line,
                        _current_token.column
                    );
                    return false;
                }

                Type param_type = parse_type();

                // Optional parameter name
                if (check(TokenType::IDENTIFIER)) {
                    advance();
                }

                param_types.push_back(std::move(param_type));

                if (!match(TokenType::COMMA)) {
                    break;
                }
            }
        }

        if (!expect(TokenType::RPAREN)) {
            return false;
        }

        out_type.fn_param_types = std::move(param_types);
        return true;
    }

    std::unique_ptr<Program> Parser::parse_program() {
        auto program = std::make_unique<Program>();

        size_t iteration_start = _token_index;

        auto recover_top_level = [&]() {
            const size_t token_index_before = _token_index;

            synchronize();

            // A storage-class token can be a recovery boundary but is not yet
            // a valid top-level declaration. Always make progress in that case.
            if (_token_index == token_index_before &&
                !check(TokenType::END_OF_FILE) &&
                !check(TokenType::FILE_END) &&
                (!is_current_declaration_start() || _token_index == iteration_start)) {
                advance();
            }
            };

        while (!check(TokenType::END_OF_FILE)) {
            iteration_start = _token_index;

            if (check(TokenType::FILE_END)) {
                advance();
                continue;
            }

            if (check(TokenType::TYPEDEF)) {
                if (!parse_typedef()) {
                    recover_top_level();
                }
                continue;
            }

            if (check(TokenType::ENUM)) {
                auto enum_def = parse_enum_definition();
                if (!enum_def) {
                    recover_top_level();
                    continue;
                }

                _enum_names.insert(enum_def->name);
                program->enums.push_back(std::move(enum_def));
                continue;
            }

            if (check(TokenType::UNION)) {
                auto union_def = parse_union_definition();
                if (!union_def) {
                    recover_top_level();
                    continue;
                }

                _union_names.insert(union_def->name);
                program->unions.push_back(std::move(union_def));
                continue;
            }

            if (check(TokenType::STRUCT)) {
                auto struct_def = parse_struct_definition();
                if (!struct_def) {
                    recover_top_level();
                    continue;
                }

                _struct_names.insert(struct_def->name);
                program->structs.push_back(std::move(struct_def));
                continue;
            }

            bool is_extern = false;
            if (match(TokenType::EXTERN)) {
                is_extern = true;
            }

            if (!is_current_type_start()) {
                add_error(
                    "expected declaration",
                    _current_token.line,
                    _current_token.column
                );
                recover_top_level();
                continue;
            }

            Type type = parse_type();

            const bool is_function_pointer_decl =
                check(TokenType::LPAREN) &&
                _token_index < _tokens.size() &&
                _tokens[_token_index].type == TokenType::STAR;

            // Check for function pointer declaration: type (*name)(params)
            if (is_function_pointer_decl) {
                const uint32_t fp_line = _current_token.line;
                const uint32_t fp_col = _current_token.column;

                Type fp_type{ TypeKind::FUNCTION_POINTER, 0, "", false, false, false };
                fp_type.fn_return_type = std::make_shared<Type>(type);

                if (!expect(TokenType::LPAREN)) {
                    recover_top_level();
                    continue;
                }

                if (!expect(TokenType::STAR)) {
                    recover_top_level();
                    continue;
                }

                if (!check(TokenType::IDENTIFIER)) {
                    add_error(
                        "expected name in function pointer declaration",
                        _current_token.line,
                        _current_token.column
                    );
                    recover_top_level();
                    continue;
                }

                std::string fp_name = _current_token.value;
                const uint32_t fp_name_line = _current_token.line;
                const uint32_t fp_name_col = _current_token.column;
                advance(); // consume name

                if (!expect(TokenType::RPAREN)) {
                    recover_top_level();
                    continue;
                }

                if (!try_parse_function_pointer_type(fp_type)) {
                    recover_top_level();
                    continue;
                }

                ExprPtr initializer;

                if (match(TokenType::ASSIGN)) {
                    initializer = parse_expression();
                    if (!initializer) {
                        recover_top_level();
                        continue;
                    }
                }

                if (!expect(TokenType::SEMICOLON)) {
                    recover_top_level();
                    continue;
                }

                if (is_extern && initializer) {
                    add_error(
                        "extern variable cannot have an initializer",
                        fp_name_line,
                        fp_name_col
                    );
                }

                auto global = std::make_unique<GlobalVar>();
                global->type = fp_type;
                global->name = std::move(fp_name);
                global->initializer = std::move(initializer);
                global->is_extern = is_extern;
                global->line = fp_name_line;
                global->column = fp_name_col;

                program->globals.push_back(std::move(global));
                continue;
            }

            if (!check(TokenType::IDENTIFIER)) {
                add_error(
                    "expected identifier",
                    _current_token.line,
                    _current_token.column
                );
                recover_top_level();
                continue;
            }

            std::string name = _current_token.value;
            const uint32_t name_line = _current_token.line;
            const uint32_t name_column = _current_token.column;
            advance();

            if (check(TokenType::LPAREN)) {
                advance();

                if (is_extern) {
                    std::vector<Parameter> parameters = parse_parameter_list();

                    if (!expect(TokenType::RPAREN)) {
                        recover_top_level();
                        continue;
                    }

                    if (!expect(TokenType::SEMICOLON)) {
                        recover_top_level();
                        continue;
                    }

                    auto function = std::make_unique<Function>();
                    function->return_type = type;
                    function->name = std::move(name);
                    function->parameters = std::move(parameters);
                    function->body = nullptr;
                    function->is_extern = true;
                    function->line = name_line;
                    function->column = name_column;

                    program->functions.push_back(std::move(function));
                }
                else {
                    auto function = parse_function(
                        type,
                        std::move(name),
                        name_line,
                        name_column
                    );

                    if (!function) {
                        recover_top_level();
                        continue;
                    }

                    function->is_extern = false;
                    program->functions.push_back(std::move(function));
                }
            }
            else {
                uint32_t array_size = 0;
                if (match(TokenType::LBRACKET)) {
                    if (!check(TokenType::INT_LITERAL)) {
                        add_error("expected array size", _current_token.line, _current_token.column);
                        recover_top_level();
                        continue;
                    }
                    uint64_t size = 0;
                    bool invalid = false;
                    for (char ch : _current_token.value) {
                        const uint64_t digit = static_cast<uint64_t>(ch - '0');
                        if (digit > 9 || size > (UINT32_MAX - digit) / 10) { invalid = true; break; }
                        size = size * 10 + digit;
                    }
                    if (invalid || size == 0) {
                        add_error("array size must be positive and in range", _current_token.line, _current_token.column);
                        recover_top_level();
                        continue;
                    }
                    array_size = static_cast<uint32_t>(size);
                    advance();
                    if (!expect(TokenType::RBRACKET)) { recover_top_level(); continue; }
                }
                ExprPtr initializer;

                if (match(TokenType::ASSIGN)) {
                    initializer = parse_expression();
                    if (!initializer) {
                        recover_top_level();
                        continue;
                    }
                }

                if (!expect(TokenType::SEMICOLON)) {
                    recover_top_level();
                    continue;
                }

                if (is_extern && initializer) {
                    add_error(
                        "extern variable cannot have an initializer",
                        name_line,
                        name_column
                    );
                }

                auto global = std::make_unique<GlobalVar>();
                global->type = type;
                global->name = std::move(name);
                global->array_size = array_size;
                global->initializer = std::move(initializer);
                global->is_extern = is_extern;
                global->line = name_line;
                global->column = name_column;

                program->globals.push_back(std::move(global));
            }
        }

        return program;
    }

    bool Parser::is_type_specifier_token(TokenType type) const {
        return type == TokenType::INT ||
            type == TokenType::CHAR ||
            type == TokenType::VOID ||
            type == TokenType::BOOL ||
            type == TokenType::FLOAT ||
            type == TokenType::DOUBLE ||
            type == TokenType::SHORT ||
            type == TokenType::LONG ||
            type == TokenType::UNSIGNED ||
            type == TokenType::SIGNED;
    }

    bool Parser::is_type_qualifier_token(TokenType type) const {
        return type == TokenType::CONST;
    }

    bool Parser::is_storage_class_token(TokenType type) const {
        return type == TokenType::STATIC;
    }

    bool Parser::is_named_type_name(const std::string& name) const {
        return _struct_names.count(name) > 0 ||
            _enum_names.count(name) > 0 ||
            _union_names.count(name) > 0 ||
            _type_aliases.count(name) > 0;
    }

    bool Parser::is_type_start_token(TokenType type, const std::string& value) const {
        if (is_type_specifier_token(type) || is_type_qualifier_token(type)) {
            return true;
        }

        if (type == TokenType::STRUCT ||
            type == TokenType::ENUM ||
            type == TokenType::UNION) {
            return true;
        }

        return type == TokenType::IDENTIFIER && is_named_type_name(value);
    }

    bool Parser::is_current_type_start() const {
        return is_type_start_token(_current_token.type, _current_token.value);
    }

    bool Parser::is_declaration_start_token(TokenType type, const std::string& value) const {
        if (type == TokenType::EXTERN) {
            return true;
        }

        return is_storage_class_token(type) || is_type_start_token(type, value);
    }

    bool Parser::is_current_declaration_start() const {
        return is_declaration_start_token(_current_token.type, _current_token.value);
    }

    bool Parser::is_type_start_at(size_t index) const {
        if (index >= _tokens.size()) {
            return false;
        }

        const Token& token = _tokens[index];
        return is_type_start_token(token.type, token.value);
    }

    void Parser::add_error(const std::string& message, uint32_t line, uint32_t column) {
        _errors.push_back(CompileError{ message, _current_token.file, line, column });
    }

    void Parser::synchronize() {
        while (!check(TokenType::END_OF_FILE)) {
            if (check(TokenType::SEMICOLON)) {
                advance();
                return;
            }

            if (check(TokenType::RBRACE)) {
                return;
            }

            if (check(TokenType::FILE_END)) {
                advance();
                return;
            }

            if (is_current_declaration_start()) {
                return;
            }

            if (check(TokenType::IF) ||
                check(TokenType::WHILE) ||
                check(TokenType::DO) ||
                check(TokenType::FOR) ||
                check(TokenType::RETURN) ||
                check(TokenType::BREAK) ||
                check(TokenType::CONTINUE) ||
                check(TokenType::SWITCH)) {
                return;
            }

            advance();
        }
    }

} // namespace oscc::frontend