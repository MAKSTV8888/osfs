#include <oscc/frontend/parser.h>
#include <oscc/frontend/integer_literal.h>

namespace oscc::frontend {

    StmtPtr Parser::parse_statement() {
        if (check(TokenType::TYPEDEF)) {
            const uint32_t line = _current_token.line, column = _current_token.column;
            if (!parse_typedef()) return nullptr;
            return std::make_unique<ExprStmt>(nullptr, line, column);
        }
        if (check(TokenType::STATIC_ASSERT)) {
            const uint32_t line = _current_token.line, column = _current_token.column;
            if (!parse_static_assert()) return nullptr;
            return std::make_unique<ExprStmt>(nullptr, line, column);
        }
        if (check(TokenType::SEMICOLON)) {
            const uint32_t line = _current_token.line, column = _current_token.column;
            advance();
            return std::make_unique<ExprStmt>(nullptr, line, column);
        }
        if (check(TokenType::IDENTIFIER) && _token_index < _tokens.size() &&
            _tokens[_token_index].type == TokenType::COLON) {
            const std::string name = _current_token.value;
            const uint32_t line = _current_token.line, column = _current_token.column;
            advance();
            advance();
            StmtPtr body = parse_statement();
            if (!body) return nullptr;
            return std::make_unique<LabelStmt>(name, std::move(body), line, column);
        }
        if (check(TokenType::CASE) || check(TokenType::DEFAULT)) {
            const uint32_t line = _current_token.line, column = _current_token.column;
            const bool is_default = check(TokenType::DEFAULT);
            advance();
            ExprPtr value;
            int64_t constant_value = 0;
            if (!is_default) {
                value = parse_ternary();
                if (!value || !evaluate_integer_constant(*value, constant_value)) {
                    add_error("case requires an integer constant expression", line, column);
                    return nullptr;
                }
            }
            if (!expect(TokenType::COLON)) return nullptr;
            // Preserve the existing extension permitting a label at the end of a block.
            StmtPtr body;
            if (check(TokenType::RBRACE)) body = std::make_unique<ExprStmt>(nullptr, line, column);
            else body = parse_statement();
            if (!body) return nullptr;
            return std::make_unique<CaseLabelStmt>(std::move(value), constant_value, std::move(body), line, column);
        }
        if (check(TokenType::GOTO)) {
            const uint32_t line = _current_token.line, column = _current_token.column;
            advance();
            if (!check(TokenType::IDENTIFIER)) {
                add_error("expected label after goto", _current_token.line, _current_token.column);
                return nullptr;
            }
            const std::string name = _current_token.value;
            advance();
            if (!expect(TokenType::SEMICOLON)) return nullptr;
            return std::make_unique<GotoStmt>(name, line, column);
        }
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
        ConstantScope scope(*this);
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

        const Type base_type = parse_type(false);
        Type type = base_type;
        parse_pointer_declarator(type);

        const bool is_function_pointer_decl = check(TokenType::LPAREN) && _token_index < _tokens.size() &&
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

            bool pointer_const = false, pointer_volatile = false;
            while (check(TokenType::CONST) || check(TokenType::VOLATILE)) {
                if (match(TokenType::CONST)) pointer_const = true;
                else if (match(TokenType::VOLATILE)) pointer_volatile = true;
            }
            fp_type.is_const = pointer_const;
            fp_type.is_volatile = pointer_volatile;
            if (!check(TokenType::IDENTIFIER)) {
                add_error("expected variable name", _current_token.line, _current_token.column);
                return nullptr;
            }

            std::string name = _current_token.value;
            advance();
            uint32_t array_size = 0;
            bool inferred_array = false;
            if (!parse_function_pointer_array_suffix(fp_type, array_size, inferred_array)) return nullptr;

            if (!expect(TokenType::RPAREN)) {
                return nullptr;
            }

            if (check(TokenType::LBRACKET)) {
                if (array_size || inferred_array) {
                    add_error("array of pointers to arrays is not supported", line, column);
                    return nullptr;
                }
                fp_type = type;
                add_pointer(fp_type);
                fp_type.is_const = pointer_const;
                fp_type.is_volatile = pointer_volatile;
                ++fp_type.array_pointer_depth;
                if (!parse_array_extents(fp_type)) {
                    return nullptr;
                }
            }
            else if (!try_parse_function_pointer_type(fp_type)) {
                return nullptr;
            }

            if (!_constant_shadow_scopes.empty()) {
                if (_local_type_scopes.back().count(name))
                    add_error("variable conflicts with typedef in this scope", line, column);
                _constant_shadow_scopes.back().insert(name);
                Type object = fp_type;
                if (array_size || inferred_array) object.array_extents.insert(object.array_extents.begin(), array_size);
                _constant_object_scopes.back()[name] = object;
            }
            ExprPtr initializer;

            if (match(TokenType::ASSIGN)) {
                initializer = parse_initializer();
                if (!initializer) {
                    return nullptr;
                }
            }

            if (inferred_array) {
                array_size = initializer ? infer_array_bound(*initializer, fp_type) : 0;
                if (!array_size) {
                    add_error("array requires an inferable bound", line, column);
                    return nullptr;
                }
                if (!_constant_object_scopes.empty()) _constant_object_scopes.back()[name].array_extents.front() = array_size;
            }
            if (!expect(TokenType::SEMICOLON)) {
                return nullptr;
            }

            return std::make_unique<VarDeclStmt>(
                fp_type, std::move(name), array_size, is_static, std::move(initializer), line, column
            );
        }

        std::vector<StmtPtr> declarations;
        while (true) {
            if (!check(TokenType::IDENTIFIER)) {
                add_error("expected variable name", _current_token.line, _current_token.column);
                return nullptr;
            }
            std::string name = _current_token.value;
            const uint32_t name_line = _current_token.line, name_column = _current_token.column;
            advance();
            uint32_t array_size = 0;
            bool inferred_array = false;
            if (match(TokenType::LBRACKET)) {
                if (check(TokenType::RBRACKET)) {
                    inferred_array = true;
                }
                else {
                    if (!parse_fixed_array_bound(array_size)) return nullptr;
                }
                if (!expect(TokenType::RBRACKET)) {
                    return nullptr;
                }
                if (!parse_array_extents(type)) {
                    return nullptr;
                }
            }
            if (!_constant_shadow_scopes.empty()) {
                if (_local_type_scopes.back().count(name))
                    add_error("variable conflicts with typedef in this scope", name_line, name_column);
                _constant_shadow_scopes.back().insert(name);
                Type object = type;
                if (array_size || inferred_array) object.array_extents.insert(object.array_extents.begin(), array_size);
                _constant_object_scopes.back()[name] = object;
            }
            ExprPtr initializer;
            if (match(TokenType::ASSIGN)) {
                initializer = parse_initializer();
                if (!initializer) {
                    return nullptr;
                }
            }
            if (inferred_array) {
                array_size = initializer ? infer_array_bound(*initializer, type) : 0;
                if (!array_size) {
                    add_error("array requires an inferable bound", name_line, name_column);
                    return nullptr;
                }
            }
            if (inferred_array && !_constant_object_scopes.empty())
                _constant_object_scopes.back()[name].array_extents.front() = array_size;
            declarations.push_back(
                std::make_unique<VarDeclStmt>(
                    type,
                    std::move(name),
                    array_size,
                    is_static,
                    std::move(initializer),
                    name_line,
                    name_column
                )
            );
            if (!match(TokenType::COMMA)) {
                break;
            }
            type = base_type;
            parse_pointer_declarator(type);
        }
        if (!expect(TokenType::SEMICOLON)) {
            return nullptr;
        }
        if (declarations.size() == 1) {
            return std::move(declarations.front());
        }
        return std::make_unique<DeclGroupStmt>(std::move(declarations), line, column);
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
            std::move(condition), std::move(then_branch), std::move(else_branch), line, column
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
        ConstantScope scope(*this);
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
            std::move(init), std::move(condition), std::move(update), std::move(body), line, column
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
            add_error("expected ';' after expression", expression->line, expression->column);
            return nullptr;
        }

        advance();

        return std::make_unique<ExprStmt>(std::move(expression), line, column);
    }

    StmtPtr Parser::parse_switch_statement() {
        const uint32_t line = _current_token.line, column = _current_token.column;
        if (!expect(TokenType::SWITCH) || !expect(TokenType::LPAREN)) return nullptr;
        ExprPtr condition = parse_expression();
        if (!condition || !expect(TokenType::RPAREN)) return nullptr;
        StmtPtr body = parse_statement();
        if (!body) return nullptr;
        return std::make_unique<SwitchStmt>(std::move(condition), std::move(body), line, column);
    }

} // namespace oscc::frontend