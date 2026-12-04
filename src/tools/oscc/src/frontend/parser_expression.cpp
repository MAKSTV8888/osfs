#include <oscc/frontend/parser.h>
#include <oscc/frontend/integer_literal.h>
#include <oscc/frontend/literal_escape.h>
#include <cerrno>
#include <cmath>

#include <cstdlib>
#include <charconv>
#include <system_error>

namespace oscc::frontend {

    ExprPtr Parser::parse_expression() {
        ExprPtr expression = parse_assignment();
        while (expression && check(TokenType::COMMA)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();
            ExprPtr right = parse_assignment();
            if (!right) return nullptr;
            expression = std::make_unique<BinaryExpr>(BinaryOp::COMMA, std::move(expression), std::move(right), line, column);
        }
        return expression;
    }

    ExprPtr Parser::parse_assignment() {
        ExprPtr left = parse_ternary();
        if (!left) {
            return nullptr;
        }

        TokenType type = _current_token.type;
        if (type != TokenType::ASSIGN && type != TokenType::PLUS_ASSIGN && type != TokenType::MINUS_ASSIGN &&
            type != TokenType::STAR_ASSIGN && type != TokenType::SLASH_ASSIGN &&
            type != TokenType::PERCENT_ASSIGN && type != TokenType::AMP_ASSIGN &&
            type != TokenType::PIPE_ASSIGN && type != TokenType::CARET_ASSIGN &&
            type != TokenType::SHIFT_LEFT_ASSIGN && type != TokenType::SHIFT_RIGHT_ASSIGN) {
            return left;
        }

        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;
        advance();

        if (left->kind != ExprKind::IDENTIFIER && left->kind != ExprKind::UNARY &&
            left->kind != ExprKind::INDEX && left->kind != ExprKind::MEMBER_ACCESS &&
            left->kind != ExprKind::COMPOUND_LITERAL) {
            add_error("invalid assignment target", line, column);
            return nullptr;
        }

        ExprPtr right = parse_assignment();
        if (!right) {
            return nullptr;
        }

        if (left->kind == ExprKind::UNARY && static_cast<UnaryExpr&>(*left).op != UnaryOp::DEREFERENCE) {
            add_error("invalid assignment target", line, column);
            return nullptr;
        }
        auto result = std::make_unique<AssignmentExpr>(std::move(left), std::move(right), line, column);
        if (type != TokenType::ASSIGN) {
            result->is_compound = true;
            switch (type) {
            case TokenType::PLUS_ASSIGN: result->compound_op = BinaryOp::ADD; break;
            case TokenType::MINUS_ASSIGN: result->compound_op = BinaryOp::SUB; break;
            case TokenType::STAR_ASSIGN: result->compound_op = BinaryOp::MUL; break;
            case TokenType::SLASH_ASSIGN: result->compound_op = BinaryOp::DIV; break;
            case TokenType::PERCENT_ASSIGN: result->compound_op = BinaryOp::MOD; break;
            case TokenType::AMP_ASSIGN: result->compound_op = BinaryOp::BIT_AND; break;
            case TokenType::PIPE_ASSIGN: result->compound_op = BinaryOp::BIT_OR; break;
            case TokenType::CARET_ASSIGN: result->compound_op = BinaryOp::BIT_XOR; break;
            case TokenType::SHIFT_LEFT_ASSIGN: result->compound_op = BinaryOp::SHIFT_LEFT; break;
            case TokenType::SHIFT_RIGHT_ASSIGN: result->compound_op = BinaryOp::SHIFT_RIGHT; break;
            default:
                add_error("unsupported assignment operator", line, column);
                return nullptr;
            }
        }
        return result;
    }

    ExprPtr Parser::parse_logical_or() {
        ExprPtr expression = parse_logical_and();
        if (!expression) {
            return nullptr;
        }

        while (check(TokenType::OR_OR)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            ExprPtr right = parse_logical_and();
            if (!right) {
                return nullptr;
            }

            expression = std::make_unique<BinaryExpr>(
                BinaryOp::OR, std::move(expression), std::move(right), line, column
            );
        }

        return expression;
    }

    ExprPtr Parser::parse_logical_and() {
        ExprPtr expression = parse_bitwise_or();
        if (!expression) {
            return nullptr;
        }

        while (check(TokenType::AND_AND)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            ExprPtr right = parse_bitwise_or();
            if (!right) {
                return nullptr;
            }

            expression = std::make_unique<BinaryExpr>(
                BinaryOp::AND, std::move(expression), std::move(right), line, column
            );
        }

        return expression;
    }

    ExprPtr Parser::parse_bitwise_or() {
        auto expression = parse_bitwise_xor();
        while (expression && check(TokenType::PIPE)) {
            const auto line = _current_token.line, column = _current_token.column;
            advance();
            auto right = parse_bitwise_xor();
            if (!right) {
                return nullptr;
            }
            expression = std::make_unique<BinaryExpr>(
                BinaryOp::BIT_OR, std::move(expression), std::move(right), line, column
            );
        }
        return expression;
    }

    ExprPtr Parser::parse_bitwise_xor() {
        auto expression = parse_bitwise_and();
        while (expression && check(TokenType::CARET)) {
            const auto line = _current_token.line, column = _current_token.column;
            advance();
            auto right = parse_bitwise_and();
            if (!right) {
                return nullptr;
            }
            expression = std::make_unique<BinaryExpr>(
                BinaryOp::BIT_XOR, std::move(expression), std::move(right), line, column
            );
        }
        return expression;
    }

    ExprPtr Parser::parse_bitwise_and() {
        auto expression = parse_equality();
        while (expression && check(TokenType::AMPERSAND)) {
            const auto line = _current_token.line, column = _current_token.column;
            advance();
            auto right = parse_equality();
            if (!right) {
                return nullptr;
            }
            expression = std::make_unique<BinaryExpr>(
                BinaryOp::BIT_AND, std::move(expression), std::move(right), line, column
            );
        }
        return expression;
    }

    ExprPtr Parser::parse_shift() {
        auto expression = parse_additive();
        while (expression && (check(TokenType::SHIFT_LEFT) || check(TokenType::SHIFT_RIGHT))) {
            const auto type = _current_token.type;
            const auto line = _current_token.line, column = _current_token.column;
            advance();
            auto right = parse_additive();
            if (!right) {
                return nullptr;
            }
            expression = std::make_unique<BinaryExpr>(
                type == TokenType::SHIFT_LEFT ? BinaryOp::SHIFT_LEFT : BinaryOp::SHIFT_RIGHT,
                std::move(expression),
                std::move(right),
                line,
                column
            );
        }
        return expression;
    }

    ExprPtr Parser::parse_equality() {
        ExprPtr expression = parse_relational();
        if (!expression) {
            return nullptr;
        }

        while (check(TokenType::EQ) || check(TokenType::NEQ)) {
            BinaryOp op = BinaryOp::EQ;
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;

            if (check(TokenType::EQ)) {
                op = BinaryOp::EQ;
            }
            else {
                op = BinaryOp::NEQ;
            }

            advance();

            ExprPtr right = parse_relational();
            if (!right) {
                return nullptr;
            }

            expression =
                std::make_unique<BinaryExpr>(op, std::move(expression), std::move(right), line, column);
        }

        return expression;
    }

    ExprPtr Parser::parse_relational() {
        ExprPtr expression = parse_shift();
        if (!expression) {
            return nullptr;
        }

        while (check(TokenType::LT) || check(TokenType::GT) || check(TokenType::LTE) ||
               check(TokenType::GTE)) {
            BinaryOp op = BinaryOp::LT;
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;

            if (check(TokenType::LT)) {
                op = BinaryOp::LT;
            }
            else if (check(TokenType::GT)) {
                op = BinaryOp::GT;
            }
            else if (check(TokenType::LTE)) {
                op = BinaryOp::LTE;
            }
            else {
                op = BinaryOp::GTE;
            }

            advance();

            ExprPtr right = parse_shift();
            if (!right) {
                return nullptr;
            }

            expression =
                std::make_unique<BinaryExpr>(op, std::move(expression), std::move(right), line, column);
        }

        return expression;
    }

    ExprPtr Parser::parse_additive() {
        ExprPtr expression = parse_multiplicative();
        if (!expression) {
            return nullptr;
        }

        while (check(TokenType::PLUS) || check(TokenType::MINUS)) {
            BinaryOp op = BinaryOp::ADD;
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;

            if (check(TokenType::PLUS)) {
                op = BinaryOp::ADD;
            }
            else {
                op = BinaryOp::SUB;
            }

            advance();

            ExprPtr right = parse_multiplicative();
            if (!right) {
                return nullptr;
            }

            expression =
                std::make_unique<BinaryExpr>(op, std::move(expression), std::move(right), line, column);
        }

        return expression;
    }

    ExprPtr Parser::parse_multiplicative() {
        ExprPtr expression = parse_unary();
        if (!expression) {
            return nullptr;
        }

        while (check(TokenType::STAR) || check(TokenType::SLASH) || check(TokenType::PERCENT)) {
            BinaryOp op = BinaryOp::MUL;
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;

            if (check(TokenType::STAR)) {
                op = BinaryOp::MUL;
            }
            else if (check(TokenType::SLASH)) {
                op = BinaryOp::DIV;
            }
            else {
                op = BinaryOp::MOD;
            }

            advance();

            ExprPtr right = parse_unary();
            if (!right) {
                return nullptr;
            }

            expression =
                std::make_unique<BinaryExpr>(op, std::move(expression), std::move(right), line, column);
        }

        return expression;
    }

    ExprPtr Parser::parse_unary() {
        if (check(TokenType::ALIGNOF)) {
            const uint32_t line = _current_token.line, column = _current_token.column;
            advance();
            if (!expect(TokenType::LPAREN) || !is_current_type_start()) {
                add_error("alignof requires a type", _current_token.line, _current_token.column);
                return nullptr;
            }
            Type type = parse_type();
            bool inferred = false;
            if (!parse_abstract_type_suffix(type, inferred) || !expect(TokenType::RPAREN)) return nullptr;
            if (type.is_function_type) {
                add_error("alignof cannot be applied to a function type", line, column);
                return nullptr;
            }
            if (inferred) {
                add_error("alignof requires a complete array type", line, column);
                return nullptr;
            }
            return std::make_unique<AlignofExpr>(type, line, column);
        }

        if (check(TokenType::SIZEOF)) {
            const uint32_t line = _current_token.line, column = _current_token.column;
            advance();
            if (check(TokenType::LPAREN) && _token_index < _tokens.size() && is_type_start_at(_token_index)) {
                advance();
                Type type = parse_type();
                bool inferred = false;
                if (!parse_abstract_type_suffix(type, inferred) || !expect(TokenType::RPAREN)) return nullptr;
                if (type.is_function_type) {
                    add_error("sizeof cannot be applied to a function type", line, column);
                    return nullptr;
                }
                if (check(TokenType::LBRACE)) {
                    auto literal = parse_compound_literal(type, inferred, line, column);
                    if (!literal) return nullptr;
                    auto expression = parse_postfix_suffix(std::move(literal));
                    if (!expression) return nullptr;
                    return std::make_unique<SizeofExpr>(std::move(expression), line, column);
                }
                if (inferred) {
                    add_error("sizeof requires a complete array type", line, column);
                    return nullptr;
                }
                return std::make_unique<SizeofExpr>(type, line, column);
            }
            // sizeof unary-expression has the same precedence as other unary
            // operators. Parenthesized expressions are parsed by parse_primary.
            ExprPtr expr = parse_unary();
            if (!expr) return nullptr;
            return std::make_unique<SizeofExpr>(std::move(expr), line, column);
        }

        if (check(TokenType::PLUS_PLUS)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            ExprPtr operand = parse_unary();
            if (!operand) {
                return nullptr;
            }

            return std::make_unique<UpdateExpr>(UpdateOp::PRE_INCREMENT, std::move(operand), line, column);
        }

        if (check(TokenType::MINUS_MINUS)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            ExprPtr operand = parse_unary();
            if (!operand) {
                return nullptr;
            }

            return std::make_unique<UpdateExpr>(UpdateOp::PRE_DECREMENT, std::move(operand), line, column);
        }

        if (check(TokenType::AMPERSAND)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            ExprPtr operand = parse_unary();
            if (!operand) {
                return nullptr;
            }

            return std::make_unique<UnaryExpr>(UnaryOp::ADDRESS_OF, std::move(operand), line, column);
        }

        if (check(TokenType::STAR)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            ExprPtr operand = parse_unary();
            if (!operand) {
                return nullptr;
            }

            return std::make_unique<UnaryExpr>(UnaryOp::DEREFERENCE, std::move(operand), line, column);
        }

        if (check(TokenType::PLUS)) {
            const uint32_t line = _current_token.line, column = _current_token.column;
            advance();
            auto operand = parse_unary();
            if (!operand) {
                return nullptr;
            }
            return std::make_unique<UnaryExpr>(UnaryOp::POSITIVE, std::move(operand), line, column);
        }

        if (check(TokenType::TILDE)) {
            const uint32_t line = _current_token.line, column = _current_token.column;
            advance();
            auto operand = parse_unary();
            if (!operand) {
                return nullptr;
            }
            return std::make_unique<UnaryExpr>(UnaryOp::BIT_NOT, std::move(operand), line, column);
        }

        if (check(TokenType::MINUS)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            ExprPtr operand = parse_unary();
            if (!operand) {
                return nullptr;
            }

            return std::make_unique<UnaryExpr>(UnaryOp::NEGATE, std::move(operand), line, column);
        }

        if (check(TokenType::BANG)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            ExprPtr operand = parse_unary();
            if (!operand) {
                return nullptr;
            }

            return std::make_unique<UnaryExpr>(UnaryOp::NOT, std::move(operand), line, column);
        }

        if (check(TokenType::LPAREN)) {
            bool is_cast = false;
            TokenType next = TokenType::END_OF_FILE;

            if (_token_index < _tokens.size()) {
                next = _tokens[_token_index].type;

                if (is_type_start_at(_token_index)) {
                    is_cast = true;
                }
            }

            if (is_cast) {
                const uint32_t line = _current_token.line;
                const uint32_t column = _current_token.column;
                advance(); // skip '('

                Type cast_type = parse_type();
                bool inferred = false;
                if (!parse_abstract_type_suffix(cast_type, inferred) || !expect(TokenType::RPAREN)) return nullptr;
                if (cast_type.is_function_type) {
                    add_error("function type cannot be used as a cast or compound literal", line, column);
                    return nullptr;
                }
                if (check(TokenType::LBRACE)) {
                    auto literal = parse_compound_literal(cast_type, inferred, line, column);
                    return literal ? parse_postfix_suffix(std::move(literal)) : nullptr;
                }
                if (!cast_type.array_extents.empty() && !cast_type.array_pointer_depth) {
                    add_error("cast to array type is not supported", line, column);
                    return nullptr;
                }

                ExprPtr operand = parse_unary();
                if (!operand) {
                    return nullptr;
                }

                return std::make_unique<CastExpr>(cast_type, std::move(operand), line, column);
            }
        }

        return parse_postfix();
    }

    ExprPtr Parser::parse_postfix() {
        return parse_postfix_suffix(parse_primary());
    }

    ExprPtr Parser::parse_postfix_suffix(ExprPtr expression) {
        if (!expression) return nullptr;
        while (true) {
            if (check(TokenType::LPAREN)) {
                const uint32_t line = _current_token.line;
                const uint32_t column = _current_token.column;
                advance();
                std::vector<ExprPtr> arguments;
                if (!check(TokenType::RPAREN)) {
                    while (true) {
                        auto argument = parse_assignment();
                        if (!argument) {
                            return nullptr;
                        }
                        arguments.push_back(std::move(argument));
                        if (!match(TokenType::COMMA)) {
                            break;
                        }
                    }
                }
                if (!expect(TokenType::RPAREN)) {
                    return nullptr;
                }
                expression =
                    std::make_unique<CallExpr>(std::move(expression), std::move(arguments), line, column);
                continue;
            }
            if (match(TokenType::LBRACKET)) {
                const uint32_t line = _current_token.line;
                const uint32_t column = _current_token.column;

                ExprPtr index = parse_expression();
                if (!index) {
                    return nullptr;
                }

                if (!expect(TokenType::RBRACKET)) {
                    return nullptr;
                }

                expression =
                    std::make_unique<IndexExpr>(std::move(expression), std::move(index), line, column);
                continue;
            }

            if (match(TokenType::DOT)) {
                const uint32_t line = _current_token.line;
                const uint32_t column = _current_token.column;

                if (!check(TokenType::IDENTIFIER)) {
                    add_error("expected member name after '.'", _current_token.line, _current_token.column);
                    return nullptr;
                }

                std::string member = _current_token.value;
                advance();

                expression = std::make_unique<MemberAccessExpr>(
                    std::move(expression), std::move(member), line, column
                );
                continue;
            }

            if (match(TokenType::ARROW)) {
                const uint32_t line = _current_token.line;
                const uint32_t column = _current_token.column;

                if (!check(TokenType::IDENTIFIER)) {
                    add_error("expected member name after '->'", _current_token.line, _current_token.column);
                    return nullptr;
                }

                std::string member = _current_token.value;
                advance();

                auto deref =
                    std::make_unique<UnaryExpr>(UnaryOp::DEREFERENCE, std::move(expression), line, column);

                expression =
                    std::make_unique<MemberAccessExpr>(std::move(deref), std::move(member), line, column);
                continue;
            }

            if (check(TokenType::PLUS_PLUS)) {
                const uint32_t line = _current_token.line;
                const uint32_t column = _current_token.column;
                advance();

                expression = std::make_unique<UpdateExpr>(
                    UpdateOp::POST_INCREMENT, std::move(expression), line, column
                );
                continue;
            }

            if (check(TokenType::MINUS_MINUS)) {
                const uint32_t line = _current_token.line;
                const uint32_t column = _current_token.column;
                advance();

                expression = std::make_unique<UpdateExpr>(
                    UpdateOp::POST_DECREMENT, std::move(expression), line, column
                );
                continue;
            }

            break;
        }

        return expression;
    }

    ExprPtr Parser::parse_primary() {
        if (check(TokenType::INT_LITERAL)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            int64_t value = 0;
            Type literal_type{};
            if (!parse_integer_literal(_current_token.value, value, literal_type)) {
                add_error("integer literal is out of range", line, column);
                advance();
                return nullptr;
            }
            advance();
            return std::make_unique<IntLiteralExpr>(value, line, column, literal_type);
        }

        if (check(TokenType::FLOAT_LITERAL)) {
            const uint32_t line = _current_token.line, column = _current_token.column;
            const std::string text = _current_token.value;
            char* end = nullptr;
            errno = 0;
            const double value = std::strtod(text.c_str(), &end);
            const bool single = end && (*end == 'f' || *end == 'F') && end[1] == '\0';
            const bool extended = end && (*end == 'l' || *end == 'L') && end[1] == '\0';
            const bool valid_end = end && (*end == '\0' || single || extended);
            const bool is_hex = text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
            if (!valid_end || end == text.c_str() || errno == ERANGE || !std::isfinite(value) ||
                (is_hex && text.find_first_of("pP") == std::string::npos)) {
                add_error("invalid or out-of-range floating literal", line, column);
                advance();
                return nullptr;
            }
            const double result = single ? static_cast<double>(static_cast<float>(value)) : value;
            if (single && !std::isfinite(result)) {
                add_error("floating literal out of range", line, column);
                advance();
                return nullptr;
            }
            advance();
            return std::make_unique<FloatLiteralExpr>(result, line, column, single);
        }

        if (check(TokenType::CHAR_LITERAL)) {
            const uint32_t line = _current_token.line, column = _current_token.column;
            std::string decoded;
            if (!decode_literal(_current_token.value, decoded) || decoded.size() != 1) {
                add_error("invalid character escape", line, column);
                advance();
                return nullptr;
            }
            advance();
            return std::make_unique<CharLiteralExpr>(decoded[0], line, column);
        }

        if (check(TokenType::STRING_LITERAL)) {
            const uint32_t line = _current_token.line, column = _current_token.column;
            std::string decoded;
            do {
                if (!decode_literal(_current_token.value, decoded)) {
                    add_error("invalid string escape", _current_token.line, _current_token.column);
                    advance();
                    return nullptr;
                }
                advance();
            } while (check(TokenType::STRING_LITERAL));
            return std::make_unique<StringLiteralExpr>(std::move(decoded), line, column);
        }

        if (check(TokenType::TRUE)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            return std::make_unique<BoolLiteralExpr>(true, line, column);
        }

        if (check(TokenType::FALSE)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            return std::make_unique<BoolLiteralExpr>(false, line, column);
        }

        if (check(TokenType::NULLPTR)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            return std::make_unique<NullptrLiteralExpr>(line, column);
        }

        if (check(TokenType::IDENTIFIER)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            std::string name = _current_token.value;
            advance();

            if (match(TokenType::COLON_COLON)) {
                if (!check(TokenType::IDENTIFIER)) {
                    add_error(
                        "expected enum member name after '::'", _current_token.line, _current_token.column
                    );
                    return nullptr;
                }

                std::string member = _current_token.value;
                advance();

                return std::make_unique<ScopeAccessExpr>(std::move(name), std::move(member), line, column);
            }

            if (match(TokenType::LPAREN)) {
                std::vector<ExprPtr> arguments;

                if (!check(TokenType::RPAREN)) {
                    while (true) {
                        ExprPtr argument = parse_assignment();
                        if (!argument) {
                            return nullptr;
                        }

                        arguments.push_back(std::move(argument));

                        if (!match(TokenType::COMMA)) {
                            break;
                        }
                    }
                }

                if (!expect(TokenType::RPAREN)) {
                    return nullptr;
                }

                return std::make_unique<CallExpr>(std::move(name), std::move(arguments), line, column);
            }

            return std::make_unique<IdentifierExpr>(std::move(name), line, column);
        }

        if (match(TokenType::LPAREN)) {
            ExprPtr expression = parse_expression();
            if (!expression) {
                return nullptr;
            }

            if (!expect(TokenType::RPAREN)) {
                return nullptr;
            }

            return expression;
        }

        if (check(TokenType::FILE_END)) {
            add_error(
                "expected expression before end of included file", _current_token.line, _current_token.column
            );
            return nullptr;
        }

        if (check(TokenType::END_OF_FILE)) {
            add_error("expected expression before end of file", _current_token.line, _current_token.column);
            return nullptr;
        }

        add_error(
            "unexpected token '" + _current_token.value + "'", _current_token.line, _current_token.column
        );
        return nullptr;
    }

    ExprPtr Parser::parse_ternary() {
        ExprPtr condition = parse_logical_or();
        if (!condition) {
            return nullptr;
        }

        if (!check(TokenType::QUESTION)) {
            return condition;
        }

        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;
        advance();

        ExprPtr then_expr = parse_expression();
        if (!then_expr) {
            return nullptr;
        }

        if (!expect(TokenType::COLON)) {
            return nullptr;
        }

        ExprPtr else_expr = parse_ternary();
        if (!else_expr) {
            return nullptr;
        }

        return std::make_unique<TernaryExpr>(
            std::move(condition), std::move(then_expr), std::move(else_expr), line, column
        );
    }

} // namespace oscc::frontend