#pragma once

#include <oscc/frontend/ast.h>
#include <oscc/frontend/token.h>
#include <oscc/frontend/error.h>

#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace oscc::frontend {

    // Parses a token stream into an abstract syntax tree
    class Parser {
    public:
        // Initializes parser state from a token stream
        explicit Parser(std::vector<Token> tokens);

        // Parses the entire source file
        std::unique_ptr<Program> parse_program();

        // Returns whether any parse errors were recorded
        bool has_errors() const;

        // Returns all collected parse errors
        const std::vector<CompileError>& get_errors() const;

    private:
        // ==================== TOKEN ====================

        // Advances to the next token
        void advance();

        // Checks whether the current token matches the given type
        bool check(TokenType type) const;

        // Consumes the current token if it matches the given type
        bool match(TokenType type);

        // Consumes the current token or reports failure
        bool expect(TokenType type);

        // ==================== TYPE PARSING ====================

        // Parses a language type
        Type parse_type(bool include_pointers = true);
        void parse_pointer_declarator(Type& type);

        // Returns whether the token is a type specifier
        bool is_type_specifier_token(TokenType type) const;

        // Returns whether the token is a type qualifier
        bool is_type_qualifier_token(TokenType type) const;

        // Returns whether the token is a storage class specifier
        bool is_storage_class_token(TokenType type) const;

        // Returns whether the given identifier is a known named type
        bool is_named_type_name(const std::string& name) const;

        // Returns whether the given token can start a type
        bool is_type_start_token(TokenType type, const std::string& value) const;

        // Returns whether the current token can start a type
        bool is_current_type_start() const;

        // Returns whether the given token can start a declaration
        bool is_declaration_start_token(TokenType type, const std::string& value) const;

        // Returns whether the current token can start a declaration
        bool is_current_declaration_start() const;

        // Returns whether the token at the given index can start a type
        bool is_type_start_at(size_t index) const;

        // Parses a function pointer type: return_type (*)(param_types)
        // Returns true and fills out_type on success
        bool try_parse_function_pointer_type(Type& out_type);

        // ==================== DECLARATIONS ====================

        // Parses an optional, fixed positive array bound on a field.
        bool parse_field_array_bound(uint32_t& size);
        bool parse_fixed_array_bound(uint32_t& size, bool allow_zero = false);
        bool parse_static_assert();
        bool parse_aggregate_field(const Type& base_type, StructField& field);
        bool evaluate_integer_constant(const Expression& expression, int64_t& value) const;
        bool parse_array_extents(Type& type, bool allow_incomplete_outer = false);
        bool parse_function_pointer_array_suffix(Type& type, uint32_t& size, bool& inferred);
        bool parse_grouped_pointer_prefix(unsigned& groups, std::vector<std::pair<bool, bool>>& qualifiers);
        bool is_function_returning_pointer_declarator() const;
        bool parse_function_returning_pointer_declarator(
            Type& type, std::string& name, std::vector<Parameter>& parameters, bool& is_variadic
        );
        bool is_parenthesized_pointer_declarator() const;
        bool is_recursive_pointer_declarator() const;
        bool parse_recursive_pointer_declarator(
            Type& type, std::string& name, uint32_t& size, bool& inferred, bool allow_unnamed,
            bool& is_function, std::vector<Parameter>& parameters, bool& is_variadic
        );
        bool parse_parenthesized_pointer_declarator(
            Type& type, std::string& name, uint32_t& size, bool& inferred, bool allow_unnamed
        );

        // Parses a struct definition
        std::unique_ptr<StructDef> parse_struct_definition();

        // Parses an enum definition
        std::unique_ptr<EnumDef> parse_enum_definition();

        // Parses a union definition
        std::unique_ptr<UnionDef> parse_union_definition();

        // Parses a typedef declaration
        bool parse_typedef();

        // Parses a function definition from already parsed return type and name
        std::unique_ptr<Function> parse_function(
            Type return_type,
            std::string name,
            uint32_t line,
            uint32_t column
        );

        // Parses a function parameter list
        std::vector<Parameter> parse_parameter_list(bool& is_variadic);

        // ==================== STATEMENTS ====================

        // Parses a statement
        StmtPtr parse_statement();

        // Parses a block statement
        std::unique_ptr<BlockStmt> parse_block_statement();

        // Parses a variable declaration statement
        StmtPtr parse_variable_declaration();

        // Parses an if statement
        StmtPtr parse_if_statement();

        // Parses a while statement
        StmtPtr parse_while_statement();

        // Parses a do-while statement
        StmtPtr parse_do_while_statement();

        // Parses a break statement
        StmtPtr parse_break_statement();

        // Parses a continue statement
        StmtPtr parse_continue_statement();

        // Parses a for statement
        StmtPtr parse_for_statement();

        // Parses a return statement
        StmtPtr parse_return_statement();

        // Parses an expression statement
        StmtPtr parse_expression_statement();

        // Parses a switch statement
        StmtPtr parse_switch_statement();

        // ==================== EXPRESSIONS ====================

        // Parses an expression
        ExprPtr parse_expression();
        ExprPtr parse_initializer();
        bool parse_compound_array_type(Type& type, bool& inferred);
        bool parse_abstract_type_suffix(Type& type, bool& inferred);
        ExprPtr parse_compound_literal(Type type, bool inferred, uint32_t line, uint32_t column);
        uint32_t infer_array_bound(const Expression& initializer, Type element_type);

        // Parses assignment expressions
        ExprPtr parse_assignment();

        // Parses ternary expressions
        ExprPtr parse_ternary();

        // Parses logical OR expressions
        ExprPtr parse_logical_or();

        // Parses logical AND expressions
        ExprPtr parse_logical_and();

        ExprPtr parse_bitwise_or();
        ExprPtr parse_bitwise_xor();
        ExprPtr parse_bitwise_and();
        ExprPtr parse_shift();

        // Parses equality expressions
        ExprPtr parse_equality();

        // Parses relational expressions
        ExprPtr parse_relational();

        // Parses additive expressions
        ExprPtr parse_additive();

        // Parses multiplicative expressions
        ExprPtr parse_multiplicative();

        // Parses unary expressions
        ExprPtr parse_unary();

        // Parses postfix expressions
        ExprPtr parse_postfix();
        ExprPtr parse_postfix_suffix(ExprPtr expression);

        // Parses primary expressions
        ExprPtr parse_primary();

        // ==================== ERROR ====================

        // Records a parse error
        void add_error(const std::string& message, uint32_t line, uint32_t column);

        // Skips tokens until a synchronization point is found
        void synchronize();

        // ==================== STATE ====================

    private:
        std::vector<Token> _tokens;
        size_t _token_index;
        Token _current_token;

        std::vector<CompileError> _errors;

        std::unordered_set<std::string> _struct_names;
        std::unordered_set<std::string> _enum_names;
        std::unordered_set<std::string> _union_names;
        std::unordered_map<std::string, Type> _type_aliases;
        std::unordered_map<std::string, int64_t> _enum_constants;
        const Program* _active_program = nullptr;
        unsigned _parameter_list_depth = 0;
        std::vector<std::unordered_set<std::string>> _constant_shadow_scopes;
        std::vector<std::unordered_set<std::string>> _local_type_scopes;
        std::vector<std::unordered_map<std::string, Type>> _constant_object_scopes;
        std::unordered_map<std::string, Type> _constant_global_objects;
        struct ConstantScope {
            Parser& parser;
            std::unordered_map<std::string, Type> aliases;
            explicit ConstantScope(Parser& p) : parser(p), aliases(p._type_aliases) {
                parser._constant_shadow_scopes.emplace_back();
                parser._local_type_scopes.emplace_back();
                parser._constant_object_scopes.emplace_back();
            }
            ~ConstantScope() {
                parser._constant_shadow_scopes.pop_back();
                parser._local_type_scopes.pop_back();
                parser._constant_object_scopes.pop_back();
                parser._type_aliases = std::move(aliases);
            }
        };
    };

} // namespace oscc::frontend