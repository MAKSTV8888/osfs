#include <oscc/frontend/parser.h>

namespace oscc::frontend {

    StmtPtr Parser::parse_statement() {
        if (check(TokenType::LBRACE)) {
            return parse_block_statement();
        }

        if (check(TokenType::IF)) {
            return parse_if_statement();
        }

        if (check(TokenType::WHILE)) {
            return parse_while_statement();
        }

        if (check(TokenType::DO)) {
            return parse_do_while_statement();
        }

        if (check(TokenType::BREAK)) {
            return parse_break_statement();
        }

        if (check(TokenType::CONTINUE)) {
            return parse_continue_statement();
        }

        if (check(TokenType::FOR)) {
            return parse_for_statement();
        }

        if (check(TokenType::RETURN)) {
            return parse_return_statement();
        }

        if (check(TokenType::SWITCH)) {
            return parse_switch_statement();
        }

        if (is_current_declaration_start()) {
            return parse_variable_declaration();
        }

        return parse_expression_statement();
    }

    std::unique_ptr<BlockStmt> Parser::parse_block_statement() {
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        if (!expect(TokenType::LBRACE)) {
            return nullptr;
        }

        std::vector<StmtPtr> statements;

        while (!check(TokenType::RBRACE) && !check(TokenType::END_OF_FILE)) {
            if (check(TokenType::FILE_END)) {
                advance();
                continue;
            }

            StmtPtr statement = parse_statement();
            if (!statement) {
                synchronize();
                continue;
            }

            statements.push_back(std::move(statement));
        }

        if (!expect(TokenType::RBRACE)) {
            return nullptr;
        }

        return std::make_unique<BlockStmt>(std::move(statements), line, column);
    }

    StmtPtr Parser::parse_variable_declaration() {
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        bool is_static = false;

        if (match(TokenType::STATIC)) {
            is_static = true;
        }

        Type type = parse_type();

        const bool is_function_pointer_decl =
            check(TokenType::LPAREN) &&
            _token_index < _tokens.size() &&
            _tokens[_token_index].type == TokenType::STAR;

        if (is_function_pointer_decl) {
            Type fp_type{ TypeKind::FUNCTION_POINTER, 0, "", false, false, false };
            fp_type.fn_return_type = std::make_shared<Type>(type);

            if (!expect(TokenType::LPAREN)) {
                return nullptr;
            }

            if (!expect(TokenType::STAR)) {
                return nullptr;
            }

            if (!check(TokenType::IDENTIFIER)) {
                add_error(
                    "expected variable name",
                    _current_token.line,
                    _current_token.column
                );
                return nullptr;
            }

            std::string name = _current_token.value;
            advance();

            if (!expect(TokenType::RPAREN)) {
                return nullptr;
            }

            if (!try_parse_function_pointer_type(fp_type)) {
                return nullptr;
            }

            ExprPtr initializer;

            if (match(TokenType::ASSIGN)) {
                initializer = parse_expression();
                if (!initializer) {
                    return nullptr;
                }
            }

            if (!expect(TokenType::SEMICOLON)) {
                return nullptr;
            }

            return std::make_unique<VarDeclStmt>(
                fp_type,
                std::move(name),
                0,
                is_static,
                std::move(initializer),
                line,
                column
            );
        }

        if (!check(TokenType::IDENTIFIER)) {
            add_error(
                "expected variable name",
                _current_token.line,
                _current_token.column
            );
            return nullptr;
        }

        std::string name = _current_token.value;
        advance();

        uint32_t array_size = 0;

        if (match(TokenType::LBRACKET)) {
            if (!check(TokenType::INT_LITERAL)) {
                add_error(
                    "expected array size",
                    _current_token.line,
                    _current_token.column
                );
                return nullptr;
            }

            uint64_t size = 0;
            for (char ch : _current_token.value) {
                const uint64_t digit = static_cast<uint64_t>(ch - '0');
                if (digit > 9 || size > (UINT32_MAX - digit) / 10) {
                    add_error("array size is out of range", _current_token.line, _current_token.column);
                    return nullptr;
                }
                size = size * 10 + digit;
            }
            if (size == 0) {
                add_error("array size must be positive", _current_token.line, _current_token.column);
                return nullptr;
            }
            array_size = static_cast<uint32_t>(size);
            advance();

            if (!expect(TokenType::RBRACKET)) {
                return nullptr;
            }
        }

        ExprPtr initializer;

        if (match(TokenType::ASSIGN)) {
            initializer = parse_expression();
            if (!initializer) {
                return nullptr;
            }
        }

        if (!expect(TokenType::SEMICOLON)) {
            return nullptr;
        }

        return std::make_unique<VarDeclStmt>(
            type,
            std::move(name),
            array_size,
            is_static,
            std::move(initializer),
            line,
            column
        );
    }

    StmtPtr Parser::parse_if_statement() {
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        if (!expect(TokenType::IF)) {
            return nullptr;
        }

        if (!expect(TokenType::LPAREN)) {
            return nullptr;
        }

        ExprPtr condition = parse_expression();
        if (!condition) {
            return nullptr;
        }

        if (!expect(TokenType::RPAREN)) {
            return nullptr;
        }

        StmtPtr then_branch = parse_statement();
        if (!then_branch) {
            return nullptr;
        }

        StmtPtr else_branch;
        if (match(TokenType::ELSE)) {
            else_branch = parse_statement();
            if (!else_branch) {
                return nullptr;
            }
        }

        return std::make_unique<IfStmt>(
            std::move(condition),
            std::move(then_branch),
            std::move(else_branch),
            line,
            column
        );
    }

    StmtPtr Parser::parse_while_statement() {
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        if (!expect(TokenType::WHILE)) {
            return nullptr;
        }

        if (!expect(TokenType::LPAREN)) {
            return nullptr;
        }

        ExprPtr condition = parse_expression();
        if (!condition) {
            return nullptr;
        }

        if (!expect(TokenType::RPAREN)) {
            return nullptr;
        }

        StmtPtr body = parse_statement();
        if (!body) {
            return nullptr;
        }

        return std::make_unique<WhileStmt>(std::move(condition), std::move(body), line, column);
    }

    StmtPtr Parser::parse_do_while_statement() {
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        if (!expect(TokenType::DO)) {
            return nullptr;
        }

        StmtPtr body = parse_statement();
        if (!body) {
            return nullptr;
        }

        if (!expect(TokenType::WHILE)) {
            return nullptr;
        }

        if (!expect(TokenType::LPAREN)) {
            return nullptr;
        }

        ExprPtr condition = parse_expression();
        if (!condition) {
            return nullptr;
        }

        if (!expect(TokenType::RPAREN)) {
            return nullptr;
        }

        if (!expect(TokenType::SEMICOLON)) {
            return nullptr;
        }

        return std::make_unique<DoWhileStmt>(std::move(body), std::move(condition), line, column);
    }

    StmtPtr Parser::parse_break_statement() {
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        if (!expect(TokenType::BREAK)) {
            return nullptr;
        }

        if (!expect(TokenType::SEMICOLON)) {
            return nullptr;
        }

        return std::make_unique<BreakStmt>(line, column);
    }

    StmtPtr Parser::parse_continue_statement() {
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        if (!expect(TokenType::CONTINUE)) {
            return nullptr;
        }

        if (!expect(TokenType::SEMICOLON)) {
            return nullptr;
        }

        return std::make_unique<ContinueStmt>(line, column);
    }

    StmtPtr Parser::parse_for_statement() {
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        if (!expect(TokenType::FOR)) {
            return nullptr;
        }

        if (!expect(TokenType::LPAREN)) {
            return nullptr;
        }

        StmtPtr init;
        if (is_current_declaration_start()) {
            init = parse_variable_declaration();
        }
        else if (!check(TokenType::SEMICOLON)) {
            init = parse_expression_statement();
        }
        else {
            if (!expect(TokenType::SEMICOLON)) {
                return nullptr;
            }
        }

        ExprPtr condition;
        if (!check(TokenType::SEMICOLON)) {
            condition = parse_expression();
        }

        if (!expect(TokenType::SEMICOLON)) {
            return nullptr;
        }

        ExprPtr update;
        if (!check(TokenType::RPAREN)) {
            update = parse_expression();
        }

        if (!expect(TokenType::RPAREN)) {
            return nullptr;
        }

        StmtPtr body = parse_statement();
        if (!body) {
            return nullptr;
        }

        return std::make_unique<ForStmt>(
            std::move(init),
            std::move(condition),
            std::move(update),
            std::move(body),
            line,
            column
        );
    }

    StmtPtr Parser::parse_return_statement() {
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        if (!expect(TokenType::RETURN)) {
            return nullptr;
        }

        ExprPtr value;

        if (!check(TokenType::SEMICOLON)) {
            value = parse_expression();
            if (!value) {
                return nullptr;
            }
        }

        if (!expect(TokenType::SEMICOLON)) {
            return nullptr;
        }

        return std::make_unique<ReturnStmt>(std::move(value), line, column);
    }

    StmtPtr Parser::parse_expression_statement() {
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        ExprPtr expression = parse_expression();
        if (!expression) {
            return nullptr;
        }

        if (!check(TokenType::SEMICOLON)) {
            add_error(
                "expected ';' after expression",
                expression->line,
                expression->column
            );
            return nullptr;
        }

        advance();

        return std::make_unique<ExprStmt>(std::move(expression), line, column);
    }

    StmtPtr Parser::parse_switch_statement() {
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        if (!expect(TokenType::SWITCH)) {
            return nullptr;
        }

        if (!expect(TokenType::LPAREN)) {
            return nullptr;
        }

        ExprPtr condition = parse_expression();
        if (!condition) {
            return nullptr;
        }

        if (!expect(TokenType::RPAREN)) {
            return nullptr;
        }

        if (!expect(TokenType::LBRACE)) {
            return nullptr;
        }

        std::vector<CaseClause> cases;
        std::unique_ptr<CaseClause> default_clause;

        while (!check(TokenType::RBRACE) && !check(TokenType::END_OF_FILE)) {
            if (check(TokenType::FILE_END)) {
                advance();
                continue;
            }

            if (match(TokenType::CASE)) {
                const uint32_t case_line = _current_token.line;
                const uint32_t case_column = _current_token.column;

                ExprPtr value = parse_expression();
                if (!value) {
                    return nullptr;
                }

                if (!expect(TokenType::COLON)) {
                    return nullptr;
                }

                std::vector<StmtPtr> body;

                while (!check(TokenType::CASE) &&
                    !check(TokenType::DEFAULT) &&
                    !check(TokenType::RBRACE) &&
                    !check(TokenType::END_OF_FILE)) {
                    if (check(TokenType::FILE_END)) {
                        advance();
                        continue;
                    }

                    StmtPtr stmt = parse_statement();
                    if (!stmt) {
                        return nullptr;
                    }

                    body.push_back(std::move(stmt));
                }

                CaseClause clause{};
                clause.value = std::move(value);
                clause.body = std::move(body);
                clause.line = case_line;
                clause.column = case_column;

                cases.push_back(std::move(clause));
                continue;
            }

            if (match(TokenType::DEFAULT)) {
                const uint32_t def_line = _current_token.line;
                const uint32_t def_column = _current_token.column;

                if (!expect(TokenType::COLON)) {
                    return nullptr;
                }

                std::vector<StmtPtr> body;

                while (!check(TokenType::CASE) &&
                    !check(TokenType::DEFAULT) &&
                    !check(TokenType::RBRACE) &&
                    !check(TokenType::END_OF_FILE)) {
                    if (check(TokenType::FILE_END)) {
                        advance();
                        continue;
                    }

                    StmtPtr stmt = parse_statement();
                    if (!stmt) {
                        return nullptr;
                    }

                    body.push_back(std::move(stmt));
                }

                default_clause = std::make_unique<CaseClause>();
                default_clause->value = nullptr;
                default_clause->body = std::move(body);
                default_clause->line = def_line;
                default_clause->column = def_column;
                continue;
            }

            add_error(
                "expected 'case' or 'default' in switch",
                _current_token.line,
                _current_token.column
            );
            return nullptr;
        }

        if (!expect(TokenType::RBRACE)) {
            return nullptr;
        }

        return std::make_unique<SwitchStmt>(
            std::move(condition),
            std::move(cases),
            std::move(default_clause),
            line,
            column
        );
    }

} // namespace oscc::frontend