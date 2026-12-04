#pragma once

#include <oscc/frontend/ast.h>
#include <oscc/frontend/error.h>

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace oscc::semantic {

    // Performs semantic validation for the parsed program
    class SemanticAnalyzer {
    public:
        // Some backends have different static-storage restrictions. Production
        // uses bounded addressable slots for global/static objects.
        explicit SemanticAnalyzer(bool allow_extended_aggregates = true)
            : _allow_extended_aggregates(allow_extended_aggregates) {}

        // Analyzes the program and collects semantic errors
        bool analyze(const oscc::frontend::Program& program, const std::string& file);

        // Returns all collected semantic errors
        const std::vector<oscc::frontend::CompileError>& get_errors() const;

    private:
        // ==================== SYMBOLS ====================

        // Stores function signature information
        struct FunctionSymbol {
            oscc::frontend::Type return_type;
            std::vector<oscc::frontend::Type> parameter_types;
            bool is_variadic = false;
        };

        // Stores variable type information
        struct VariableSymbol {
            oscc::frontend::Type type;
            bool is_array;
            uint32_t array_size;
            bool static_storage = false;
            bool is_enum_constant = false;
        };

        // Stores struct layout information
        struct StructSymbol {
            std::string name;
            std::vector<oscc::frontend::StructField> fields;
            uint32_t total_size;
            std::vector<uint32_t> offsets;
            std::vector<uint32_t> bit_offsets;
        };

        // Stores enum type information
        struct EnumSymbol {
            std::string name;
            bool is_class;
            std::unordered_map<std::string, int64_t> values;
        };

        // Stores union layout information
        struct UnionSymbol {
            std::string name;
            std::vector<oscc::frontend::StructField> fields;
            uint32_t total_size;
            std::vector<uint32_t> offsets;
            std::vector<uint32_t> bit_offsets;
        };

        // ==================== COLLECTION ====================

        // Registers all functions before full analysis
        bool collect_functions(const oscc::frontend::Program& program);

        // Registers all struct definitions
        void collect_structs(const oscc::frontend::Program& program);

        // Registers all enum definitions
        void collect_enums(const oscc::frontend::Program& program);

        // Registers all union definitions
        void collect_unions(const oscc::frontend::Program& program);

        // ==================== LOOKUP ====================

        // Declares a variable in the current scope
        bool declare_variable(
            const std::string& name,
            oscc::frontend::Type type,
            bool is_array = false,
            uint32_t array_size = 0,
            bool static_storage = false
        );

        // Looks up a variable symbol with full info
        bool lookup_variable_symbol(const std::string& name, VariableSymbol& out_symbol) const;

        // Looks up a variable type (arrays become pointers)
        bool lookup_variable(const std::string& name, oscc::frontend::Type& out_type) const;

        // Looks up a function signature by name
        bool lookup_function(const std::string& name, FunctionSymbol& out_symbol) const;

        // Looks up a struct definition by name
        bool lookup_struct(const std::string& name, StructSymbol& out_symbol) const;

        // Looks up an enum definition by name
        bool lookup_enum(const std::string& name, EnumSymbol& out_symbol) const;

        // Looks up a union definition by name
        bool lookup_union(const std::string& name, UnionSymbol& out_symbol) const;

        // ==================== ANALYSIS ====================

        // Clears previous analysis state
        void reset();

        // Reports a semantic error
        void report_error(const std::string& message, uint32_t line, uint32_t column);

        // Analyzes a single function body
        void analyze_function(const oscc::frontend::Function& function);

        // Analyzes a block statement with its own scope
        void analyze_block(const oscc::frontend::BlockStmt& block);

        // Analyzes a statement node
        void analyze_statement(const oscc::frontend::Statement& statement);

        void normalize_initializer_braces(oscc::frontend::InitializerListExpr& list,
            oscc::frontend::Type type, uint32_t count);

        void analyze_initializer(const oscc::frontend::Expression& initializer,
            oscc::frontend::Type type, uint32_t count, uint32_t base_offset = 0);

        // Analyzes an expression and returns its type
        oscc::frontend::Type analyze_expression(const oscc::frontend::Expression& expression);

        // Internal implementation of expression analysis
        oscc::frontend::Type analyze_expression_impl(const oscc::frontend::Expression& expression);

        // ==================== SCOPE ====================

        // Pushes a new variable scope
        void push_scope();

        // Pops the current variable scope
        void pop_scope();

        // ==================== TYPE HELPERS ====================

        // Computes the storage size of a type in bytes
        uint32_t compute_type_size(oscc::frontend::Type type) const;
        bool has_flexible_array(oscc::frontend::Type type) const;

        // Returns whether two types are the same
        bool is_same_type(oscc::frontend::Type left, oscc::frontend::Type right) const;

        // Whether an expression denotes addressable object storage.
        bool is_object_lvalue(const oscc::frontend::Expression& expression) const;

        // Returns whether a value type is assignable to a target type
        bool is_assignable(oscc::frontend::Type target, oscc::frontend::Type value) const;

        // Returns whether a type can be used as a condition
        bool is_condition_type(oscc::frontend::Type type) const;

        // Returns whether a type is numeric (int, char, short, bool, float, plain enum)
        bool is_numeric_type(oscc::frontend::Type type) const;

        // Returns whether a type is void
        bool is_void_type(oscc::frontend::Type type) const;

        // An aggregate containing a const subobject is not a modifiable lvalue.
        bool contains_const_subobject(oscc::frontend::Type type, size_t depth = 0) const;

        // Returns whether the type is an integer-like scalar
        bool is_integer_like(oscc::frontend::Type type) const;

        // Returns whether the type is an aggregate (struct or union)
        bool is_aggregate_type(oscc::frontend::Type type) const;

        // Returns true if the named enum is an enum class
        bool is_enum_class(const std::string& name) const;

        // ==================== STATE ====================

    private:
        bool _allow_extended_aggregates;
        std::string _current_file;

        std::vector<oscc::frontend::CompileError> _errors;

        oscc::frontend::Type _current_return_type;
        bool _has_current_function;
        const oscc::frontend::Function* _current_function = nullptr;
        std::size_t _global_initializer_order = 0;
        bool _in_static_initializer = false;
        bool _in_unevaluated_operand = false;
        uint32_t _loop_depth;
        uint32_t _switch_depth;
        struct SwitchLabels {
            bool wide = false;
            bool has_default = false;
            std::unordered_set<uint64_t> values;
        };
        std::vector<SwitchLabels> _switch_labels;
        std::unordered_set<std::string> _labels;
        std::vector<const oscc::frontend::GotoStmt*> _gotos;

        std::unordered_map<std::string, FunctionSymbol> _functions;
        std::vector<std::unordered_map<std::string, VariableSymbol>> _scopes;

        std::unordered_map<std::string, VariableSymbol> _globals;
        std::unordered_map<std::string, StructSymbol> _structs;
        std::unordered_map<std::string, EnumSymbol> _enums;
        const oscc::frontend::Program* _program = nullptr;
        std::unordered_map<std::string, UnionSymbol> _unions;
    };

} // namespace oscc::semantic