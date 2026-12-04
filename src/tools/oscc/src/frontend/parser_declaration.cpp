#include <oscc/frontend/parser.h>
#include <oscc/frontend/integer_literal.h>
#include <oscc/frontend/integer_constant.h>
#include <oscc/frontend/initializer_shape.h>
#include <oscc/target_model/aggregate_resolver.h>
#include <algorithm>
#include <charconv>
#include <system_error>
#include <limits>
#include <functional>

namespace oscc::frontend {

    std::unique_ptr<Function> Parser::parse_function(
        Type return_type, std::string name, uint32_t line, uint32_t column
    ) {
        bool is_variadic = false;
        std::vector<Parameter> parameters = parse_parameter_list(is_variadic);

        if (!expect(TokenType::RPAREN)) {
            return nullptr;
        }

        ConstantScope parameter_scope(*this);
        for (const auto& parameter : parameters) {
            if (!parameter.name.empty()) {
                _constant_shadow_scopes.back().insert(parameter.name);
                _constant_object_scopes.back()[parameter.name] = parameter.type;
            }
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
        if (_parameter_list_depth >= 64) {
            add_error("function parameter nesting exceeds 64", _current_token.line, _current_token.column);
            return parameters;
        }
        struct DepthGuard {
            unsigned& depth;
            explicit DepthGuard(unsigned& value) : depth(value) { ++depth; }
            ~DepthGuard() { --depth; }
        } depth_guard(_parameter_list_depth);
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
            std::string name;
            bool complete_declarator = false;
            if (is_parenthesized_pointer_declarator()) {
                uint32_t array_size = 0;
                bool inferred_array = false;
                if (is_recursive_pointer_declarator()) {
                    bool function = false, variadic = false;
                    std::vector<Parameter> function_parameters;
                    if (!parse_recursive_pointer_declarator(type, name, array_size, inferred_array, true,
                                                              function, function_parameters, variadic)) {
                        parameters.clear();
                        return parameters;
                    }
                    if (function) {
                        Type fn_type{ TypeKind::FUNCTION_POINTER, 0, "", false, false, false };
                        fn_type.fn_return_type = std::make_shared<Type>(type);
                        fn_type.fn_is_variadic = variadic;
                        for (const auto& parameter : function_parameters)
                            fn_type.fn_param_types.push_back(parameter.type);
                        type = std::move(fn_type);
                    }
                } else if (!parse_parenthesized_pointer_declarator(type, name, array_size, inferred_array, true)) {
                    parameters.clear();
                    return parameters;
                }
                if (array_size || inferred_array) {
                    add_pointer(type);
                    if (!type.array_extents.empty()) ++type.array_pointer_depth;
                }
                complete_declarator = true;
            }
            else if (check(TokenType::IDENTIFIER)) {
                name = _current_token.value;
                advance();
            }
            // A parameter declared as a function is adjusted to a pointer to
            // function, just as an array parameter is adjusted to a pointer.
            if (!complete_declarator && check(TokenType::LPAREN)) {
                if (type.is_function_type || (!type.array_extents.empty() && !type.array_pointer_depth)) {
                    add_error("function cannot return an array or function type", _current_token.line, _current_token.column);
                    parameters.clear();
                    return parameters;
                }
                Type fn_type{ TypeKind::FUNCTION_POINTER, 0, "", false, false, false };
                fn_type.fn_return_type = std::make_shared<Type>(type);
                if (!try_parse_function_pointer_type(fn_type)) {
                    parameters.clear();
                    return parameters;
                }
                type = std::move(fn_type);
                complete_declarator = true;
            }
            if (!complete_declarator && check(TokenType::LBRACKET) && is_incomplete_array(type)) {
                add_error("array element type cannot be incomplete", _current_token.line, _current_token.column);
                parameters.clear();
                return parameters;
            }
            if (!complete_declarator && check(TokenType::LBRACKET) && type.is_function_type) {
                add_error("array element type cannot be a function", _current_token.line, _current_token.column);
                parameters.clear();
                return parameters;
            }
            if (!complete_declarator && match(TokenType::LBRACKET)) {
                if (!check(TokenType::RBRACKET)) {
                    uint32_t ignored = 0;
                    if (!parse_fixed_array_bound(ignored)) {
                        parameters.clear();
                        return parameters;
                    }
                }
                if (!expect(TokenType::RBRACKET) || !parse_array_extents(type)) {
                    parameters.clear();
                    return parameters;
                }
                add_pointer(type);
                if (!type.array_extents.empty()) {
                    ++type.array_pointer_depth;
                }
                complete_declarator = true;
            }
            if (!complete_declarator && !type.array_extents.empty() && !type.array_pointer_depth) {
                remove_outer_array(type);
                add_pointer(type);
                if (!type.array_extents.empty()) ++type.array_pointer_depth;
            }
            if (type.is_function_type) type.is_function_type = false;
            if (type.kind == TypeKind::VOID && type.pointer_depth == 0) {
                add_error("void must be the sole parameter", _current_token.line, _current_token.column);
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
            return parse_assignment();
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
                    uint32_t index = 0;
                    if (!parse_fixed_array_bound(index, true)) return nullptr;
                    designator.index = index;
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
                nested->is_designator_path = true;
                nested->is_designator_wrapper = true;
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

    bool Parser::parse_compound_array_type(Type& type, bool& inferred) {
        inferred = false;
        if (!check(TokenType::LBRACKET)) {
            inferred = is_incomplete_array(type);
            return true;
        }
        if (is_incomplete_array(type)) {
            add_error("array element type cannot be incomplete", _current_token.line, _current_token.column);
            return false;
        }
        if (type.is_function_type) {
            add_error("array element type cannot be a function", _current_token.line, _current_token.column);
            return false;
        }
        advance();
        uint32_t outer = 0;
        if (check(TokenType::RBRACKET)) inferred = true;
        else if (!parse_fixed_array_bound(outer)) return false;
        if (!expect(TokenType::RBRACKET)) return false;
        if (!parse_array_extents(type)) return false;
        prepend_array(type, outer);
        return true;
    }

    bool Parser::parse_abstract_type_suffix(Type& type, bool& inferred) {
        inferred = false;
        if (is_recursive_pointer_declarator()) {
            std::string name;
            uint32_t size = 0;
            bool function = false, variadic = false;
            std::vector<Parameter> parameters;
            if (!parse_recursive_pointer_declarator(type, name, size, inferred, true,
                                                      function, parameters, variadic)) return false;
            if (!name.empty() || function) {
                add_error("expected an abstract object declarator", _current_token.line, _current_token.column);
                return false;
            }
            if (size || inferred) prepend_array(type, size);
            return true;
        }
        if (!check(TokenType::LPAREN) || _token_index >= _tokens.size() ||
            _tokens[_token_index].type != TokenType::STAR) return parse_compound_array_type(type, inferred);
        advance();
        std::vector<std::pair<bool, bool>> pointer_qualifiers;
        while (match(TokenType::STAR)) {
            bool is_const = false, is_volatile = false;
            while (check(TokenType::CONST) || check(TokenType::VOLATILE)) {
                if (match(TokenType::CONST)) is_const = true;
                else if (match(TokenType::VOLATILE)) is_volatile = true;
            }
            pointer_qualifiers.emplace_back(is_const, is_volatile);
            if (pointer_qualifiers.size() > 64) {
                add_error("abstract pointer nesting exceeds 64", _current_token.line, _current_token.column);
                return false;
            }
        }
        if (!expect(TokenType::RPAREN)) return false;
        if (check(TokenType::LBRACKET)) {
            if (!parse_array_extents(type)) return false;
            for (const auto& qualifiers : pointer_qualifiers) {
                add_pointer(type);
                type.is_const = qualifiers.first;
                type.is_volatile = qualifiers.second;
                ++type.array_pointer_depth;
            }
            return true;
        }
        if (check(TokenType::LPAREN)) {
            if (type.is_function_type || (!type.array_extents.empty() && !type.array_pointer_depth)) {
                add_error("function cannot return an array or function type", _current_token.line, _current_token.column);
                return false;
            }
            Type fn_type{ TypeKind::FUNCTION_POINTER, 0, "", false, pointer_qualifiers[0].first, false };
            fn_type.is_volatile = pointer_qualifiers[0].second;
            fn_type.fn_return_type = std::make_shared<Type>(type);
            if (!try_parse_function_pointer_type(fn_type)) return false;
            for (size_t i = 1; i < pointer_qualifiers.size(); ++i) {
                add_pointer(fn_type);
                fn_type.is_const = pointer_qualifiers[i].first;
                fn_type.is_volatile = pointer_qualifiers[i].second;
            }
            type = std::move(fn_type);
            return true;
        }
        for (const auto& qualifiers : pointer_qualifiers) {
            if (is_incomplete_array(type)) {
                add_error("pointer to incomplete array typedef is not supported", _current_token.line, _current_token.column);
                return false;
            }
            const bool has_arrays = !type.array_extents.empty();
            if (type.is_function_type) type.is_function_type = false;
            else {
                add_pointer(type);
                if (has_arrays) ++type.array_pointer_depth;
            }
            type.is_const = qualifiers.first;
            type.is_volatile = qualifiers.second;
        }
        return true;
    }

    ExprPtr Parser::parse_compound_literal(Type type, bool inferred, uint32_t line, uint32_t column) {
        if (!check(TokenType::LBRACE)) return nullptr;
        ExprPtr initializer = parse_initializer();
        if (!initializer) return nullptr;
        if (inferred) {
            Type element = type;
            remove_outer_array(element);
            const uint32_t bound = infer_array_bound(*initializer, element);
            if (!bound) {
                add_error("compound literal requires an inferable array bound", line, column);
                return nullptr;
            }
            type.array_extents.front() = bound;
        }
        return std::make_unique<CompoundLiteralExpr>(std::move(type), std::move(initializer), line, column);
    }

    bool Parser::parse_function_pointer_array_suffix(Type& type, uint32_t& size, bool& inferred) {
        if (!match(TokenType::LBRACKET)) return true;
        if (check(TokenType::RBRACKET)) inferred = true;
        else if (!parse_fixed_array_bound(size)) return false;
        return expect(TokenType::RBRACKET) && parse_array_extents(type);
    }

    bool Parser::parse_grouped_pointer_prefix(unsigned& groups, std::vector<std::pair<bool, bool>>& qualifiers) {
        groups = 0;
        do {
            advance();
            if (++groups > 64) {
                add_error("declarator nesting exceeds 64", _current_token.line, _current_token.column);
                return false;
            }
        } while (check(TokenType::LPAREN));
        while (match(TokenType::STAR)) {
            bool is_const = false, is_volatile = false;
            while (check(TokenType::CONST) || check(TokenType::VOLATILE)) {
                if (match(TokenType::CONST)) is_const = true;
                else if (match(TokenType::VOLATILE)) is_volatile = true;
            }
            qualifiers.emplace_back(is_const, is_volatile);
            if (qualifiers.size() > 64) {
                add_error("declarator pointer nesting exceeds 64", _current_token.line, _current_token.column);
                return false;
            }
        }
        if (qualifiers.empty()) {
            add_error("expected pointer declarator", _current_token.line, _current_token.column);
            return false;
        }
        return true;
    }

    bool Parser::is_function_returning_pointer_declarator() const {
        if (!is_parenthesized_pointer_declarator()) return false;
        size_t i = _token_index;
        while (i < _tokens.size() && _tokens[i].type == TokenType::LPAREN) ++i;
        while (i < _tokens.size() && _tokens[i].type == TokenType::STAR) {
            ++i;
            while (i < _tokens.size() && (_tokens[i].type == TokenType::CONST ||
                                         _tokens[i].type == TokenType::VOLATILE)) ++i;
        }
        return i + 1 < _tokens.size() && _tokens[i].type == TokenType::IDENTIFIER &&
            _tokens[i + 1].type == TokenType::LPAREN;
    }

    bool Parser::parse_function_returning_pointer_declarator(
        Type& type, std::string& name, std::vector<Parameter>& parameters, bool& is_variadic
    ) {
        unsigned groups = 0;
        std::vector<std::pair<bool, bool>> qualifiers;
        if (!parse_grouped_pointer_prefix(groups, qualifiers)) return false;
        if (!check(TokenType::IDENTIFIER)) {
            add_error("expected function name", _current_token.line, _current_token.column);
            return false;
        }
        name = _current_token.value;
        advance();
        if (!expect(TokenType::LPAREN)) return false;
        parameters = parse_parameter_list(is_variadic);
        if (!expect(TokenType::RPAREN)) return false;
        for (unsigned i = 0; i < groups; ++i) if (!expect(TokenType::RPAREN)) return false;
        if (check(TokenType::LBRACKET)) {
            if (!parse_array_extents(type)) return false;
            for (const auto& q : qualifiers) {
                add_pointer(type);
                type.is_const = q.first;
                type.is_volatile = q.second;
                ++type.array_pointer_depth;
            }
            return true;
        }
        if (check(TokenType::LPAREN)) {
            if (type.is_function_type || (!type.array_extents.empty() && !type.array_pointer_depth)) {
                add_error("function cannot return an array or function type", _current_token.line, _current_token.column);
                return false;
            }
            Type function{ TypeKind::FUNCTION_POINTER, 0, "", false, qualifiers[0].first, false };
            function.is_volatile = qualifiers[0].second;
            function.fn_return_type = std::make_shared<Type>(type);
            if (!try_parse_function_pointer_type(function)) return false;
            for (size_t i = 1; i < qualifiers.size(); ++i) {
                add_pointer(function);
                function.is_const = qualifiers[i].first;
                function.is_volatile = qualifiers[i].second;
            }
            type = std::move(function);
            return true;
        }
        for (const auto& q : qualifiers) {
            if (is_incomplete_array(type)) {
                add_error("pointer to incomplete array typedef is not supported", _current_token.line, _current_token.column);
                return false;
            }
            const bool has_arrays = !type.array_extents.empty();
            if (type.is_function_type) type.is_function_type = false;
            else {
                add_pointer(type);
                if (has_arrays) ++type.array_pointer_depth;
            }
            type.is_const = q.first;
            type.is_volatile = q.second;
        }
        return true;
    }

    bool Parser::is_parenthesized_pointer_declarator() const {
        if (!check(TokenType::LPAREN)) return false;
        size_t i = _token_index;
        while (i < _tokens.size() && _tokens[i].type == TokenType::LPAREN) ++i;
        return i < _tokens.size() && (_tokens[i].type == TokenType::STAR ||
            (_tokens[i].type == TokenType::IDENTIFIER && !is_type_start_at(i)));
    }

    bool Parser::is_recursive_pointer_declarator() const {
        if (!is_parenthesized_pointer_declarator()) return false;
        if (_token_index < _tokens.size() && _tokens[_token_index].type == TokenType::LPAREN) return true;
        bool seen_pointer = false;
        for (size_t i = _token_index; i < _tokens.size(); ++i) {
            const auto token = _tokens[i].type;
            if (token == TokenType::STAR) seen_pointer = true;
            else if (token == TokenType::LPAREN && seen_pointer) return true;
            else if (token == TokenType::IDENTIFIER) return !seen_pointer;
            else if (token == TokenType::LBRACKET || token == TokenType::RPAREN) return false;
            else if (token != TokenType::LPAREN && token != TokenType::CONST && token != TokenType::VOLATILE)
                return false;
        }
        return false;
    }

    // Parse the declarator into layers ordered from the name outward. Building
    // in reverse preserves C binding and lets array/pointer layers alternate.
    bool Parser::parse_recursive_pointer_declarator(
        Type& type, std::string& name, uint32_t& size, bool& inferred, bool allow_unnamed,
        bool& is_function, std::vector<Parameter>& parameters, bool& is_variadic
    ) {
        struct Layer {
            enum class Kind { Pointer, Array, Function } kind;
            bool is_const = false;
            bool is_volatile = false;
            uint32_t extent = 0;
            std::vector<Parameter> parameters;
            bool is_variadic = false;
        };
        std::vector<Layer> layers;
        unsigned pointers = 0;
        std::function<bool(unsigned)> parse = [&](unsigned depth) {
            if (depth > 64) {
                add_error("declarator nesting exceeds 64", _current_token.line, _current_token.column);
                return false;
            }
            std::vector<Layer> prefixes;
            while (match(TokenType::STAR)) {
                if (++pointers > 64) {
                    add_error("declarator pointer nesting exceeds 64", _current_token.line, _current_token.column);
                    return false;
                }
                Layer layer{ Layer::Kind::Pointer };
                while (check(TokenType::CONST) || check(TokenType::VOLATILE)) {
                    if (match(TokenType::CONST)) layer.is_const = true;
                    else if (match(TokenType::VOLATILE)) layer.is_volatile = true;
                }
                prefixes.push_back(std::move(layer));
            }
            if (check(TokenType::IDENTIFIER)) {
                if (!name.empty()) {
                    add_error("multiple names in declarator", _current_token.line, _current_token.column);
                    return false;
                }
                name = _current_token.value;
                advance();
            } else if (match(TokenType::LPAREN)) {
                if (!parse(depth + 1) || !expect(TokenType::RPAREN)) return false;
            } else if (!allow_unnamed) {
                add_error("expected name in pointer declarator", _current_token.line, _current_token.column);
                return false;
            }
            while (check(TokenType::LBRACKET) || check(TokenType::LPAREN)) {
                if (match(TokenType::LBRACKET)) {
                    Layer layer{ Layer::Kind::Array };
                    if (!check(TokenType::RBRACKET) && !parse_fixed_array_bound(layer.extent)) return false;
                    if (!expect(TokenType::RBRACKET)) return false;
                    layers.push_back(std::move(layer));
                } else {
                    advance();
                    Layer layer{ Layer::Kind::Function };
                    layer.parameters = parse_parameter_list(layer.is_variadic);
                    if (!expect(TokenType::RPAREN)) return false;
                    layers.push_back(std::move(layer));
                }
                if (layers.size() > 256) {
                    add_error("declarator contains too many layers", _current_token.line, _current_token.column);
                    return false;
                }
            }
            for (auto it = prefixes.rbegin(); it != prefixes.rend(); ++it)
                layers.push_back(std::move(*it));
            return true;
        };
        if (!parse(0) || (!allow_unnamed && name.empty())) return false;
        is_function = !layers.empty() && layers.front().kind == Layer::Kind::Function;
        is_variadic = false;
        size_t first = 0;
        if (is_function) {
            parameters = layers.front().parameters;
            is_variadic = layers.front().is_variadic;
            first = 1;
        }
        for (size_t i = layers.size(); i > first;) {
            Layer& layer = layers[--i];
            if (layer.kind == Layer::Kind::Array) {
                if (is_incomplete_array(type)) {
                    add_error("array element type cannot be incomplete", _current_token.line, _current_token.column);
                    return false;
                }
                if (type.is_function_type) {
                    add_error("array element type cannot be a function", _current_token.line, _current_token.column);
                    return false;
                }
                if (!layer.extent && i != first) {
                    add_error("incomplete inner array in declarator", _current_token.line, _current_token.column);
                    return false;
                }
                if (type.kind == TypeKind::VOID && type.pointer_depth == type.array_pointer_depth) {
                    add_error("array element type cannot be void", _current_token.line, _current_token.column);
                    return false;
                }
                prepend_array(type, layer.extent);
            } else if (layer.kind == Layer::Kind::Pointer) {
                if (is_incomplete_array(type)) {
                    add_error("pointer to incomplete array typedef is not supported", _current_token.line, _current_token.column);
                    return false;
                }
                const bool has_arrays = !type.array_extents.empty();
                if (type.is_function_type) type.is_function_type = false;
                else {
                    add_pointer(type);
                    if (has_arrays) ++type.array_pointer_depth;
                }
                type.is_const = layer.is_const;
                type.is_volatile = layer.is_volatile;
            } else {
                if (type.is_function_type || (!type.array_extents.empty() && !type.array_pointer_depth)) {
                    add_error("function cannot return an array or function type", _current_token.line, _current_token.column);
                    return false;
                }
                if (i == first || layers[i - 1].kind != Layer::Kind::Pointer) {
                    add_error("function type requires a pointer in this declarator", _current_token.line, _current_token.column);
                    return false;
                }
                const Layer& pointer = layers[--i];
                Type function{ TypeKind::FUNCTION_POINTER, 0, "", false, pointer.is_const, false };
                function.is_volatile = pointer.is_volatile;
                function.fn_return_type = std::make_shared<Type>(type);
                function.fn_is_variadic = layer.is_variadic;
                for (const auto& parameter : layer.parameters) function.fn_param_types.push_back(parameter.type);
                type = std::move(function);
            }
        }
        if (is_function && (type.is_function_type || (!type.array_extents.empty() && !type.array_pointer_depth))) {
            add_error("function cannot return an array type", _current_token.line, _current_token.column);
            return false;
        }
        size = 0;
        inferred = false;
        if (!is_function && !type.array_extents.empty() && !type.array_pointer_depth) {
            size = type.array_extents.front();
            inferred = size == 0;
            remove_outer_array(type);
        }
        return true;
    }

    bool Parser::parse_parenthesized_pointer_declarator(
        Type& type, std::string& name, uint32_t& size, bool& inferred, bool allow_unnamed
    ) {
        if (is_recursive_pointer_declarator()) {
            bool function = false, variadic = false;
            std::vector<Parameter> parameters;
            if (!parse_recursive_pointer_declarator(type, name, size, inferred, allow_unnamed,
                                                      function, parameters, variadic)) return false;
            if (function) {
                add_error("function declarator not allowed here", _current_token.line, _current_token.column);
                return false;
            }
            return true;
        }
        unsigned groups = 0;
        std::vector<std::pair<bool, bool>> qualifiers;
        if (!parse_grouped_pointer_prefix(groups, qualifiers)) return false;
        if (check(TokenType::IDENTIFIER)) {
            name = _current_token.value;
            advance();
        } else if (!allow_unnamed) {
            add_error("expected name in pointer declarator", _current_token.line, _current_token.column);
            return false;
        }
        Type shape{ TypeKind::INT, 0 };
        if (!parse_function_pointer_array_suffix(shape, size, inferred)) return false;
        for (unsigned i = 0; i < groups; ++i) if (!expect(TokenType::RPAREN)) return false;
        if (check(TokenType::LBRACKET)) {
            if (!parse_array_extents(type)) return false;
            for (const auto& q : qualifiers) {
                add_pointer(type);
                type.is_const = q.first;
                type.is_volatile = q.second;
                ++type.array_pointer_depth;
            }
            for (auto it = shape.array_extents.rbegin(); it != shape.array_extents.rend(); ++it)
                prepend_array(type, *it);
            return true;
        }
        if (check(TokenType::LPAREN)) {
            if (type.is_function_type || (!type.array_extents.empty() && !type.array_pointer_depth)) {
                add_error("function cannot return an array or function type", _current_token.line, _current_token.column);
                return false;
            }
            Type function{ TypeKind::FUNCTION_POINTER, 0, "", false, qualifiers[0].first, false };
            function.is_volatile = qualifiers[0].second;
            function.fn_return_type = std::make_shared<Type>(type);
            function.array_extents = std::move(shape.array_extents);
            if (!try_parse_function_pointer_type(function)) return false;
            for (size_t i = 1; i < qualifiers.size(); ++i) {
                add_pointer(function);
                function.is_const = qualifiers[i].first;
                function.is_volatile = qualifiers[i].second;
            }
            type = std::move(function);
            return true;
        }
        for (const auto& q : qualifiers) {
            if (is_incomplete_array(type)) {
                add_error("pointer to incomplete array typedef is not supported", _current_token.line, _current_token.column);
                return false;
            }
            const bool has_arrays = !type.array_extents.empty();
            if (type.is_function_type) type.is_function_type = false;
            else {
                add_pointer(type);
                if (has_arrays) ++type.array_pointer_depth;
            }
            type.is_const = q.first;
            type.is_volatile = q.second;
        }
        for (auto it = shape.array_extents.rbegin(); it != shape.array_extents.rend(); ++it)
            prepend_array(type, *it);
        return true;
    }

    uint32_t Parser::infer_array_bound(const Expression& initializer, Type element_type) {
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
        if (element_type.kind == TypeKind::CHAR && element_type.pointer_depth == 0 &&
            element_type.array_extents.empty() && list.entries.size() == 1 && list.entries[0].value &&
            list.entries[0].value->kind == ExprKind::STRING_LITERAL && list.entries[0].member.empty() &&
            list.entries[0].index < 0) {
            return infer_array_bound(*list.entries[0].value, element_type);
        }
        // Keep a scalar-position cursor for multidimensional arrays. Explicit
        // nested designators can move it into a row, and positional entries
        // continue from the next scalar (possibly in the next outer element).
        const bool aggregate_element = !element_type.pointer_depth && !element_type.array_pointer_depth &&
            (element_type.kind == TypeKind::STRUCT || element_type.kind == TypeKind::UNION);
        if (aggregate_element && element_type.array_extents.empty() && _active_program) {
            const std::vector<StructField>* definition = nullptr;
            if (element_type.kind == TypeKind::STRUCT) {
                for (const auto& item : _active_program->structs)
                    if (item && item->name == element_type.struct_name) { definition = &item->fields; break; }
            } else {
                for (const auto& item : _active_program->unions)
                    if (item && item->name == element_type.struct_name) { definition = &item->fields; break; }
            }
            // Start with aggregates whose initializable members are scalars.
            // The shape of nested aggregates and member arrays is handled by
            // the conservative fallback below until it can be resolved fully.
            std::vector<const StructField*> fields;
            bool simple = definition != nullptr;
            if (definition) for (const auto& field : *definition) {
                if (field.name.empty()) continue;
                if (field.is_flexible_array || field.array_size ||
                    (!field.type.array_extents.empty() && !field.type.array_pointer_depth) ||
                    (!field.type.pointer_depth &&
                     (field.type.kind == TypeKind::STRUCT || field.type.kind == TypeKind::UNION))) {
                    simple = false;
                    break;
                }
                fields.push_back(&field);
            }
            if (simple && !fields.empty()) {
                const uint64_t per_outer = element_type.kind == TypeKind::UNION ? 1 : fields.size();
                auto names = [&](const std::string& name, int64_t& out) {
                    if (name.find("::") == std::string::npos) {
                        for (size_t i = _constant_shadow_scopes.size(); i > 0; --i)
                            if (_constant_shadow_scopes[i - 1].count(name) || _local_type_scopes[i - 1].count(name))
                                return false;
                    }
                    const auto found = _enum_constants.find(name);
                    if (found == _enum_constants.end()) return false;
                    out = found->second; return true;
                };
                auto objects = [&](const std::string& name, Type& out) {
                    for (size_t i = _constant_shadow_scopes.size(); i > 0; --i) {
                        if (_local_type_scopes[i - 1].count(name)) return false;
                        const auto found = _constant_object_scopes[i - 1].find(name);
                        if (found != _constant_object_scopes[i - 1].end()) { out = found->second; return true; }
                        if (_constant_shadow_scopes[i - 1].count(name)) return false;
                    }
                    const auto found = _constant_global_objects.find(name);
                    if (found == _constant_global_objects.end()) return false;
                    out = found->second; return true;
                };
                auto layout = [&](Type type, bool alignment, uint64_t& out) {
                    return constant_type_layout(*_active_program, type, alignment, out);
                };
                uint64_t cursor = 0, high = 0;
                for (const auto& entry : list.entries) {
                    if (!entry.member.empty() || !entry.value) return 0;
                    const bool designated = entry.index >= 0;
                    if (designated) {
                        if (static_cast<uint64_t>(entry.index) > UINT64_MAX / per_outer) return 0;
                        cursor = static_cast<uint64_t>(entry.index) * per_outer;
                    }
                    const Expression* value = entry.value.get();
                    bool member_designated = false;
                    if (value->kind == ExprKind::INITIALIZER_LIST &&
                        static_cast<const InitializerListExpr&>(*value).is_designator_path) {
                        const auto& path = static_cast<const InitializerListExpr&>(*value);
                        if (!designated || path.entries.size() != 1 || !path.entries[0].value ||
                            path.entries[0].index >= 0 || path.entries[0].member.empty()) return 0;
                        size_t member = 0;
                        while (member < fields.size() && fields[member]->name != path.entries[0].member) ++member;
                        if (member == fields.size()) return 0;
                        if (element_type.kind == TypeKind::STRUCT) {
                            if (cursor > UINT64_MAX - member) return 0;
                            cursor += member;
                        }
                        value = path.entries[0].value.get();
                        if (value->kind == ExprKind::INITIALIZER_LIST &&
                            static_cast<const InitializerListExpr&>(*value).is_designator_path) return 0;
                        member_designated = true;
                    }
                    uint64_t advance = 1;
                    if (!member_designated && value->kind == ExprKind::INITIALIZER_LIST) {
                        if (designated || cursor % per_outer == 0) advance = per_outer;
                    } else if (!member_designated && value->kind != ExprKind::STRING_LITERAL) {
                        Type expression_type{};
                        bool known = constant_unevaluated_type(*value, names, objects, layout, expression_type);
                        if (!known && value->kind == ExprKind::COMPOUND_LITERAL) {
                            expression_type = static_cast<const CompoundLiteralExpr&>(*value).object_type;
                            known = true;
                        }
                        if (!known && value->kind == ExprKind::CALL) {
                            const auto& call = static_cast<const CallExpr&>(*value);
                            if (!call.callee_expr && !call.callee.empty()) {
                                Type object{};
                                if (objects(call.callee, object)) {
                                    if (object.kind == TypeKind::FUNCTION_POINTER && object.fn_return_type) {
                                        expression_type = *object.fn_return_type;
                                        known = true;
                                    }
                                } else {
                                    for (const auto& function : _active_program->functions) {
                                        if (function && function->name == call.callee) {
                                            expression_type = function->return_type;
                                            known = true;
                                            break;
                                        }
                                    }
                                }
                            }
                        }
                        if (!known) return 0;
                        if (!expression_type.pointer_depth && expression_type.array_extents.empty() &&
                            (expression_type.kind == TypeKind::STRUCT || expression_type.kind == TypeKind::UNION)) {
                            if (expression_type.kind != element_type.kind ||
                                expression_type.struct_name != element_type.struct_name || cursor % per_outer) return 0;
                            advance = per_outer;
                        }
                    }
                    if (cursor > UINT64_MAX - advance) return 0;
                    cursor += advance;
                    high = std::max(high, (cursor - 1) / per_outer + 1);
                    if (high > UINT32_MAX) return 0;
                }
                return static_cast<uint32_t>(high);
            }
        }
        if (aggregate_element && _active_program) {
            auto shape = detail::make_initializer_shape(*_active_program, element_type);
            if (shape) {
                auto names = [&](const std::string& name, int64_t& out) {
                    if (name.find("::") == std::string::npos) {
                        for (size_t i = _constant_shadow_scopes.size(); i > 0; --i)
                            if (_constant_shadow_scopes[i - 1].count(name) || _local_type_scopes[i - 1].count(name))
                                return false;
                    }
                    const auto found = _enum_constants.find(name);
                    if (found == _enum_constants.end()) return false;
                    out = found->second; return true;
                };
                auto objects = [&](const std::string& name, Type& out) {
                    for (size_t i = _constant_shadow_scopes.size(); i > 0; --i) {
                        if (_local_type_scopes[i - 1].count(name)) return false;
                        const auto found = _constant_object_scopes[i - 1].find(name);
                        if (found != _constant_object_scopes[i - 1].end()) { out = found->second; return true; }
                        if (_constant_shadow_scopes[i - 1].count(name)) return false;
                    }
                    const auto found = _constant_global_objects.find(name);
                    if (found == _constant_global_objects.end()) return false;
                    out = found->second; return true;
                };
                auto layout = [&](Type type, bool alignment, uint64_t& out) {
                    return constant_type_layout(*_active_program, type, alignment, out);
                };
                auto expression_type = [&](const Expression& value, Type& out) {
                    if (constant_unevaluated_type(value, names, objects, layout, out)) return true;
                    if (value.kind == ExprKind::COMPOUND_LITERAL) {
                        out = static_cast<const CompoundLiteralExpr&>(value).object_type;
                        return true;
                    }
                    if (value.kind == ExprKind::CALL) {
                        const auto& call = static_cast<const CallExpr&>(value);
                        if (!call.callee_expr && !call.callee.empty()) {
                            Type object{};
                            if (objects(call.callee, object)) {
                                if (object.kind == TypeKind::FUNCTION_POINTER && object.fn_return_type) {
                                    out = *object.fn_return_type; return true;
                                }
                            } else for (const auto& function : _active_program->functions) {
                                if (function && function->name == call.callee) {
                                    out = function->return_type; return true;
                                }
                            }
                        }
                    }
                    return false;
                };
                return detail::infer_shaped_array_bound(list, *shape, expression_type);
            }
        }
        if (aggregate_element) {
            // Without resolved member types the parser cannot tell how many
            // aggregate elements an elided sequence consumes. Reject it rather
            // than silently infer one element for every scalar expression.
            for (const auto& entry : list.entries) {
                if (!entry.member.empty() || !entry.value || entry.value->kind != ExprKind::INITIALIZER_LIST ||
                    static_cast<const InitializerListExpr&>(*entry.value).is_designator_path) return 0;
            }
        }
        if (!element_type.array_extents.empty() && element_type.array_pointer_depth == 0) {
            if (!aggregate_element) {
                std::vector<uint32_t> dimensions;
                Type nested = element_type;
                while (!nested.array_extents.empty() && !nested.array_pointer_depth) {
                    dimensions.push_back(nested.array_extents.front());
                    remove_outer_array(nested);
                }
                uint64_t per_outer = 1;
                for (uint32_t extent : dimensions) {
                    if (!extent || per_outer > UINT32_MAX / extent) return 0;
                    per_outer *= extent;
                }
                uint64_t cursor = 0, high = 0;
                for (const auto& entry : list.entries) {
                    if (!entry.member.empty() || !entry.value) return 0;
                    const bool designated = entry.index >= 0;
                    uint64_t span = per_outer;
                    size_t dimension = 0;
                    const Expression* value = entry.value.get();
                    if (designated) {
                        if (static_cast<uint64_t>(entry.index) > UINT64_MAX / per_outer) return 0;
                        cursor = static_cast<uint64_t>(entry.index) * per_outer;
                    }
                    while (value->kind == ExprKind::INITIALIZER_LIST &&
                           static_cast<const InitializerListExpr&>(*value).is_designator_path) {
                        if (!designated || dimension >= dimensions.size()) return 0;
                        const auto& path = static_cast<const InitializerListExpr&>(*value);
                        if (path.entries.size() != 1 || !path.entries[0].value ||
                            !path.entries[0].member.empty() || path.entries[0].index < 0) return 0;
                        const uint32_t extent = dimensions[dimension++];
                        const uint64_t index = static_cast<uint64_t>(path.entries[0].index);
                        if (index >= extent) return 0;
                        span /= extent;
                        const uint64_t offset = index * span;
                        if (cursor > UINT64_MAX - offset) return 0;
                        cursor += offset;
                        value = path.entries[0].value.get();
                    }
                    uint64_t advance = 1;
                    if (value->kind == ExprKind::INITIALIZER_LIST) {
                        if (designated) advance = span;
                        else {
                            // The next braced initializer belongs to the largest
                            // subobject starting at the current scalar position.
                            advance = per_outer;
                            for (uint32_t extent : dimensions) {
                                if (cursor % advance == 0) break;
                                advance /= extent;
                            }
                        }
                    } else if (value->kind == ExprKind::STRING_LITERAL &&
                               element_type.kind == TypeKind::CHAR && !element_type.pointer_depth) {
                        // A string initializes one innermost character array,
                        // not necessarily the whole outer array element.
                        if (designated && dimension + 1 != dimensions.size()) return 0;
                        advance = dimensions.back();
                        if (cursor % advance != 0) return 0;
                    }
                    if (cursor > UINT64_MAX - advance) return 0;
                    cursor += advance;
                    high = std::max(high, (cursor - 1) / per_outer + 1);
                    if (high > UINT32_MAX) return 0;
                }
                return static_cast<uint32_t>(high);
            }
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

    bool Parser::parse_fixed_array_bound(uint32_t& size, bool allow_zero) {
        const uint32_t line = _current_token.line, column = _current_token.column;
        ExprPtr expression = parse_ternary();
        int64_t value = 0;
        if (!expression || !evaluate_integer_constant(*expression, value) ||
            (!allow_zero && value == 0) || std::bit_cast<uint64_t>(value) >
                (allow_zero ? uint64_t{UINT32_MAX - 1} : uint64_t{UINT32_MAX})) {
            add_error(allow_zero ? "array designator requires a nonnegative constant index" :
                "array size must be a positive fixed constant", line, column);
            return false;
        }
        size = static_cast<uint32_t>(value);
        return true;
    }

    bool Parser::parse_array_extents(Type& type) {
        if (check(TokenType::LBRACKET) && is_incomplete_array(type)) {
            add_error("array element type cannot be incomplete", _current_token.line, _current_token.column);
            return false;
        }
        if (check(TokenType::LBRACKET) && type.is_function_type) {
            add_error("array element type cannot be a function", _current_token.line, _current_token.column);
            return false;
        }
        if (check(TokenType::LBRACKET) && type.kind == TypeKind::VOID &&
            type.pointer_depth == type.array_pointer_depth) {
            add_error("array element type cannot be void", _current_token.line, _current_token.column);
            return false;
        }
        std::vector<uint32_t> extents;
        while (match(TokenType::LBRACKET)) {
            uint32_t size = 0;
            if (!parse_fixed_array_bound(size) || !expect(TokenType::RBRACKET)) return false;
            extents.push_back(size);
        }
        for (auto it = extents.rbegin(); it != extents.rend(); ++it) prepend_array(type, *it);
        return true;
    }

    bool Parser::parse_field_array_bound(uint32_t& size) {
        size = 0;
        if (!match(TokenType::LBRACKET)) return true;
        return parse_fixed_array_bound(size) && expect(TokenType::RBRACKET);
    }

    bool Parser::parse_static_assert() {
        const uint32_t line = _current_token.line, column = _current_token.column;
        advance();
        if (!expect(TokenType::LPAREN)) return false;
        ExprPtr expression = parse_assignment();
        if (!expression) return false;
        std::string message;
        if (match(TokenType::COMMA)) {
            if (!check(TokenType::STRING_LITERAL)) {
                add_error("static_assert message must be a string literal", _current_token.line, _current_token.column);
                return false;
            }
            while (check(TokenType::STRING_LITERAL)) {
                message += _current_token.value;
                advance();
            }
        }
        if (!expect(TokenType::RPAREN) || !expect(TokenType::SEMICOLON)) return false;
        int64_t value = 0;
        if (!evaluate_integer_constant(*expression, value)) {
            add_error("static_assert requires an integer constant expression", line, column);
            return true;
        }
        if (!value) {
            add_error(message.empty() ? "static assertion failed" : "static assertion failed: " + message, line, column);
            return true;
        }
        return true;
    }

    bool Parser::evaluate_integer_constant(const Expression& expression, int64_t& value) const {
        IntegerConstant result;
        auto names = [&](const std::string& name, int64_t& out) {
            if (name.find("::") == std::string::npos) {
                for (size_t i = _constant_shadow_scopes.size(); i > 0; --i) {
                    if (_constant_shadow_scopes[i - 1].count(name) || _local_type_scopes[i - 1].count(name))
                        return false;
                }
            }
            const auto found = _enum_constants.find(name);
            if (found == _enum_constants.end()) return false;
            out = found->second;
            return true;
        };
        auto layout = [&](Type type, bool alignment, uint64_t& out) {
            return _active_program && constant_type_layout(*_active_program, type, alignment, out);
        };
        auto objects = [&](const std::string& name, Type& out) {
            for (size_t i = _constant_shadow_scopes.size(); i > 0; --i) {
                if (_local_type_scopes[i - 1].count(name)) return false;
                const auto found = _constant_object_scopes[i - 1].find(name);
                if (found != _constant_object_scopes[i - 1].end()) { out = found->second; return true; }
                if (_constant_shadow_scopes[i - 1].count(name)) return false;
            }
            const auto found = _constant_global_objects.find(name);
            if (found == _constant_global_objects.end()) return false;
            out = found->second; return true;
        };
        if (!oscc::frontend::evaluate_integer_constant(expression, names, layout, result, objects, _constant_shadow_scopes.empty())) return false;
        Type wide{ TypeKind::LONG_LONG, 0 };
        value = std::bit_cast<int64_t>(constant_convert(result.bits, result.type, wide));
        return true;
    }

    bool Parser::parse_aggregate_field(const Type& base_type, StructField& field) {
        field.type = base_type;
        parse_pointer_declarator(field.type);
        if (field.type.is_function_type && !is_parenthesized_pointer_declarator()) {
            add_error("aggregate field cannot have function type", _current_token.line, _current_token.column);
            return false;
        }
        if (is_parenthesized_pointer_declarator()) {
            bool inferred = false;
            if (!parse_parenthesized_pointer_declarator(field.type, field.name, field.array_size, inferred, false))
                return false;
            if (field.type.is_function_type) {
                add_error("aggregate field cannot have function type", _current_token.line, _current_token.column);
                return false;
            }
            field.is_flexible_array = inferred;
            return true;
        }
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
        if (check(TokenType::LBRACKET) && is_incomplete_array(field.type)) {
            add_error("array element type cannot be incomplete", _current_token.line, _current_token.column);
            return false;
        }
        if (check(TokenType::LBRACKET) && _token_index < _tokens.size() &&
            _tokens[_token_index].type == TokenType::RBRACKET) {
            advance();
            advance();
            field.is_flexible_array = true;
            return parse_array_extents(field.type);
        }
        if (!parse_field_array_bound(field.array_size) || !parse_array_extents(field.type)) return false;
        if (!field.array_size && !field.type.array_extents.empty() && !field.type.array_pointer_depth) {
            field.array_size = field.type.array_extents.front();
            field.is_flexible_array = field.array_size == 0;
            remove_outer_array(field.type);
        }
        return true;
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
            if (check(TokenType::STATIC_ASSERT)) {
                if (!parse_static_assert()) return nullptr;
                continue;
            }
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
                ExprPtr expression = parse_ternary();
                if (!expression || !evaluate_integer_constant(*expression, value)) {
                    add_error("enum value requires an integer constant expression", _current_token.line, _current_token.column);
                    return nullptr;
                }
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
            if (check(TokenType::STATIC_ASSERT)) {
                if (!parse_static_assert()) return nullptr;
                continue;
            }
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

        const Type base_type = parse_type(false);
        while (true) {
            Type type = base_type;
            parse_pointer_declarator(type);
            std::string alias;
            uint32_t array_size = 0;
            bool inferred = false;
            bool function_alias = false, variadic = false;
            std::vector<Parameter> function_parameters;
            if (is_recursive_pointer_declarator()) {
                if (!parse_recursive_pointer_declarator(type, alias, array_size, inferred, false,
                                                          function_alias, function_parameters, variadic)) return false;
            } else if (is_parenthesized_pointer_declarator()) {
                if (!parse_parenthesized_pointer_declarator(type, alias, array_size, inferred, false)) return false;
            } else {
                if (!check(TokenType::IDENTIFIER)) {
                    add_error("expected alias name", _current_token.line, _current_token.column);
                    return false;
                }
                alias = _current_token.value;
                advance();
                if (check(TokenType::LPAREN)) {
                    if (type.is_function_type || (!type.array_extents.empty() && !type.array_pointer_depth)) {
                        add_error("function cannot return an array or function type", _current_token.line, _current_token.column);
                        return false;
                    }
                    advance();
                    function_parameters = parse_parameter_list(variadic);
                    if (!expect(TokenType::RPAREN)) return false;
                    function_alias = true;
                } else {
                    if (check(TokenType::LBRACKET) && is_incomplete_array(type)) {
                        add_error("array element type cannot be incomplete", _current_token.line, _current_token.column);
                        return false;
                    }
                    if (!parse_function_pointer_array_suffix(type, array_size, inferred)) return false;
                }
            }
            if (function_alias) {
                Type function{ TypeKind::FUNCTION_POINTER, 0, "", false, false, false };
                function.is_function_type = true;
                function.fn_return_type = std::make_shared<Type>(type);
                function.fn_is_variadic = variadic;
                for (const auto& parameter : function_parameters) function.fn_param_types.push_back(parameter.type);
                type = std::move(function);
            }
            if ((array_size || inferred) && type.is_function_type) {
                add_error("array element type cannot be a function", _current_token.line, _current_token.column);
                return false;
            }
            if ((array_size || inferred) && type.kind == TypeKind::VOID && !type.pointer_depth) {
                add_error("array element type cannot be void", _current_token.line, _current_token.column);
                return false;
            }
            if (array_size || inferred) prepend_array(type, array_size);
            if (!_local_type_scopes.empty()) {
                if (_constant_shadow_scopes.back().count(alias))
                    add_error("typedef conflicts with variable in this scope", _current_token.line, _current_token.column);
                _local_type_scopes.back().insert(alias);
                _type_aliases.insert_or_assign(std::move(alias), std::move(type));
            } else {
                _type_aliases.emplace(std::move(alias), std::move(type));
            }
            if (!match(TokenType::COMMA)) break;
        }
        return expect(TokenType::SEMICOLON);
    }

} // namespace oscc::frontend