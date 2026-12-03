#include <oscc/frontend/parser.h>

#include <cstdlib>
#include <charconv>
#include <system_error>

namespace oscc::frontend {

    namespace {

        char decode_char_literal(const std::string& text) {
            if (text.size() == 3) {
                return text[1];
            }

            if (text.size() == 4 && text[1] == '\\') {
                switch (text[2]) {
                case 'n':
                    return '\n';

                case 't':
                    return '\t';

                case 'r':
                    return '\r';

                case '0':
                    return '\0';

                case '\\':
                    return '\\';

                case '\'':
                    return '\'';

                default:
                    return text[2];
                }
            }

            return '\0';
        }

        double parse_float_literal_value(const std::string& text) {
            return std::strtod(text.c_str(), nullptr);
        }

    } // namespace

    ExprPtr Parser::parse_expression() {
        return parse_assignment();
    }

    ExprPtr Parser::parse_assignment() {
        ExprPtr left = parse_ternary();
        if (!left) {
            return nullptr;
        }

        TokenType type = _current_token.type;
        if (type != TokenType::ASSIGN &&
            type != TokenType::PLUS_ASSIGN &&
            type != TokenType::MINUS_ASSIGN &&
            type != TokenType::STAR_ASSIGN &&
            type != TokenType::SLASH_ASSIGN &&
            type != TokenType::PERCENT_ASSIGN) {
            return left;
        }

        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;
        advance();

        if (left->kind != ExprKind::IDENTIFIER &&
            left->kind != ExprKind::UNARY &&
            left->kind != ExprKind::INDEX &&
            left->kind != ExprKind::MEMBER_ACCESS) {
            add_error(
                "invalid assignment target",
                line,
                column
            );
            return nullptr;
        }

        ExprPtr right = parse_assignment();
        if (!right) {
            return nullptr;
        }

        // Desugar compound assignment: build a read-copy of left for the binary expression
        if (type != TokenType::ASSIGN) {
            BinaryOp op = BinaryOp::ADD;

            switch (type) {
            case TokenType::PLUS_ASSIGN:
                op = BinaryOp::ADD;
                break;

            case TokenType::MINUS_ASSIGN:
                op = BinaryOp::SUB;
                break;

            case TokenType::STAR_ASSIGN:
                op = BinaryOp::MUL;
                break;

            case TokenType::SLASH_ASSIGN:
                op = BinaryOp::DIV;
                break;

            case TokenType::PERCENT_ASSIGN:
                op = BinaryOp::MOD;
                break;

            default:
                add_error(
                    "unsupported assignment operator",
                    line,
                    column
                );
                return nullptr;
            }

            ExprPtr left_copy;

            if (left->kind == ExprKind::IDENTIFIER) {
                const auto* id = static_cast<const IdentifierExpr*>(left.get());

                left_copy = std::make_unique<IdentifierExpr>(
                    id->name,
                    id->line,
                    id->column
                );
            }
            else if (left->kind == ExprKind::INDEX) {
                const auto* idx = static_cast<const IndexExpr*>(left.get());

                if (!idx->base || !idx->index) {
                    add_error(
                        "invalid index expression",
                        line,
                        column
                    );
                    return nullptr;
                }

                ExprPtr base_copy;
                ExprPtr index_copy;

                if (idx->base->kind == ExprKind::IDENTIFIER) {
                    const auto* base_id = static_cast<const IdentifierExpr*>(idx->base.get());
                    base_copy = std::make_unique<IdentifierExpr>(
                        base_id->name,
                        base_id->line,
                        base_id->column
                    );
                }
                else {
                    add_error(
                        "unsupported compound assignment target",
                        line,
                        column
                    );
                    return nullptr;
                }

                if (idx->index->kind == ExprKind::INT_LITERAL) {
                    const auto* lit = static_cast<const IntLiteralExpr*>(idx->index.get());
                    index_copy = std::make_unique<IntLiteralExpr>(
                        lit->value,
                        lit->line,
                        lit->column
                    );
                }
                else if (idx->index->kind == ExprKind::IDENTIFIER) {
                    const auto* id = static_cast<const IdentifierExpr*>(idx->index.get());
                    index_copy = std::make_unique<IdentifierExpr>(
                        id->name,
                        id->line,
                        id->column
                    );
                }
                else {
                    add_error(
                        "unsupported index expression",
                        line,
                        column
                    );
                    return nullptr;
                }

                left_copy = std::make_unique<IndexExpr>(
                    std::move(base_copy),
                    std::move(index_copy),
                    idx->line,
                    idx->column
                );
            }
            else {
                add_error(
                    "unsupported compound assignment target",
                    line,
                    column
                );
                return nullptr;
            }

            right = std::make_unique<BinaryExpr>(
                op,
                std::move(left_copy),
                std::move(right),
                line,
                column
            );
        }

        // Build target by moving from left
        ExprPtr target;

        if (left->kind == ExprKind::IDENTIFIER) {
            auto* identifier = static_cast<IdentifierExpr*>(left.get());

            target = std::make_unique<IdentifierExpr>(
                identifier->name,
                identifier->line,
                identifier->column
            );
        }
        else if (left->kind == ExprKind::UNARY) {
            auto* unary = static_cast<UnaryExpr*>(left.get());

            if (unary->op != UnaryOp::DEREFERENCE || !unary->operand) {
                add_error(
                    "invalid assignment target",
                    line,
                    column
                );
                return nullptr;
            }

            target = std::make_unique<UnaryExpr>(
                unary->op,
                std::move(unary->operand),
                unary->line,
                unary->column
            );
        }
        else if (left->kind == ExprKind::INDEX) {
            auto* index_expr = static_cast<IndexExpr*>(left.get());

            target = std::make_unique<IndexExpr>(
                std::move(index_expr->base),
                std::move(index_expr->index),
                index_expr->line,
                index_expr->column
            );
        }
        else if (left->kind == ExprKind::MEMBER_ACCESS) {
            auto* member_expr = static_cast<MemberAccessExpr*>(left.get());

            target = std::make_unique<MemberAccessExpr>(
                std::move(member_expr->object),
                member_expr->member,
                member_expr->line,
                member_expr->column
            );
        }
        else {
            add_error(
                "invalid assignment target",
                line,
                column
            );
            return nullptr;
        }

        return std::make_unique<AssignmentExpr>(
            std::move(target),
            std::move(right),
            line,
            column
        );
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
                BinaryOp::OR,
                std::move(expression),
                std::move(right),
                line,
                column
            );
        }

        return expression;
    }

    ExprPtr Parser::parse_logical_and() {
        ExprPtr expression = parse_equality();
        if (!expression) {
            return nullptr;
        }

        while (check(TokenType::AND_AND)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            ExprPtr right = parse_equality();
            if (!right) {
                return nullptr;
            }

            expression = std::make_unique<BinaryExpr>(
                BinaryOp::AND,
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

            expression = std::make_unique<BinaryExpr>(
                op,
                std::move(expression),
                std::move(right),
                line,
                column
            );
        }

        return expression;
    }

    ExprPtr Parser::parse_relational() {
        ExprPtr expression = parse_additive();
        if (!expression) {
            return nullptr;
        }

        while (check(TokenType::LT) ||
            check(TokenType::GT) ||
            check(TokenType::LTE) ||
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

            ExprPtr right = parse_additive();
            if (!right) {
                return nullptr;
            }

            expression = std::make_unique<BinaryExpr>(
                op,
                std::move(expression),
                std::move(right),
                line,
                column
            );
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

            expression = std::make_unique<BinaryExpr>(
                op,
                std::move(expression),
                std::move(right),
                line,
                column
            );
        }

        return expression;
    }

    ExprPtr Parser::parse_multiplicative() {
        ExprPtr expression = parse_unary();
        if (!expression) {
            return nullptr;
        }

        while (check(TokenType::STAR) ||
            check(TokenType::SLASH) ||
            check(TokenType::PERCENT)) {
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

            expression = std::make_unique<BinaryExpr>(
                op,
                std::move(expression),
                std::move(right),
                line,
                column
            );
        }

        return expression;
    }

    ExprPtr Parser::parse_unary() {
        if (check(TokenType::SIZEOF)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            if (!expect(TokenType::LPAREN)) {
                return nullptr;
            }

            if (is_current_type_start()) {
                Type type = parse_type();

                if (!expect(TokenType::RPAREN)) {
                    return nullptr;
                }

                return std::make_unique<SizeofExpr>(type, line, column);
            }

            // Otherwise parse as expression: sizeof(x), sizeof(arr[0])
            ExprPtr expr = parse_expression();
            if (!expr) {
                return nullptr;
            }

            if (!expect(TokenType::RPAREN)) {
                return nullptr;
            }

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

            return std::make_unique<UpdateExpr>(
                UpdateOp::PRE_INCREMENT,
                std::move(operand),
                line,
                column
            );
        }

        if (check(TokenType::MINUS_MINUS)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            ExprPtr operand = parse_unary();
            if (!operand) {
                return nullptr;
            }

            return std::make_unique<UpdateExpr>(
                UpdateOp::PRE_DECREMENT,
                std::move(operand),
                line,
                column
            );
        }

        if (check(TokenType::AMPERSAND)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            ExprPtr operand = parse_unary();
            if (!operand) {
                return nullptr;
            }

            return std::make_unique<UnaryExpr>(
                UnaryOp::ADDRESS_OF,
                std::move(operand),
                line,
                column
            );
        }

        if (check(TokenType::STAR)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            advance();

            ExprPtr operand = parse_unary();
            if (!operand) {
                return nullptr;
            }

            return std::make_unique<UnaryExpr>(
                UnaryOp::DEREFERENCE,
                std::move(operand),
                line,
                column
            );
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

                if (!expect(TokenType::RPAREN)) {
                    return nullptr;
                }

                ExprPtr operand = parse_unary();
                if (!operand) {
                    return nullptr;
                }

                return std::make_unique<CastExpr>(
                    cast_type,
                    std::move(operand),
                    line,
                    column
                );
            }
        }

        return parse_postfix();
    }

    ExprPtr Parser::parse_postfix() {
        ExprPtr expression = parse_primary();
        if (!expression) {
            return nullptr;
        }

        while (true) {
            if (check(TokenType::LPAREN)) {
                const uint32_t line = _current_token.line;
                const uint32_t column = _current_token.column;
                advance();
                std::vector<ExprPtr> arguments;
                if (!check(TokenType::RPAREN)) {
                    while (true) {
                        auto argument = parse_expression();
                        if (!argument) return nullptr;
                        arguments.push_back(std::move(argument));
                        if (!match(TokenType::COMMA)) break;
                    }
                }
                if (!expect(TokenType::RPAREN)) return nullptr;
                expression = std::make_unique<CallExpr>(std::move(expression), std::move(arguments), line, column);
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

                expression = std::make_unique<IndexExpr>(
                    std::move(expression),
                    std::move(index),
                    line,
                    column
                );
                continue;
            }

            if (match(TokenType::DOT)) {
                const uint32_t line = _current_token.line;
                const uint32_t column = _current_token.column;

                if (!check(TokenType::IDENTIFIER)) {
                    add_error(
                        "expected member name after '.'",
                        _current_token.line,
                        _current_token.column
                    );
                    return nullptr;
                }

                std::string member = _current_token.value;
                advance();

                expression = std::make_unique<MemberAccessExpr>(
                    std::move(expression),
                    std::move(member),
                    line,
                    column
                );
                continue;
            }

            if (match(TokenType::ARROW)) {
                const uint32_t line = _current_token.line;
                const uint32_t column = _current_token.column;

                if (!check(TokenType::IDENTIFIER)) {
                    add_error(
                        "expected member name after '->'",
                        _current_token.line,
                        _current_token.column
                    );
                    return nullptr;
                }

                std::string member = _current_token.value;
                advance();

                auto deref = std::make_unique<UnaryExpr>(
                    UnaryOp::DEREFERENCE,
                    std::move(expression),
                    line,
                    column
                );

                expression = std::make_unique<MemberAccessExpr>(
                    std::move(deref),
                    std::move(member),
                    line,
                    column
                );
                continue;
            }

            if (check(TokenType::PLUS_PLUS)) {
                const uint32_t line = _current_token.line;
                const uint32_t column = _current_token.column;
                advance();

                expression = std::make_unique<UpdateExpr>(
                    UpdateOp::POST_INCREMENT,
                    std::move(expression),
                    line,
                    column
                );
                continue;
            }

            if (check(TokenType::MINUS_MINUS)) {
                const uint32_t line = _current_token.line;
                const uint32_t column = _current_token.column;
                advance();

                expression = std::make_unique<UpdateExpr>(
                    UpdateOp::POST_DECREMENT,
                    std::move(expression),
                    line,
                    column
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
            const auto& text = _current_token.value;
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
            if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) {
                add_error("integer literal is out of range", line, column);
                advance();
                return nullptr;
            }
            advance();
            return std::make_unique<IntLiteralExpr>(value, line, column);
        }

        if (check(TokenType::FLOAT_LITERAL)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            const auto& text = _current_token.value;
            const bool single = !text.empty() && (text.back() == 'f' || text.back() == 'F');
            const double value = single ? static_cast<double>(std::strtof(text.c_str(), nullptr)) : parse_float_literal_value(text);
            advance();

            return std::make_unique<FloatLiteralExpr>(value, line, column, single);
        }

        if (check(TokenType::CHAR_LITERAL)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            const char value = decode_char_literal(_current_token.value);
            advance();

            return std::make_unique<CharLiteralExpr>(value, line, column);
        }

        if (check(TokenType::STRING_LITERAL)) {
            const uint32_t line = _current_token.line;
            const uint32_t column = _current_token.column;
            std::string raw = _current_token.value;
            advance();

            std::string decoded;

            for (size_t i = 1; i + 1 < raw.size(); ++i) {
                if (raw[i] == '\\' && i + 2 < raw.size()) {
                    ++i;

                    switch (raw[i]) {
                    case 'n':
                        decoded.push_back('\n');
                        break;

                    case 't':
                        decoded.push_back('\t');
                        break;

                    case 'r':
                        decoded.push_back('\r');
                        break;

                    case '0':
                        decoded.push_back('\0');
                        break;

                    case '\\':
                        decoded.push_back('\\');
                        break;

                    case '"':
                        decoded.push_back('"');
                        break;

                    default:
                        decoded.push_back(raw[i]);
                        break;
                    }
                }
                else {
                    decoded.push_back(raw[i]);
                }
            }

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
                        "expected enum member name after '::'",
                        _current_token.line,
                        _current_token.column
                    );
                    return nullptr;
                }

                std::string member = _current_token.value;
                advance();

                return std::make_unique<ScopeAccessExpr>(
                    std::move(name),
                    std::move(member),
                    line,
                    column
                );
            }

            if (match(TokenType::LPAREN)) {
                std::vector<ExprPtr> arguments;

                if (!check(TokenType::RPAREN)) {
                    while (true) {
                        ExprPtr argument = parse_expression();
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
                "expected expression before end of included file",
                _current_token.line,
                _current_token.column
            );
            return nullptr;
        }

        if (check(TokenType::END_OF_FILE)) {
            add_error(
                "expected expression before end of file",
                _current_token.line,
                _current_token.column
            );
            return nullptr;
        }

        add_error(
            "unexpected token '" + _current_token.value + "'",
            _current_token.line,
            _current_token.column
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

        ExprPtr then_expr = parse_ternary();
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
            std::move(condition),
            std::move(then_expr),
            std::move(else_expr),
            line,
            column
        );
    }

} // namespace oscc::frontend