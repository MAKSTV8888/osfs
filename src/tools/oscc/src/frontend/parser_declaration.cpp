#include <oscc/frontend/parser.h>
#include <oscc/frontend/integer_literal.h>
#include <algorithm>
#include <charconv>
#include <system_error>
#include <limits>

namespace oscc::frontend {

    std::unique_ptr<Function> Parser::parse_function(
        Type return_type, std::string name, uint32_t line, uint32_t column
    ) {
        bool is_variadic = false;
        std::vector<Parameter> parameters = parse_parameter_list(is_variadic);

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
        function->is_variadic = is_variadic;
        function->body = std::move(body);
        function->line = line;
        function->column = column;

        return function;
    }

    std::vector<Parameter> Parser::parse_parameter_list(bool& is_variadic) {
        is_variadic = false;
        std::vector<Parameter> parameters;
        if (check(TokenType::RPAREN)) {
            return parameters;
        }
        // A sole void denotes an empty parameter list, not a void object.
        if (check(TokenType::VOID) && _token_index < _tokens.size() &&
            _tokens[_token_index].type == TokenType::RPAREN) {
            advance();
            return parameters;
        }
        while (true) {
            if (match(TokenType::ELLIPSIS)) {
                if (parameters.empty()) {
                    add_error("variadic function requires a named parameter", _current_token.line, _current_token.column);
                }
                is_variadic = true;
                if (!check(TokenType::RPAREN)) {
                    add_error("ellipsis must be the last parameter", _current_token.line, _current_token.column);
                }
                break;
            }
            if (!is_current_type_start()) {
                add_error("expected parameter type", _current_token.line, _current_token.column);
                parameters.clear();
                return parameters;
            }
            Type type = parse_type();
            if (type.kind == TypeKind::VOID && type.pointer_depth == 0) {
                add_error("void must be the sole parameter", _current_token.line, _current_token.column);
            }
            std::string name;
            bool pointer_to_array = false;
            if (check(TokenType::LPAREN) && _token_index < _tokens.size() &&
                _tokens[_token_index].type == TokenType::STAR) {
                advance();
                advance();
                if (check(TokenType::IDENTIFIER)) {
                    name = _current_token.value;
                    advance();
                }
                if (!expect(TokenType::RPAREN) || !check(TokenType::LBRACKET)) {
                    add_error(
                        "expected pointer-to-array parameter", _current_token.line, _current_token.column
                    );
                    parameters.clear();
                    return parameters;
                }
                add_pointer(type);
                ++type.array_pointer_depth;
                if (!parse_array_extents(type)) {
                    parameters.clear();
                    return parameters;
                }
                pointer_to_array = true;
            }
            else if (check(TokenType::IDENTIFIER)) {
                name = _current_token.value;
                advance();
            }
            if (!pointer_to_array && match(TokenType::LBRACKET)) {
                if (!check(TokenType::RBRACKET)) {
                    if (!check(TokenType::INT_LITERAL)) {
                        add_error(
                            "expected fixed parameter array bound", _current_token.line, _current_token.column
                        );
                        parameters.clear();
                        return parameters;
                    }
                    int64_t bits = 0;
                    Type literal_type{};
                    if (!parse_integer_literal(_current_token.value, bits, literal_type) ||
                        std::bit_cast<uint64_t>(bits) == 0 || std::bit_cast<uint64_t>(bits) > UINT32_MAX) {
                        add_error(
                            "parameter array bound must be positive and in range",
                            _current_token.line,
                            _current_token.column
                        );
                        parameters.clear();
                        return parameters;
                    }
                    advance();
                }
                if (!expect(TokenType::RBRACKET) || !parse_array_extents(type)) {
                    parameters.clear();
                    return parameters;
                }
                add_pointer(type);
                if (!type.array_extents.empty()) {
                    ++type.array_pointer_depth;
                }
            }
            parameters.push_back(Parameter{ type, std::move(name) });
            if (!match(TokenType::COMMA)) {
                break;
            }
        }
        return parameters;
    }

    ExprPtr Parser::parse_initializer() {
        if (!check(TokenType::LBRACE)) {
            return parse_expression();
        }
        const uint32_t line = _current_token.line, column = _current_token.column;
        advance();
        auto list = std::make_unique<InitializerListExpr>(line, column);
        while (!check(TokenType::RBRACE) && !check(TokenType::END_OF_FILE)) {
            std::vector<InitializerEntry> designators;
            while (check(TokenType::DOT) || check(TokenType::LBRACKET)) {
                InitializerEntry designator;
                if (match(TokenType::DOT)) {
                    if (!check(TokenType::IDENTIFIER)) {
                        add_error("expected field designator", _current_token.line, _current_token.column);
                        return nullptr;
                    }
                    designator.member = _current_token.value;
                    advance();
                }
                else {
                    advance();
                    int64_t bits = 0;
                    Type type{};
                    if (!check(TokenType::INT_LITERAL) ||
                        !parse_integer_literal(_current_token.value, bits, type) ||
                        std::bit_cast<uint64_t>(bits) > UINT32_MAX - 1) {
                        add_error(
                            "array designator requires a nonnegative constant index",
                            _current_token.line,
                            _current_token.column
                        );
                        return nullptr;
                    }
                    designator.index = bits;
                    advance();
                    if (!expect(TokenType::RBRACKET)) {
                        return nullptr;
                    }
                }
                designators.push_back(std::move(designator));
            }
            if (!designators.empty() && !expect(TokenType::ASSIGN)) {
                return nullptr;
            }
            ExprPtr value = parse_initializer();
            if (!value) {
                return nullptr;
            }
            while (designators.size() > 1) {
                auto nested = std::make_unique<InitializerListExpr>(line, column);
                auto entry = std::move(designators.back());
                designators.pop_back();
                entry.value = std::move(value);
                nested->entries.push_back(std::move(entry));
                value = std::move(nested);
            }
            InitializerEntry entry;
            if (!designators.empty()) {
                entry = std::move(designators.front());
            }
            entry.value = std::move(value);
            list->entries.push_back(std::move(entry));
            if (!match(TokenType::COMMA)) {
                break;
            }
        }
        if (!expect(TokenType::RBRACE)) {
            return nullptr;
        }
        return list;
    }

    uint32_t Parser::infer_array_bound(const Expression& initializer) {
        if (initializer.kind == ExprKind::STRING_LITERAL) {
            const auto& value = static_cast<const StringLiteralExpr&>(initializer).value;
            if (value.size() >= UINT32_MAX) {
                return 0;
            }
            return static_cast<uint32_t>(value.size() + 1);
        }
        if (initializer.kind != ExprKind::INITIALIZER_LIST) {
            return 0;
        }
        const auto& list = static_cast<const InitializerListExpr&>(initializer);
        if (list.entries.size() == 1 && list.entries[0].value &&
            list.entries[0].value->kind == ExprKind::STRING_LITERAL && list.entries[0].member.empty() &&
            list.entries[0].index < 0) {
            return infer_array_bound(*list.entries[0].value);
        }
        uint64_t next = 0, high = 0;
        for (const auto& entry : list.entries) {
            if (entry.index >= 0) {
                next = static_cast<uint64_t>(entry.index);
            }
            high = std::max(high, ++next);
        }
        return high <= UINT32_MAX ? static_cast<uint32_t>(high) : 0;
    }

    bool Parser::parse_array_extents(Type& type) {
        while (match(TokenType::LBRACKET)) {
            int64_t bits = 0;
            Type literal_type{};
            if (!check(TokenType::INT_LITERAL) ||
                !parse_integer_literal(_current_token.value, bits, literal_type) ||
                std::bit_cast<uint64_t>(bits) == 0 || std::bit_cast<uint64_t>(bits) > UINT32_MAX) {
                add_error(
                    "array size must be a positive fixed bound", _current_token.line, _current_token.column
                );
                return false;
            }
            type.array_extents.push_back(static_cast<uint32_t>(std::bit_cast<uint64_t>(bits)));
            advance();
            if (!expect(TokenType::RBRACKET)) {
                return false;
            }
        }
        return true;
    }

    bool Parser::parse_field_array_bound(uint32_t& size) {
        size = 0;
        if (!match(TokenType::LBRACKET)) {
            return true;
        }
        if (!check(TokenType::INT_LITERAL)) {
            add_error("expected fixed array size for field", _current_token.line, _current_token.column);
            return false;
        }
        int64_t bits = 0;
        Type literal_type{};
        if (!parse_integer_literal(_current_token.value, bits, literal_type) ||
            std::bit_cast<uint64_t>(bits) == 0 || std::bit_cast<uint64_t>(bits) > UINT32_MAX) {
            add_error(
                "field array size must be positive and in range", _current_token.line, _current_token.column
            );
            return false;
        }
        size = static_cast<uint32_t>(std::bit_cast<uint64_t>(bits));
        advance();
        return expect(TokenType::RBRACKET);
    }

    bool Parser::evaluate_integer_constant(const Expression& expression, int64_t& value) const {
        // Even an unevaluated operand must belong to the supported constant
        // expression grammar; short circuit only suppresses evaluation errors.
        const auto valid = [&](const auto& self, const Expression& node) -> bool {
            switch (node.kind) {
            case ExprKind::INT_LITERAL:
                return !static_cast<const IntLiteralExpr&>(node).literal_type.is_unsigned;
            case ExprKind::CHAR_LITERAL:
            case ExprKind::BOOL_LITERAL:
                return true;
            case ExprKind::IDENTIFIER:
                return _enum_constants.count(static_cast<const IdentifierExpr&>(node).name) != 0;
            case ExprKind::SCOPE_ACCESS: {
                const auto& scoped = static_cast<const ScopeAccessExpr&>(node);
                return _enum_constants.count(scoped.scope_name + "::" + scoped.member_name) != 0;
            }
            case ExprKind::UNARY: {
                const auto& unary = static_cast<const UnaryExpr&>(node);
                return unary.operand && (unary.op == UnaryOp::POSITIVE || unary.op == UnaryOp::NEGATE ||
                    unary.op == UnaryOp::NOT || unary.op == UnaryOp::BIT_NOT) && self(self, *unary.operand);
            }
            case ExprKind::BINARY: {
                const auto& binary = static_cast<const BinaryExpr&>(node);
                switch (binary.op) {
                case BinaryOp::ADD: case BinaryOp::SUB: case BinaryOp::MUL: case BinaryOp::DIV:
                case BinaryOp::MOD: case BinaryOp::SHIFT_LEFT: case BinaryOp::SHIFT_RIGHT:
                case BinaryOp::BIT_AND: case BinaryOp::BIT_OR: case BinaryOp::BIT_XOR:
                case BinaryOp::EQ: case BinaryOp::NEQ: case BinaryOp::LT: case BinaryOp::GT:
                case BinaryOp::LTE: case BinaryOp::GTE: case BinaryOp::AND: case BinaryOp::OR:
                    return binary.left && binary.right && self(self, *binary.left) && self(self, *binary.right);
                default:
                    return false;
                }
            }
            case ExprKind::TERNARY: {
                const auto& ternary = static_cast<const TernaryExpr&>(node);
                return ternary.condition && ternary.then_expr && ternary.else_expr &&
                    self(self, *ternary.condition) && self(self, *ternary.then_expr) && self(self, *ternary.else_expr);
            }
            default: return false;
            }
        };
        if (!valid(valid, expression)) return false;
        const auto eval = [&](const auto& self, const Expression& node, int64_t& out) -> bool {
            const int64_t min = (std::numeric_limits<int64_t>::min)();
            const int64_t max = (std::numeric_limits<int64_t>::max)();
            if (node.kind == ExprKind::INT_LITERAL) {
                const auto& literal = static_cast<const IntLiteralExpr&>(node);
                if (literal.literal_type.is_unsigned && literal.value < 0) return false;
                out = literal.value;
                return true;
            }
            if (node.kind == ExprKind::CHAR_LITERAL) {
                out = static_cast<const CharLiteralExpr&>(node).value;
                return true;
            }
            if (node.kind == ExprKind::BOOL_LITERAL) {
                out = static_cast<const BoolLiteralExpr&>(node).value ? 1 : 0;
                return true;
            }
            if (node.kind == ExprKind::IDENTIFIER || node.kind == ExprKind::SCOPE_ACCESS) {
                std::string name;
                if (node.kind == ExprKind::IDENTIFIER) {
                    name = static_cast<const IdentifierExpr&>(node).name;
                }
                else {
                    const auto& scoped = static_cast<const ScopeAccessExpr&>(node);
                    name = scoped.scope_name + "::" + scoped.member_name;
                }
                const auto found = _enum_constants.find(name);
                if (found == _enum_constants.end()) return false;
                out = found->second;
                return true;
            }
            if (node.kind == ExprKind::UNARY) {
                const auto& unary = static_cast<const UnaryExpr&>(node);
                if (!unary.operand || !self(self, *unary.operand, out)) return false;
                switch (unary.op) {
                case UnaryOp::POSITIVE: return true;
                case UnaryOp::NEGATE:
                    if (out == min) return false;
                    out = -out;
                    return true;
                case UnaryOp::NOT: out = !out; return true;
                case UnaryOp::BIT_NOT: out = ~out; return true;
                default: return false;
                }
            }
            if (node.kind == ExprKind::TERNARY) {
                const auto& ternary = static_cast<const TernaryExpr&>(node);
                int64_t condition = 0;
                if (!ternary.condition || !ternary.then_expr || !ternary.else_expr ||
                    !self(self, *ternary.condition, condition)) return false;
                return self(self, condition ? *ternary.then_expr : *ternary.else_expr, out);
            }
            if (node.kind != ExprKind::BINARY) return false;
            const auto& binary = static_cast<const BinaryExpr&>(node);
            int64_t a = 0, b = 0;
            if (!binary.left || !binary.right || !self(self, *binary.left, a)) return false;
            if (binary.op == BinaryOp::AND && !a) { out = 0; return true; }
            if (binary.op == BinaryOp::OR && a) { out = 1; return true; }
            if (!self(self, *binary.right, b)) return false;
            switch (binary.op) {
            case BinaryOp::ADD:
                if ((b > 0 && a > max - b) || (b < 0 && a < min - b)) return false;
                out = a + b; return true;
            case BinaryOp::SUB:
                if ((b < 0 && a > max + b) || (b > 0 && a < min + b)) return false;
                out = a - b; return true;
            case BinaryOp::MUL:
                if ((a > 0 && b > 0 && a > max / b) || (a > 0 && b < 0 && b < min / a) ||
                    (a < 0 && b > 0 && a < min / b) || (a < 0 && b < 0 && a < max / b)) return false;
                out = a * b; return true;
            case BinaryOp::DIV:
            case BinaryOp::MOD:
                if (!b || (a == min && b == -1)) return false;
                out = binary.op == BinaryOp::DIV ? a / b : a % b; return true;
            case BinaryOp::SHIFT_LEFT:
                if (a < 0 || b < 0 || b >= 63 || a > (max >> b)) return false;
                out = a << b; return true;
            case BinaryOp::SHIFT_RIGHT:
                if (a < 0 || b < 0 || b >= 64) return false;
                out = a >> b; return true;
            case BinaryOp::BIT_AND: out = a & b; return true;
            case BinaryOp::BIT_OR: out = a | b; return true;
            case BinaryOp::BIT_XOR: out = a ^ b; return true;
            case BinaryOp::EQ: out = a == b; return true;
            case BinaryOp::NEQ: out = a != b; return true;
            case BinaryOp::LT: out = a < b; return true;
            case BinaryOp::GT: out = a > b; return true;
            case BinaryOp::LTE: out = a <= b; return true;
            case BinaryOp::GTE: out = a >= b; return true;
            case BinaryOp::AND: out = a && b; return true;
            case BinaryOp::OR: out = a || b; return true;
            default: return false;
            }
        };
        return eval(eval, expression, value);
    }

    bool Parser::parse_aggregate_field(const Type& base_type, StructField& field) {
        field.type = base_type;
        parse_pointer_declarator(field.type);
        if (check(TokenType::IDENTIFIER)) {
            field.name = _current_token.value;
            advance();
        }
        if (match(TokenType::COLON)) {
            int64_t bits = 0;
            ExprPtr width = parse_ternary();
            if (!width || !evaluate_integer_constant(*width, bits) || bits < 0 || bits > 64) {
                add_error("bit-field width must be an integer constant in range", _current_token.line, _current_token.column);
                return false;
            }
            field.bit_width = static_cast<int32_t>(bits);
            if (field.bit_width == 0 && !field.name.empty()) {
                add_error("zero-width bit-field must be unnamed", _current_token.line, _current_token.column);
                return false;
            }
            return true;
        }
        if (field.name.empty()) {
            add_error("expected field name or unnamed bit-field", _current_token.line, _current_token.column);
            return false;
        }
        return parse_field_array_bound(field.array_size) && parse_array_extents(field.type);
    }

    std::unique_ptr<StructDef> Parser::parse_struct_definition() {
        const uint8_t packing = _current_token.packing;
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        if (!expect(TokenType::STRUCT)) {
            return nullptr;
        }

        if (!check(TokenType::IDENTIFIER)) {
            add_error("expected struct name", _current_token.line, _current_token.column);
            return nullptr;
        }

        std::string name = _current_token.value;
        advance();

        if (!expect(TokenType::LBRACE)) {
            return nullptr;
        }

        std::vector<StructField> fields;

        while (!check(TokenType::RBRACE) && !check(TokenType::END_OF_FILE)) {
            const Type base_type = parse_type(false);
            do {
                StructField field{};
                if (!parse_aggregate_field(base_type, field)) {
                    return nullptr;
                }
                fields.push_back(std::move(field));
            } while (match(TokenType::COMMA));
            if (!expect(TokenType::SEMICOLON)) {
                return nullptr;
            }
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
        struct_def->packing = packing;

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
            add_error("expected enum name", _current_token.line, _current_token.column);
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
                add_error("expected enum value name", _current_token.line, _current_token.column);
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
                        "expected integer literal in enum value", _current_token.line, _current_token.column
                    );
                    return nullptr;
                }

                int64_t literal_bits = 0;
                Type literal_type{};
                const bool valid = parse_integer_literal(_current_token.value, literal_bits, literal_type);
                const uint64_t magnitude = std::bit_cast<uint64_t>(literal_bits);
                const uint64_t limit = negative ? uint64_t{ INT64_MAX } + 1 : uint64_t{ INT64_MAX };
                if (!valid || magnitude > limit) {
                    add_error(
                        "enum integer literal is out of range", _current_token.line, _current_token.column
                    );
                    return nullptr;
                }
                value = negative && magnitude == uint64_t{ INT64_MAX } + 1 ? INT64_MIN
                        : negative                                         ? -static_cast<int64_t>(magnitude)
                                                                           : static_cast<int64_t>(magnitude);

                advance();
            }

            _enum_constants[name + "::" + value_name] = value;
            if (!is_class) _enum_constants[value_name] = value;
            values.push_back(EnumValue{ std::move(value_name), value });
            const bool at_limit = value == (std::numeric_limits<int64_t>::max)();
            next_value = at_limit ? value : value + 1;

            if (match(TokenType::COMMA)) {
                if (check(TokenType::RBRACE)) {
                    break;
                }
                if (at_limit && check(TokenType::IDENTIFIER)) {
                    // An explicit following value may reset the sequence.
                    const bool has_explicit =
                        _token_index < _tokens.size() && _tokens[_token_index].type == TokenType::ASSIGN;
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
        const uint8_t packing = _current_token.packing;
        const uint32_t line = _current_token.line;
        const uint32_t column = _current_token.column;

        if (!expect(TokenType::UNION)) {
            return nullptr;
        }

        if (!check(TokenType::IDENTIFIER)) {
            add_error("expected union name", _current_token.line, _current_token.column);
            return nullptr;
        }

        std::string name = _current_token.value;
        advance();

        if (!expect(TokenType::LBRACE)) {
            return nullptr;
        }

        std::vector<StructField> fields;

        while (!check(TokenType::RBRACE) && !check(TokenType::END_OF_FILE)) {
            const Type base_type = parse_type(false);
            do {
                StructField field{};
                if (!parse_aggregate_field(base_type, field)) {
                    return nullptr;
                }
                fields.push_back(std::move(field));
            } while (match(TokenType::COMMA));
            if (!expect(TokenType::SEMICOLON)) {
                return nullptr;
            }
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
        union_def->packing = packing;

        return union_def;
    }

    bool Parser::parse_typedef() {
        if (!expect(TokenType::TYPEDEF)) {
            return false;
        }

        Type type = parse_type();

        const bool is_function_pointer_typedef = check(TokenType::LPAREN) && _token_index < _tokens.size() &&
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
                add_error("expected alias name", _current_token.line, _current_token.column);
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
            add_error("expected alias name", _current_token.line, _current_token.column);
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