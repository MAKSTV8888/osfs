#include <oscc/frontend/parser.h>
#include <oscc/frontend/integer_literal.h>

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
            _current_token = Token{ TokenType::END_OF_FILE, "", "", 0, 0 };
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

    Type Parser::parse_type(bool include_pointers) {
        Type type{ TypeKind::INT, 0, "", false };

        bool has_const = false;
        bool has_volatile = false;
        bool is_alias = false;

        while (check(TokenType::CONST) || check(TokenType::VOLATILE)) {
            if (match(TokenType::CONST)) has_const = true;
            else if (match(TokenType::VOLATILE)) has_volatile = true;
        }

        bool has_unsigned = false;
        bool has_signed = false;
        const auto is_builtin_specifier = [](TokenType token) {
            return token == TokenType::SIGNED || token == TokenType::UNSIGNED || token == TokenType::CHAR ||
                token == TokenType::SHORT || token == TokenType::INT || token == TokenType::LONG ||
                token == TokenType::FLOAT || token == TokenType::DOUBLE || token == TokenType::BOOL ||
                token == TokenType::VOID;
        };
        if (is_builtin_specifier(_current_token.type)) {
            unsigned sign_count = 0, unsigned_count = 0, char_count = 0, short_count = 0;
            unsigned int_count = 0, long_count = 0, float_count = 0, double_count = 0;
            unsigned bool_count = 0, void_count = 0;
            while (is_builtin_specifier(_current_token.type) || check(TokenType::CONST) ||
                   check(TokenType::VOLATILE)) {
                switch (_current_token.type) {
                case TokenType::SIGNED: ++sign_count; break;
                case TokenType::UNSIGNED: ++unsigned_count; break;
                case TokenType::CHAR: ++char_count; break;
                case TokenType::SHORT: ++short_count; break;
                case TokenType::INT: ++int_count; break;
                case TokenType::LONG: ++long_count; break;
                case TokenType::FLOAT: ++float_count; break;
                case TokenType::DOUBLE: ++double_count; break;
                case TokenType::BOOL: ++bool_count; break;
                case TokenType::VOID: ++void_count; break;
                case TokenType::CONST: has_const = true; break;
                case TokenType::VOLATILE: has_volatile = true; break;
                default: break;
                }
                advance();
            }
            has_unsigned = unsigned_count != 0;
            has_signed = sign_count != 0;
            const bool invalid_sign = sign_count + unsigned_count > 1;
            const bool invalid_count = char_count > 1 || short_count > 1 || int_count > 1 || long_count > 2 ||
                float_count > 1 || double_count > 1 || bool_count > 1 || void_count > 1;
            const unsigned categories = (char_count != 0) + (short_count != 0) + (long_count != 0) +
                (float_count != 0) + (double_count != 0) + (bool_count != 0) + (void_count != 0);
            const bool long_double = long_count == 1 && double_count == 1 && categories == 2;
            const bool invalid_group = categories > 1 && !long_double;
            const bool nonsigned = float_count || double_count || bool_count || void_count;
            const bool invalid_extra_int = int_count && (char_count || float_count || double_count ||
                                                        bool_count || void_count);
            if (invalid_sign || invalid_count || invalid_group || invalid_extra_int ||
                (nonsigned && (has_signed || has_unsigned))) {
                add_error("invalid combination of type specifiers", _current_token.line, _current_token.column);
            }
            if (void_count) type.kind = TypeKind::VOID;
            else if (bool_count) type.kind = TypeKind::BOOL;
            else if (float_count) type.kind = TypeKind::FLOAT;
            else if (double_count) type.kind = TypeKind::DOUBLE; // LLP64 long double is also 64-bit.
            else if (char_count) type.kind = TypeKind::CHAR;
            else if (short_count) type.kind = TypeKind::SHORT;
            else if (long_count == 1) type.kind = TypeKind::LONG;
            else if (long_count == 2) type.kind = TypeKind::LONG_LONG;
            else type.kind = TypeKind::INT;
        }
        else if (match(TokenType::STRUCT)) {
            if (!check(TokenType::IDENTIFIER)) {
                add_error("expected struct name after 'struct'", _current_token.line, _current_token.column);
            }
            else {
                type.kind = TypeKind::STRUCT;
                type.struct_name = _current_token.value;
                advance();
            }
        }
        else if (match(TokenType::ENUM)) {
            if (!check(TokenType::IDENTIFIER)) {
                add_error("expected enum name after 'enum'", _current_token.line, _current_token.column);
            }
            else {
                type.kind = TypeKind::ENUM;
                type.struct_name = _current_token.value;
                advance();
            }
        }
        else if (match(TokenType::UNION)) {
            if (!check(TokenType::IDENTIFIER)) {
                add_error("expected union name after 'union'", _current_token.line, _current_token.column);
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
        if (!is_alias) {
            type.is_unsigned = has_unsigned;
        }
        while (check(TokenType::CONST) || check(TokenType::VOLATILE)) {
            if (match(TokenType::CONST)) has_const = true;
            else if (match(TokenType::VOLATILE)) has_volatile = true;
        }
        if (has_const) type.is_const = true;
        if (has_volatile) type.is_volatile = true;

        if (include_pointers) {
            parse_pointer_declarator(type);
        }
        return type;
    }

    void Parser::parse_pointer_declarator(Type& type) {
        while (match(TokenType::STAR)) {
            const bool points_to_array_layer = !type.array_extents.empty();
            if (type.is_function_type) type.is_function_type = false;
            else {
                add_pointer(type);
                if (points_to_array_layer) ++type.array_pointer_depth;
            }
            while (check(TokenType::CONST) || check(TokenType::VOLATILE)) {
                if (match(TokenType::CONST)) type.is_const = true;
                else if (match(TokenType::VOLATILE)) type.is_volatile = true;
            }
        }
    }

    bool Parser::try_parse_function_pointer_type(Type& out_type) {
        // Called after parsing: return_type (*name)
        // Current token must be the parameter list '('.
        // Parse only the function parameter types: (int, float, ...)

        if (!expect(TokenType::LPAREN)) {
            return false;
        }

        std::vector<Type> param_types;
        bool is_variadic = false;
        const auto parameters = parse_parameter_list(is_variadic);
        for (const auto& parameter : parameters) {
            param_types.push_back(parameter.type);
        }
        if (!expect(TokenType::RPAREN)) {
            return false;
        }

        out_type.fn_param_types = std::move(param_types);
        out_type.fn_is_variadic = is_variadic;
        return true;
    }

    std::unique_ptr<Program> Parser::parse_program() {
        auto program = std::make_unique<Program>();
        _active_program = program.get();

        size_t iteration_start = _token_index;

        auto recover_top_level = [&]() {
            const size_t token_index_before = _token_index;

            synchronize();

            // A storage-class token can be a recovery boundary but is not yet
            // a valid top-level declaration. Always make progress in that case.
            if (_token_index == token_index_before && !check(TokenType::END_OF_FILE) &&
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

            if (check(TokenType::STATIC_ASSERT)) {
                if (!parse_static_assert()) recover_top_level();
                continue;
            }

            if (check(TokenType::TYPEDEF)) {
                if (!parse_typedef()) {
                    recover_top_level();
                }
                continue;
            }

            if ((check(TokenType::STRUCT) || check(TokenType::UNION)) &&
                _token_index + 1 < _tokens.size() && _tokens[_token_index].type == TokenType::IDENTIFIER &&
                _tokens[_token_index + 1].type == TokenType::SEMICOLON) {
                const bool is_struct = check(TokenType::STRUCT);
                advance();
                if (is_struct) _struct_names.insert(_current_token.value);
                else _union_names.insert(_current_token.value);
                advance();
                advance();
                continue;
            }

            if (check(TokenType::ENUM) && _token_index + 1 < _tokens.size() &&
                (_tokens[_token_index + 1].type == TokenType::LBRACE ||
                 _tokens[_token_index].type == TokenType::CLASS)) {
                auto enum_def = parse_enum_definition();
                if (!enum_def) {
                    recover_top_level();
                    continue;
                }

                _enum_names.insert(enum_def->name);
                program->enums.push_back(std::move(enum_def));
                continue;
            }

            if (check(TokenType::UNION) && _token_index + 1 < _tokens.size() &&
                _tokens[_token_index + 1].type == TokenType::LBRACE) {
                auto union_def = parse_union_definition();
                if (!union_def) {
                    recover_top_level();
                    continue;
                }

                _union_names.insert(union_def->name);
                program->unions.push_back(std::move(union_def));
                continue;
            }

            if (check(TokenType::STRUCT) && _token_index + 1 < _tokens.size() &&
                _tokens[_token_index + 1].type == TokenType::LBRACE) {
                auto struct_def = parse_struct_definition();
                if (!struct_def) {
                    recover_top_level();
                    continue;
                }

                _struct_names.insert(struct_def->name);
                program->structs.push_back(std::move(struct_def));
                continue;
            }

            const bool is_extern = match(TokenType::EXTERN);
            const bool is_static = !is_extern && match(TokenType::STATIC);

            if (!is_current_type_start()) {
                add_error("expected declaration", _current_token.line, _current_token.column);
                recover_top_level();
                continue;
            }

            const Type base_type = parse_type(false);
            Type type = base_type;
            parse_pointer_declarator(type);

            uint32_t name_line = _current_token.line;
            uint32_t name_column = _current_token.column;
            std::string name;
            uint32_t array_size = 0;
            bool inferred_array = false;
            bool parsed_recursive = false;
            if (is_recursive_pointer_declarator()) {
                bool function_declarator = false, is_variadic = false;
                std::vector<Parameter> parameters;
                if (!parse_recursive_pointer_declarator(type, name, array_size, inferred_array, false,
                                                         function_declarator, parameters, is_variadic)) {
                    recover_top_level();
                    continue;
                }
                if (function_declarator) {
                    auto function = std::make_unique<Function>();
                    function->source_order = iteration_start;
                    function->return_type = type;
                    function->is_static = is_static;
                    function->name = std::move(name);
                    function->parameters = std::move(parameters);
                    function->is_variadic = is_variadic;
                    function->line = name_line;
                    function->column = name_column;
                    if (match(TokenType::SEMICOLON)) {
                        function->is_extern = true;
                    } else {
                        function->is_extern = false;
                        ConstantScope parameter_scope(*this);
                        for (const auto& parameter : function->parameters) {
                            if (!parameter.name.empty()) {
                                _constant_shadow_scopes.back().insert(parameter.name);
                                _constant_object_scopes.back()[parameter.name] = parameter.type;
                            }
                        }
                        function->body = parse_block_statement();
                        if (!function->body) {
                            recover_top_level();
                            continue;
                        }
                    }
                    program->functions.push_back(std::move(function));
                    continue;
                }
                parsed_recursive = true;
            }
            if (!parsed_recursive && is_function_returning_pointer_declarator()) {
                std::vector<Parameter> parameters;
                bool is_variadic = false;
                if (!parse_function_returning_pointer_declarator(type, name, parameters, is_variadic)) {
                    recover_top_level();
                    continue;
                }
                auto function = std::make_unique<Function>();
                function->source_order = iteration_start;
                function->return_type = type;
                function->is_static = is_static;
                function->name = std::move(name);
                function->parameters = std::move(parameters);
                function->is_variadic = is_variadic;
                function->line = name_line;
                function->column = name_column;
                if (match(TokenType::SEMICOLON)) {
                    function->is_extern = true;
                } else {
                    function->is_extern = false;
                    ConstantScope parameter_scope(*this);
                    for (const auto& parameter : function->parameters) {
                        if (!parameter.name.empty()) {
                            _constant_shadow_scopes.back().insert(parameter.name);
                            _constant_object_scopes.back()[parameter.name] = parameter.type;
                        }
                    }
                    function->body = parse_block_statement();
                    if (!function->body) {
                        recover_top_level();
                        continue;
                    }
                }
                program->functions.push_back(std::move(function));
                continue;
            }
            bool parenthesized = parsed_recursive || is_parenthesized_pointer_declarator();
            if (parenthesized && !parsed_recursive) {
                if (!parse_parenthesized_pointer_declarator(type, name, array_size, inferred_array, false)) {
                    recover_top_level();
                    continue;
                }
            } else if (!parenthesized) {
                if (!check(TokenType::IDENTIFIER)) {
                    add_error("expected identifier", _current_token.line, _current_token.column);
                    recover_top_level();
                    continue;
                }
                name = _current_token.value;
                advance();
            }

            if (type.is_function_type && !check(TokenType::LPAREN) && !check(TokenType::LBRACKET)) {
                auto function = std::make_unique<Function>();
                function->source_order = iteration_start;
                function->is_static = is_static;
                function->return_type = *type.fn_return_type;
                function->name = std::move(name);
                function->is_extern = true;
                function->is_variadic = type.fn_is_variadic;
                function->line = name_line;
                function->column = name_column;
                for (const auto& parameter : type.fn_param_types)
                    function->parameters.push_back(Parameter{ parameter, "" });
                if (!expect(TokenType::SEMICOLON)) {
                    recover_top_level();
                    continue;
                }
                program->functions.push_back(std::move(function));
                continue;
            }
            if (!parenthesized && check(TokenType::LPAREN)) {
                if (type.is_function_type || (!type.array_extents.empty() && !type.array_pointer_depth)) {
                    add_error("function cannot return an array type", name_line, name_column);
                    recover_top_level();
                    continue;
                }
                advance();
                bool is_variadic = false;
                auto parameters = parse_parameter_list(is_variadic);
                if (!expect(TokenType::RPAREN)) {
                    recover_top_level();
                    continue;
                }
                auto function = std::make_unique<Function>();
                function->source_order = iteration_start;
                function->return_type = type;
                function->is_static = is_static;
                function->name = std::move(name);
                function->parameters = std::move(parameters);
                function->is_variadic = is_variadic;
                function->line = name_line;
                function->column = name_column;
                if (match(TokenType::SEMICOLON)) {
                    function->is_extern = true; // declaration, resolved locally or by the linker
                }
                else {
                    function->is_extern = false;
                    ConstantScope parameter_scope(*this);
                    for (const auto& parameter : function->parameters) {
                        if (!parameter.name.empty()) {
                            _constant_shadow_scopes.back().insert(parameter.name);
                            _constant_object_scopes.back()[parameter.name] = parameter.type;
                        }
                    }
                    function->body = parse_block_statement();
                    if (!function->body) {
                        recover_top_level();
                        continue;
                    }
                }
                program->functions.push_back(std::move(function));
            }
            else {
                bool valid = true;
                while (true) {
                    if (type.is_function_type) {
                        add_error("array element type cannot be a function", name_line, name_column);
                        valid = false;
                        break;
                    }
                    if (!parenthesized && check(TokenType::LBRACKET) && is_incomplete_array(type)) {
                        add_error("array element type cannot be incomplete", name_line, name_column);
                        valid = false;
                        break;
                    }
                    if (!parenthesized && match(TokenType::LBRACKET)) {
                        if (check(TokenType::RBRACKET)) {
                            inferred_array = true;
                        }
                        else {
                            if (!parse_fixed_array_bound(array_size)) {
                                valid = false;
                                break;
                            }
                        }
                        if (!expect(TokenType::RBRACKET)) {
                            valid = false;
                            break;
                        }
                        if (!parse_array_extents(type)) {
                            valid = false;
                            break;
                        }
                    }
                    if (!array_size && !inferred_array && !type.array_extents.empty() && !type.array_pointer_depth) {
                        array_size = type.array_extents.front();
                        inferred_array = array_size == 0;
                        remove_outer_array(type);
                    }
                    Type object = type;
                    if (array_size || inferred_array) prepend_array(object, array_size);
                    // An omitted bound does not discard a previously known one.
                    const auto previous_object = _constant_global_objects.find(name);
                    if (is_incomplete_array(object) && previous_object != _constant_global_objects.end() &&
                        !is_incomplete_array(previous_object->second) &&
                        !previous_object->second.array_extents.empty() &&
                        !previous_object->second.array_pointer_depth) {
                        object.array_extents.front() = previous_object->second.array_extents.front();
                    }
                    const uint32_t prior_bound = inferred_array && !object.array_extents.empty()
                        ? object.array_extents.front() : 0;
                    _constant_global_objects[name] = object;
                    const size_t declaration_order = _token_index;
                    ExprPtr initializer;
                    if (match(TokenType::ASSIGN)) {
                        initializer = parse_initializer();
                        if (!initializer) {
                            valid = false;
                            break;
                        }
                    }
                    const bool incomplete_declaration = inferred_array && !initializer;
                    if (inferred_array && initializer) {
                        array_size = prior_bound ? prior_bound : infer_array_bound(*initializer, type);
                        if (!array_size) {
                            add_error("array requires an inferable bound", name_line, name_column);
                            valid = false;
                            break;
                        }
                        _constant_global_objects[name].array_extents.front() = array_size;
                    }
                    if (is_static && incomplete_declaration && !prior_bound) {
                        add_error("static tentative array must have a complete type", name_line, name_column);
                    }
                    auto global = std::make_unique<GlobalVar>();
                    global->type = type;
                    global->name = std::move(name);
                    global->array_size = array_size;
                    global->is_incomplete_array = incomplete_declaration;
                    global->source_order = declaration_order;
                    global->initializer = std::move(initializer);
                    global->is_extern = is_extern && !global->initializer;
                    global->is_static = is_static;
                    global->has_extern_specifier = is_extern;
                    global->line = name_line;
                    global->column = name_column;
                    program->globals.push_back(std::move(global));
                    if (!match(TokenType::COMMA)) {
                        break;
                    }
                    type = base_type;
                    parse_pointer_declarator(type);
                    name_line = _current_token.line;
                    name_column = _current_token.column;
                    name.clear();
                    array_size = 0;
                    inferred_array = false;
                    parenthesized = is_parenthesized_pointer_declarator();
                    if (parenthesized) {
                        if (!parse_parenthesized_pointer_declarator(type, name, array_size, inferred_array, false)) {
                            valid = false;
                            break;
                        }
                    } else {
                        if (!check(TokenType::IDENTIFIER)) {
                            add_error("expected identifier", _current_token.line, _current_token.column);
                            valid = false;
                            break;
                        }
                        name = _current_token.value;
                        advance();
                    }
                }
                if (!valid || !expect(TokenType::SEMICOLON)) {
                    recover_top_level();
                }
            }
        }

        // Unify a function's compatible prototypes and definition into a
        // single symbol. Object references use this canonical source index.
        const auto same_type = [&](const auto& self, const Type& a, const Type& b) -> bool {
            if (a.kind != b.kind || a.pointer_depth != b.pointer_depth || a.struct_name != b.struct_name ||
                a.is_unsigned != b.is_unsigned || a.is_pointee_const != b.is_pointee_const ||
                a.is_pointee_volatile != b.is_pointee_volatile ||
                !same_deeper_const(a, b) || !same_deeper_volatile(a, b) || !compatible_array_extents(a, b)) {
                return false;
            }
            if (a.kind != TypeKind::FUNCTION_POINTER) {
                return true;
            }
            if (!a.fn_return_type || !b.fn_return_type || !self(self, *a.fn_return_type, *b.fn_return_type) ||
                a.fn_is_variadic != b.fn_is_variadic || a.fn_param_types.size() != b.fn_param_types.size()) {
                return false;
            }
            for (size_t i = 0; i < a.fn_param_types.size(); ++i) {
                if (!self(self, a.fn_param_types[i], b.fn_param_types[i])) {
                    return false;
                }
            }
            return true;
        };
        // Preserve all known bounds in the canonical composite type, including
        // nested callbacks. Copy shared return nodes before updating them.
        const auto merge_type = [&](const auto& self, Type& target, const Type& source) -> void {
            for (size_t i = 0; i < target.array_extents.size(); ++i) {
                if (!target.array_extents[i]) target.array_extents[i] = source.array_extents[i];
            }
            if (target.kind == TypeKind::FUNCTION_POINTER) {
                if (target.fn_return_type && source.fn_return_type) {
                    target.fn_return_type = std::make_shared<Type>(*target.fn_return_type);
                    self(self, *target.fn_return_type, *source.fn_return_type);
                }
                for (size_t i = 0; i < target.fn_param_types.size(); ++i)
                    self(self, target.fn_param_types[i], source.fn_param_types[i]);
            }
        };
        const auto merge_function = [&](Function& target, const Function& source) {
            merge_type(merge_type, target.return_type, source.return_type);
            for (size_t i = 0; i < target.parameters.size(); ++i)
                merge_type(merge_type, target.parameters[i].type, source.parameters[i].type);
        };
        // Compatibility with an incomplete bound is not transitive: [2] is
        // compatible with [], and [] with [3], but [2] conflicts with [3].
        // Retain every declaration even when the canonical node is replaced.
        struct FunctionTypes {
            Type result;
            std::vector<Type> parameters;
            bool variadic;
        };
        std::unordered_map<std::string, std::vector<FunctionTypes>> declarations;
        std::vector<std::unique_ptr<Function>> canonical;
        std::unordered_map<std::string, size_t> indices;
        for (auto& function : program->functions) {
            FunctionTypes current{function->return_type, {}, function->is_variadic};
            for (const auto& parameter : function->parameters) current.parameters.push_back(parameter.type);
            bool all_compatible = true;
            auto& previous = declarations[function->name];
            for (const auto& declaration : previous) {
                bool matches = same_type(same_type, declaration.result, current.result) &&
                    declaration.parameters.size() == current.parameters.size() &&
                    declaration.variadic == current.variadic;
                if (matches) {
                    for (size_t i = 0; i < current.parameters.size(); ++i) {
                        if (!same_type(same_type, declaration.parameters[i], current.parameters[i])) matches = false;
                    }
                }
                if (!matches) all_compatible = false;
            }
            previous.push_back(std::move(current));
            const auto found = indices.find(function->name);
            if (found == indices.end()) {
                indices.emplace(function->name, canonical.size());
                canonical.push_back(std::move(function));
                continue;
            }
            auto& first = canonical[found->second];
            bool compatible = all_compatible && same_type(same_type, first->return_type, function->return_type) &&
                              first->parameters.size() == function->parameters.size() &&
                              first->is_variadic == function->is_variadic;
            if (compatible) {
                for (size_t i = 0; i < first->parameters.size(); ++i) {
                    if (!same_type(same_type, first->parameters[i].type, function->parameters[i].type)) {
                        compatible = false;
                    }
                }
            }
            // A later declaration without static inherits previous internal
            // linkage; a first external declaration cannot become static.
            if (!first->is_static && function->is_static) {
                compatible = false;
            }
            if (first->is_static) {
                function->is_static = true;
            }
            if (!compatible) {
                add_error(
                    "incompatible function declarations for '" + function->name + "'",
                    function->line,
                    function->column
                );
            }
            else if (!first->is_extern && !function->is_extern) {
                add_error(
                    "duplicate function definition '" + function->name + "'", function->line, function->column
                );
            }
            else if (first->is_extern && !function->is_extern) {
                merge_function(*function, *first);
                first = std::move(function);
            }
            else {
                merge_function(*first, *function);
            }
        }
        program->functions = std::move(canonical);

        // Merge file-scope declarations without losing their visible types at
        // earlier points in the translation unit. Tentative definitions share
        // one object; a single initializer is the actual definition.
        std::vector<std::unique_ptr<GlobalVar>> globals;
        std::unordered_map<std::string, size_t> global_indices;
        for (auto& global : program->globals) {
            const auto found = global_indices.find(global->name);
            if (found == global_indices.end()) {
                global->declarations.push_back({global->type, global->array_size,
                                                global->is_incomplete_array, global->source_order});
                global_indices.emplace(global->name, globals.size());
                globals.push_back(std::move(global));
                continue;
            }
            auto& first = globals[found->second];
            const bool first_array = first->array_size || first->is_incomplete_array;
            const bool next_array = global->array_size || global->is_incomplete_array;
            const bool compatible = first_array == next_array &&
                (!first->array_size || !global->array_size || first->array_size == global->array_size) &&
                first->type.is_const == global->type.is_const &&
                first->type.is_volatile == global->type.is_volatile &&
                same_type(same_type, first->type, global->type) &&
                !(!first->is_static && global->is_static) &&
                !(first->is_static && !global->is_static && !global->has_extern_specifier);
            if (!compatible) {
                add_error("incompatible global declarations for '" + global->name + "'",
                          global->line, global->column);
                continue;
            }
            if (first->initializer && global->initializer) {
                add_error("duplicate global definition '" + global->name + "'", global->line, global->column);
                continue;
            }
            merge_type(merge_type, first->type, global->type);
            if (!first->array_size && global->array_size) first->array_size = global->array_size;
            first->is_incomplete_array = first_array && !first->array_size;
            if (!global->is_extern) first->is_extern = false;
            if (global->initializer) {
                first->initializer = std::move(global->initializer);
                first->line = global->line;
                first->column = global->column;
                first->source_order = global->source_order;
            }
            first->declarations.push_back({first->type, first->array_size,
                                           first->is_incomplete_array, global->source_order});
        }
        for (auto& global : globals) {
            if (indices.find(global->name) != indices.end()) {
                add_error("global object conflicts with function '" + global->name + "'",
                          global->line, global->column);
            }
            if (global->is_incomplete_array && !global->is_extern) {
                if (global->is_static) {
                    add_error("static tentative array must have a complete type", global->line, global->column);
                } else {
                    global->array_size = 1;
                    global->is_incomplete_array = false;
                }
            }
        }
        program->globals = std::move(globals);
        return program;
    }

    bool Parser::is_type_specifier_token(TokenType type) const {
        return type == TokenType::INT || type == TokenType::CHAR || type == TokenType::VOID ||
               type == TokenType::BOOL || type == TokenType::FLOAT || type == TokenType::DOUBLE ||
               type == TokenType::SHORT || type == TokenType::LONG || type == TokenType::UNSIGNED ||
               type == TokenType::SIGNED;
    }

    bool Parser::is_type_qualifier_token(TokenType type) const {
        return type == TokenType::CONST || type == TokenType::VOLATILE;
    }

    bool Parser::is_storage_class_token(TokenType type) const {
        return type == TokenType::STATIC;
    }

    bool Parser::is_named_type_name(const std::string& name) const {
        for (size_t i = _constant_shadow_scopes.size(); i > 0; --i) {
            if (_constant_shadow_scopes[i - 1].count(name)) return false;
            if (_local_type_scopes[i - 1].count(name)) return true;
        }
        return _struct_names.count(name) > 0 || _enum_names.count(name) > 0 || _union_names.count(name) > 0 ||
               _type_aliases.count(name) > 0;
    }

    bool Parser::is_type_start_token(TokenType type, const std::string& value) const {
        if (is_type_specifier_token(type) || is_type_qualifier_token(type)) {
            return true;
        }

        if (type == TokenType::STRUCT || type == TokenType::ENUM || type == TokenType::UNION) {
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

            if (check(TokenType::IF) || check(TokenType::WHILE) || check(TokenType::DO) ||
                check(TokenType::FOR) || check(TokenType::RETURN) || check(TokenType::BREAK) ||
                check(TokenType::CONTINUE) || check(TokenType::SWITCH)) {
                return;
            }

            advance();
        }
    }

} // namespace oscc::frontend
