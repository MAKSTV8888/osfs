#pragma once

#include <oscc/frontend/ast.h>
#include <oscc/vm/bytecode_module.h>

#include <string>
#include <unordered_map>
#include <vector>

namespace oscc::codegen {

    // Generates stack-based bytecode from the abstract syntax tree
    class BytecodeGenerator {
    public:
        // Generates a bytecode module from the parsed program
        oscc::vm::BytecodeModule generate(const oscc::frontend::Program& program);

        // Returns the string table built during code generation
        const std::vector<std::string>& get_string_table() const;

    private:
        // ==================== TYPES ====================

        struct LoopContext {
            int32_t continue_target;
            bool is_switch = false;
            std::vector<size_t> break_jumps;
            std::vector<size_t> continue_jumps;
        };

        // Describes a local variable or local array
        struct LocalVar {
            uint32_t bp_offset;
            oscc::frontend::Type type;
            bool is_array;
            uint32_t array_size;
            int32_t static_index = -1;
        };

        // Describes a global variable
        struct GlobalVarInfo {
            int32_t index;
            oscc::frontend::Type type;
            bool is_array;
            uint32_t array_size;
        };

        // Describes a struct layout
        struct StructLayout {
            std::string name;
            uint32_t total_size;
            uint32_t alignment;
            std::vector<oscc::frontend::StructField> fields;
            std::vector<uint32_t> field_offsets;
        };

        // ==================== GENERATION ====================

        // Generates a single function
        void generate_function(const oscc::frontend::Function& function);

        // Generates bytecode for a statement
        void generate_statement(const oscc::frontend::Statement& statement);

        // Generates bytecode for an expression
        void generate_expression(const oscc::frontend::Expression& expression);

        // Generates bytecode for an expression and converts the result to a target type
        void generate_expression_as(
            const oscc::frontend::Expression& expression,
            oscc::frontend::Type target_type
        );

        // Consumes an object address, zeroes it and applies a validated initializer.
        void generate_initializer(const oscc::frontend::Expression& initializer,
            oscc::frontend::Type type, uint32_t count);
        void zero_initializer_object(uint32_t base_slot, uint32_t offset, uint64_t bytes);
        void generate_initializer_entries(const oscc::frontend::Expression& initializer,
            oscc::frontend::Type type, uint32_t count, uint32_t offset, uint32_t base_slot,
            bool is_root = false);

        // Generates a condition value normalized to 0 or 1
        void generate_condition(const oscc::frontend::Expression& expression);

        // Generates an address for an assignable expression
        bool generate_address(const oscc::frontend::Expression& expression);

        // ==================== EMIT ====================

        // Emits an instruction without operand
        void emit(shared::vm::Opcode opcode);

        // Emits an instruction with operand
        void emit(shared::vm::Opcode opcode, int64_t operand);

        // Emits a jump with a placeholder operand and returns its instruction index
        size_t emit_jump(shared::vm::Opcode opcode);

        // Patches a previously emitted jump target
        void patch_jump(size_t instruction_index, int32_t target);

        // Returns the current instruction index
        int32_t current_offset() const;

        // Emits a float constant as its raw 32-bit bit pattern
        void emit_float_const(float value);

        // Read a scalar slot with the same width/sign semantics as an indirect load.
        void emit_load_global_value(int32_t index, oscc::frontend::Type type);

        // Reserve aligned frame storage and copy an aggregate. Copy consumes
        // [source address, destination address] and leaves the destination.
        uint32_t reserve_frame(uint64_t bytes, uint32_t alignment);
        void emit_aggregate_copy(uint32_t bytes);

        // Read consumes an address; write consumes [address, value]. Both
        // leave the normalized bit-field value on the operand stack.
        void emit_bit_field_read(oscc::frontend::Type type, uint32_t width, uint32_t bit_offset);
        void emit_bit_field_write(oscc::frontend::Type type, uint32_t width, uint32_t bit_offset);

        // Emits an implicit scalar conversion between compatible types
        void emit_implicit_conversion(
            oscc::frontend::Type source_type,
            oscc::frontend::Type target_type
        );

        // ==================== SYMBOLS ====================

        // Collects struct definitions and computes layouts
        void collect_structs(const oscc::frontend::Program& program);

        // Collects enum definitions and registers constants
        void collect_enums(const oscc::frontend::Program& program);

        // Collects union definitions and computes layouts
        void collect_unions(const oscc::frontend::Program& program);

        // Looks up a struct layout by name
        bool lookup_struct(const std::string& name, StructLayout& out_layout) const;

        // Returns the byte offset of a field within a struct
        bool get_field_offset(
            oscc::frontend::TypeKind aggregate_kind,
            const std::string& struct_name,
            const std::string& field_name,
            uint32_t& out_offset,
            oscc::frontend::Type& out_type
        ) const;

        // ==================== LOOKUP ====================

        // Declares a scalar local variable and returns its bp offset
        uint32_t declare_local(const std::string& name, oscc::frontend::Type type);

        // Looks up a local variable descriptor
        bool lookup_local(const std::string& name, LocalVar& out_var) const;

        // Looks up a function index by name
        bool lookup_function_index(const std::string& name, int32_t& out_index) const;

        // ==================== TYPE HELPERS ====================

        // Returns the storage size of a type in bytes
        uint32_t get_type_size(oscc::frontend::Type type) const;
        uint32_t get_type_alignment(oscc::frontend::Type type) const;

        // Returns the load opcode for a type stored in linear memory
        shared::vm::Opcode get_load_opcode(oscc::frontend::Type type) const;

        // Returns the store opcode for a type stored in linear memory
        shared::vm::Opcode get_store_opcode(oscc::frontend::Type type) const;

        // Returns whether the type is an aggregate (struct or union)
        bool is_aggregate_type(oscc::frontend::Type type) const;

        // Returns the element size for an index base expression
        uint32_t get_index_element_size(const oscc::frontend::Expression& expression) const;

        // ==================== SCOPE ====================

        // Pushes a new variable scope
        void push_scope();

        // Pops the current variable scope
        void pop_scope();

        // ==================== STATE ====================

    private:
        const oscc::frontend::Program* _program;
        oscc::vm::BytecodeModule _module;
        oscc::vm::BytecodeFunction* _current_function;
        oscc::frontend::Type _current_return_type;
        uint32_t _current_variadic_slot = UINT32_MAX;

        std::unordered_map<std::string, int32_t> _function_indices;
        std::unordered_map<std::string, GlobalVarInfo> _global_vars;
        int32_t _next_global_index;

        std::vector<std::unordered_map<std::string, LocalVar>> _scopes;
        uint32_t _local_memory_top;

        std::vector<LoopContext> _loops;
        std::vector<std::unordered_map<const oscc::frontend::CaseLabelStmt*, size_t>> _switch_dispatch;
        std::unordered_map<std::string, int32_t> _labels;
        std::vector<std::pair<std::string, size_t>> _goto_jumps;
        std::vector<std::string> _string_table;
        std::unordered_map<std::string, StructLayout> _struct_layouts;
        std::unordered_map<std::string, int64_t> _enum_constants;
        std::unordered_map<std::string, StructLayout> _union_layouts;
    };

} // namespace oscc::codegen