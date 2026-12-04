#pragma once

#include <cstdint>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace oscc::frontend {

    // Forward declarations
    struct Expression;
    struct Statement;

    // Unique pointers for tree ownership
    using ExprPtr = std::unique_ptr<Expression>;
    using StmtPtr = std::unique_ptr<Statement>;

    // ==================== TYPES ====================

    // Represents a type in the language
    enum class TypeKind {
        VOID,
        INT,
        CHAR,
        BOOL,
        FLOAT,
        DOUBLE,
        STRUCT,
        ENUM,
        SHORT,
        LONG,
        LONG_LONG,
        UNION,
        FUNCTION_POINTER
    };

    struct Type {
        TypeKind kind;
        uint32_t pointer_depth;
        std::string struct_name;
        bool is_unsigned;
        bool is_const;
        bool is_pointee_const;

        // Function pointer fields (used when kind == FUNCTION_POINTER)
        // Return type of the pointed-to function
        std::shared_ptr<Type> fn_return_type;

        // Parameter types of the pointed-to function
        std::vector<Type> fn_param_types;

        // Extents of array layers inside the outer declarator. Pointer levels
        // before these layers are tracked separately from pointers to elements.
        std::vector<uint32_t> array_extents;
        uint32_t array_pointer_depth = 0;
        // Pointer levels between adjacent array layers, outermost first. Missing
        // entries mean zero. Pointer levels after the innermost array are
        // already accounted for by pointer_depth.
        std::vector<uint32_t> array_pointer_gaps;
        // A typedef may name a function itself rather than a pointer to one.
        bool is_function_type = false;

        // Part of a function pointer signature; false for fixed-arity functions.
        bool fn_is_variadic = false;
        // Expression-only width for integer promotion of a bit-field.
        int32_t bit_field_width = -1;

        // Qualifiers below the immediate pointee, ordered innermost first.
        std::vector<bool> deeper_const;
        bool is_volatile = false;
        bool is_pointee_volatile = false;
        std::vector<bool> deeper_volatile;
        // Expression-only: literal nullptr or integer literal zero. Never part
        // of declared type identity or object ABI.
        bool is_null_pointer_constant = false;
    };

    inline bool is_incomplete_array(const Type& type) {
        return !type.array_extents.empty() && !type.array_pointer_depth && type.array_extents.front() == 0;
    }

    inline uint32_t array_pointer_gap(const Type& type, std::size_t index) {
        return index < type.array_pointer_gaps.size() ? type.array_pointer_gaps[index] : 0;
    }

    // Add/remove an outer array layer without losing pointer levels between it
    // and the next array layer. The caller must remove only an outer array.
    inline void prepend_array(Type& type, uint32_t extent) {
        type.array_pointer_gaps.resize(type.array_extents.size(), 0);
        const uint32_t gap = type.array_extents.empty() ? 0 : type.array_pointer_depth;
        type.array_pointer_gaps.insert(type.array_pointer_gaps.begin(), gap);
        type.array_extents.insert(type.array_extents.begin(), extent);
        type.array_pointer_depth = 0;
    }

    inline void remove_outer_array(Type& type) {
        if (type.array_extents.empty()) return;
        const uint32_t gap = array_pointer_gap(type, 0);
        type.array_extents.erase(type.array_extents.begin());
        if (!type.array_pointer_gaps.empty()) type.array_pointer_gaps.erase(type.array_pointer_gaps.begin());
        type.array_pointer_depth = type.array_extents.empty() ? 0 : gap;
    }

    inline bool same_array_pointer_gaps(const Type& left, const Type& right) {
        if (left.array_extents.size() != right.array_extents.size()) return false;
        for (std::size_t i = 0; i + 1 < left.array_extents.size(); ++i)
            if (array_pointer_gap(left, i) != array_pointer_gap(right, i)) return false;
        return true;
    }

    // C compatible arrays may omit a bound when the array is reached through
    // a pointer. A missing inner dimension of an array is never compatible.
    inline bool compatible_array_extents(const Type& left, const Type& right) {
        if (left.array_extents.size() != right.array_extents.size() ||
            left.array_pointer_depth != right.array_pointer_depth || !same_array_pointer_gaps(left, right))
            return false;
        for (std::size_t i = 0; i < left.array_extents.size(); ++i) {
            const auto a = left.array_extents[i], b = right.array_extents[i];
            if (a == b) continue;
            const bool behind_pointer = i == 0 ? left.array_pointer_depth != 0 : array_pointer_gap(left, i - 1) != 0;
            if ((a != 0 && b != 0) || !behind_pointer) return false;
        }
        return true;
    }

    inline void add_pointer(Type& type) {
        if (type.pointer_depth) {
            type.deeper_const.resize(type.pointer_depth - 1, false);
            type.deeper_const.push_back(type.is_pointee_const);
            type.deeper_volatile.resize(type.pointer_depth - 1, false);
            type.deeper_volatile.push_back(type.is_pointee_volatile);
        }
        type.is_pointee_const = type.is_const;
        type.is_const = false;
        type.is_pointee_volatile = type.is_volatile;
        type.is_volatile = false;
        ++type.pointer_depth;
    }

    inline void remove_pointer(Type& type) {
        if (!type.pointer_depth) return;
        type.is_const = type.is_pointee_const;
        type.is_pointee_const = !type.deeper_const.empty() && type.deeper_const.back();
        if (!type.deeper_const.empty()) type.deeper_const.pop_back();
        type.is_volatile = type.is_pointee_volatile;
        type.is_pointee_volatile = !type.deeper_volatile.empty() && type.deeper_volatile.back();
        if (!type.deeper_volatile.empty()) type.deeper_volatile.pop_back();
        --type.pointer_depth;
        if (type.array_pointer_depth) --type.array_pointer_depth;
    }

    inline bool same_deeper_const(const Type& left, const Type& right) {
        if (left.pointer_depth != right.pointer_depth) return false;
        for (uint32_t i = 0; i + 1 < left.pointer_depth; ++i) {
            const bool a = i < left.deeper_const.size() && left.deeper_const[i];
            const bool b = i < right.deeper_const.size() && right.deeper_const[i];
            if (a != b) return false;
        }
        return true;
    }

    inline bool same_deeper_volatile(const Type& left, const Type& right) {
        if (left.pointer_depth != right.pointer_depth) return false;
        for (uint32_t i = 0; i + 1 < left.pointer_depth; ++i) {
            const bool a = i < left.deeper_volatile.size() && left.deeper_volatile[i];
            const bool b = i < right.deeper_volatile.size() && right.deeper_volatile[i];
            if (a != b) return false;
        }
        return true;
    }

    // ==================== EXPRESSIONS ====================

    // Base expression kinds
    enum class ExprKind {
        ASSIGNMENT,
        INT_LITERAL,
        FLOAT_LITERAL,
        BOOL_LITERAL,
        CHAR_LITERAL,
        STRING_LITERAL,
        NULLPTR_LITERAL,
        SIZEOF_EXPR,
        ALIGNOF_EXPR,
        IDENTIFIER,
        BINARY,
        UNARY,
        INDEX,
        MEMBER_ACCESS,
        UPDATE,
        CALL,
        SCOPE_ACCESS,
        CAST,
        TERNARY,
        COMPOUND_LITERAL,
        INITIALIZER_LIST
    };

    // Base expression node
    struct Expression {
        ExprKind kind;
        uint32_t line;
        uint32_t column;
        Type resolved_type;
        bool has_resolved_type = false;
        bool is_array_object = false;
        Type array_object_type{};

        explicit Expression(ExprKind k, uint32_t ln, uint32_t col)
            : kind(k), line(ln), column(col),
            resolved_type{ TypeKind::INT, 0 } {
        }

        virtual ~Expression() = default;
    };

    struct InitializerEntry {
        std::string member;
        int64_t index = -1;
        ExprPtr value;
        uint32_t offset = 0;
        Type target_type{};
        uint32_t target_count = 0;
        int32_t bit_width = -1;
        uint32_t bit_offset = 0;
    };

    struct InitializerListExpr : Expression {
        // Parser-created wrapper for a multi-step designator, not source braces.
        bool is_designator_path = false;
        // Retained after normalization: this wrapper does not initialize the
        // whole subobject and must not clear siblings selected elsewhere.
        bool is_designator_wrapper = false;
        std::vector<InitializerEntry> entries;
        InitializerListExpr(uint32_t ln, uint32_t col) : Expression(ExprKind::INITIALIZER_LIST, ln, col) {}
    };

    // Object denoted by a C-style compound literal. At block scope each
    // syntactic occurrence occupies one automatic object per invocation; at
    // file scope it has static storage duration.
    struct CompoundLiteralExpr : Expression {
        Type object_type;
        ExprPtr initializer;
        bool static_storage = false; // set by semantic analysis
        CompoundLiteralExpr(Type type, ExprPtr init, uint32_t ln, uint32_t col)
            : Expression(ExprKind::COMPOUND_LITERAL, ln, col),
              object_type(std::move(type)), initializer(std::move(init)) {}
    };

    // Integer literal: 42
    struct IntLiteralExpr : Expression {
        int64_t value;
        Type literal_type;

        IntLiteralExpr(int64_t val, uint32_t ln, uint32_t col, Type type = Type{TypeKind::VOID, 0})
            : Expression(ExprKind::INT_LITERAL, ln, col), value(val),
              literal_type(type.kind == TypeKind::VOID ? Type{val > INT32_MAX ? TypeKind::LONG_LONG : TypeKind::INT, 0} : type) {
        }
    };

    // Boolean literal: true, false
    struct BoolLiteralExpr : Expression {
        bool value;

        BoolLiteralExpr(bool val, uint32_t ln, uint32_t col)
            : Expression(ExprKind::BOOL_LITERAL, ln, col), value(val) {
        }
    };

    // Null pointer literal: nullptr
    struct NullptrLiteralExpr : Expression {
        NullptrLiteralExpr(uint32_t ln, uint32_t col)
            : Expression(ExprKind::NULLPTR_LITERAL, ln, col) {
        }
    };

    // Sizeof expression: sizeof(int), sizeof(x)
    struct SizeofExpr : Expression {
        Type target_type;
        ExprPtr target_expr;

        SizeofExpr(Type t, uint32_t ln, uint32_t col)
            : Expression(ExprKind::SIZEOF_EXPR, ln, col),
            target_type(t),
            target_expr(nullptr) {
        }

        SizeofExpr(ExprPtr e, uint32_t ln, uint32_t col)
            : Expression(ExprKind::SIZEOF_EXPR, ln, col),
            target_type{ TypeKind::VOID, 0 },
            target_expr(std::move(e)) {
        }
    };

    struct AlignofExpr : Expression {
        Type target_type;
        AlignofExpr(Type type, uint32_t ln, uint32_t col)
            : Expression(ExprKind::ALIGNOF_EXPR, ln, col), target_type(std::move(type)) {}
    };

    // Character literal: 'a'
    struct CharLiteralExpr : Expression {
        char value;

        CharLiteralExpr(char val, uint32_t ln, uint32_t col)
            : Expression(ExprKind::CHAR_LITERAL, ln, col), value(val) {
        }
    };

    // Unsuffixed decimal literals are double; f/F selects float.
    struct FloatLiteralExpr : Expression {
        double value;
        bool is_float;

        FloatLiteralExpr(double val, uint32_t ln, uint32_t col, bool single = false)
            : Expression(ExprKind::FLOAT_LITERAL, ln, col), value(val), is_float(single) {
        }
    };

    // String literal: "hello"
    struct StringLiteralExpr : Expression {
        std::string value;

        StringLiteralExpr(std::string val, uint32_t ln, uint32_t col)
            : Expression(ExprKind::STRING_LITERAL, ln, col),
            value(std::move(val)) {
        }
    };

    // Identifier: x, foo, counter
    struct IdentifierExpr : Expression {
        std::string name;

        IdentifierExpr(std::string n, uint32_t ln, uint32_t col)
            : Expression(ExprKind::IDENTIFIER, ln, col), name(std::move(n)) {
        }
    };

    // Binary operators
    enum class BinaryOp {
        ADD, SUB, MUL, DIV, MOD, EQ, NEQ, LT, GT, LTE, GTE, AND, OR,
        BIT_AND, BIT_OR, BIT_XOR, SHIFT_LEFT, SHIFT_RIGHT, COMMA
    };

    // Compound assignments retain the lvalue for single evaluation.
    struct AssignmentExpr : Expression {
        ExprPtr target;
        ExprPtr value;
        bool is_compound = false;
        BinaryOp compound_op = BinaryOp::ADD;
        Type operation_type{};

        AssignmentExpr(ExprPtr t, ExprPtr v, uint32_t ln, uint32_t col)
            : Expression(ExprKind::ASSIGNMENT, ln, col),
            target(std::move(t)), value(std::move(v)) {}
    };

    // Binary expression: a + b
    struct BinaryExpr : Expression {
        BinaryOp op;
        ExprPtr left;
        ExprPtr right;

        BinaryExpr(BinaryOp o, ExprPtr l, ExprPtr r, uint32_t ln, uint32_t col)
            : Expression(ExprKind::BINARY, ln, col),
            op(o),
            left(std::move(l)),
            right(std::move(r)) {
        }
    };

    // Unary operators
    enum class UnaryOp {
        NEGATE,
        POSITIVE,
        BIT_NOT,
        NOT,
        ADDRESS_OF,
        DEREFERENCE
    };

    // Unary expression: -x, !flag
    struct UnaryExpr : Expression {
        UnaryOp op;
        ExprPtr operand;

        UnaryExpr(UnaryOp o, ExprPtr expr, uint32_t ln, uint32_t col)
            : Expression(ExprKind::UNARY, ln, col),
            op(o),
            operand(std::move(expr)) {
        }
    };

    // Index expression: base[index]
    struct IndexExpr : Expression {
        ExprPtr base;
        ExprPtr index;

        IndexExpr(ExprPtr b, ExprPtr i, uint32_t ln, uint32_t col)
            : Expression(ExprKind::INDEX, ln, col),
            base(std::move(b)),
            index(std::move(i)) {
        }
    };

    // Member access expression: obj.field
    struct MemberAccessExpr : Expression {
        ExprPtr object;
        std::string member;
        // Populated by semantic analysis for an array member, before decay.
        uint32_t array_size = 0;
        bool is_flexible_array = false;
        // Resolved storage-unit bit position; -1 means an ordinary member.
        int32_t bit_width = -1;
        uint32_t bit_offset = 0;

        MemberAccessExpr(ExprPtr obj, std::string m, uint32_t ln, uint32_t col)
            : Expression(ExprKind::MEMBER_ACCESS, ln, col),
            object(std::move(obj)),
            member(std::move(m)) {
        }
    };

    // Update operators
    enum class UpdateOp {
        PRE_INCREMENT,
        PRE_DECREMENT,
        POST_INCREMENT,
        POST_DECREMENT
    };

    // Update expression: ++x, --x, x++, x--
    struct UpdateExpr : Expression {
        UpdateOp op;
        ExprPtr target;

        UpdateExpr(UpdateOp o, ExprPtr t, uint32_t ln, uint32_t col)
            : Expression(ExprKind::UPDATE, ln, col),
            op(o),
            target(std::move(t)) {
        }
    };

    // Function call: foo(a, b) or fn_ptr(a, b)
    struct CallExpr : Expression {
        // Name of callee for direct calls (empty for indirect calls)
        std::string callee;

        // Callee expression for indirect calls through function pointer (nullptr for direct calls)
        ExprPtr callee_expr;

        std::vector<ExprPtr> arguments;

        // Constructor for direct call: foo(args)
        CallExpr(std::string name, std::vector<ExprPtr> args, uint32_t ln, uint32_t col)
            : Expression(ExprKind::CALL, ln, col),
            callee(std::move(name)),
            callee_expr(nullptr),
            arguments(std::move(args)) {
        }

        // Constructor for indirect call: fn_ptr(args)
        CallExpr(ExprPtr callee_e, std::vector<ExprPtr> args, uint32_t ln, uint32_t col)
            : Expression(ExprKind::CALL, ln, col),
            callee_expr(std::move(callee_e)),
            arguments(std::move(args)) {
        }
    };

    // Scoped access expression: EnumName::VALUE
    struct ScopeAccessExpr : Expression {
        std::string scope_name;
        std::string member_name;

        ScopeAccessExpr(std::string scope, std::string member, uint32_t ln, uint32_t col)
            : Expression(ExprKind::SCOPE_ACCESS, ln, col),
            scope_name(std::move(scope)),
            member_name(std::move(member)) {
        }
    };

    // Type cast expression: (int)x
    struct CastExpr : Expression {
        Type target_type;
        ExprPtr operand;

        CastExpr(Type t, ExprPtr expr, uint32_t ln, uint32_t col)
            : Expression(ExprKind::CAST, ln, col),
            target_type(t),
            operand(std::move(expr)) {
        }
    };

    // Ternary expression: cond ? then_expr : else_expr
    struct TernaryExpr : Expression {
        ExprPtr condition;
        ExprPtr then_expr;
        ExprPtr else_expr;

        TernaryExpr(ExprPtr cond, ExprPtr then_e, ExprPtr else_e, uint32_t ln, uint32_t col)
            : Expression(ExprKind::TERNARY, ln, col),
            condition(std::move(cond)),
            then_expr(std::move(then_e)),
            else_expr(std::move(else_e)) {
        }
    };

    // ==================== STATEMENTS ====================

    // Statement kinds
    enum class StmtKind {
        BLOCK,
        VAR_DECL,
        DECL_GROUP,
        EXPR_STMT,
        IF,
        WHILE,
        DO_WHILE,
        BREAK,
        CONTINUE,
        FOR,
        RETURN,
        GOTO,
        LABEL,
        CASE_LABEL,
        SWITCH
    };

    // Base statement node
    struct Statement {
        StmtKind kind;
        uint32_t line;
        uint32_t column;

        explicit Statement(StmtKind k, uint32_t ln, uint32_t col)
            : kind(k), line(ln), column(col) {
        }

        virtual ~Statement() = default;
    };

    // Block: { stmt1; stmt2; }
    struct BlockStmt : Statement {
        std::vector<StmtPtr> statements;

        BlockStmt(std::vector<StmtPtr> stmts, uint32_t ln, uint32_t col)
            : Statement(StmtKind::BLOCK, ln, col),
            statements(std::move(stmts)) {
        }
    };

    // Variable declaration: int x = 10;
    struct VarDeclStmt : Statement {
        Type type;
        std::string name;
        uint32_t array_size;
        bool is_static;
        ExprPtr initializer;

        VarDeclStmt(Type t, std::string n, uint32_t arr_size, bool stat, ExprPtr init, uint32_t ln, uint32_t col)
            : Statement(StmtKind::VAR_DECL, ln, col),
            type(t),
            name(std::move(n)),
            array_size(arr_size),
            is_static(stat),
            initializer(std::move(init)) {
        }
    };

    // Multiple declarators share a scope; this is not a lexical block.
    struct DeclGroupStmt : Statement {
        std::vector<StmtPtr> declarations;
        DeclGroupStmt(std::vector<StmtPtr> decls, uint32_t ln, uint32_t col)
            : Statement(StmtKind::DECL_GROUP, ln, col), declarations(std::move(decls)) {}
    };

    // Expression statement: x = 5;
    struct ExprStmt : Statement {
        ExprPtr expression;

        ExprStmt(ExprPtr expr, uint32_t ln, uint32_t col)
            : Statement(StmtKind::EXPR_STMT, ln, col),
            expression(std::move(expr)) {
        }
    };

    // If statement: if (cond) { ... } else { ... }
    struct IfStmt : Statement {
        ExprPtr condition;
        StmtPtr then_branch;
        StmtPtr else_branch;

        IfStmt(ExprPtr cond, StmtPtr then_b, StmtPtr else_b, uint32_t ln, uint32_t col)
            : Statement(StmtKind::IF, ln, col),
            condition(std::move(cond)),
            then_branch(std::move(then_b)),
            else_branch(std::move(else_b)) {
        }
    };

    // While statement: while (cond) { ... }
    struct WhileStmt : Statement {
        ExprPtr condition;
        StmtPtr body;

        WhileStmt(ExprPtr cond, StmtPtr b, uint32_t ln, uint32_t col)
            : Statement(StmtKind::WHILE, ln, col),
            condition(std::move(cond)),
            body(std::move(b)) {
        }
    };

    // Do-while statement: do { ... } while (cond);
    struct DoWhileStmt : Statement {
        StmtPtr body;
        ExprPtr condition;

        DoWhileStmt(StmtPtr b, ExprPtr cond, uint32_t ln, uint32_t col)
            : Statement(StmtKind::DO_WHILE, ln, col),
            body(std::move(b)),
            condition(std::move(cond)) {
        }
    };

    // Break statement: break;
    struct BreakStmt : Statement {
        BreakStmt(uint32_t ln, uint32_t col)
            : Statement(StmtKind::BREAK, ln, col) {
        }
    };

    // Continue statement: continue;
    struct ContinueStmt : Statement {
        ContinueStmt(uint32_t ln, uint32_t col)
            : Statement(StmtKind::CONTINUE, ln, col) {
        }
    };

    // For statement: for (init; condition; update) { body }
    struct ForStmt : Statement {
        StmtPtr init;
        ExprPtr condition;
        ExprPtr update;
        StmtPtr body;

        ForStmt(StmtPtr i, ExprPtr c, ExprPtr u, StmtPtr b, uint32_t ln, uint32_t col)
            : Statement(StmtKind::FOR, ln, col),
            init(std::move(i)),
            condition(std::move(c)),
            update(std::move(u)),
            body(std::move(b)) {
        }
    };

    // Return statement: return expr;
    struct ReturnStmt : Statement {
        ExprPtr value;

        ReturnStmt(ExprPtr val, uint32_t ln, uint32_t col)
            : Statement(StmtKind::RETURN, ln, col),
            value(std::move(val)) {
        }
    };

    struct GotoStmt : Statement {
        std::string label;
        GotoStmt(std::string name, uint32_t ln, uint32_t col)
            : Statement(StmtKind::GOTO, ln, col), label(std::move(name)) {}
    };

    struct LabelStmt : Statement {
        std::string label;
        StmtPtr statement;
        LabelStmt(std::string name, StmtPtr body, uint32_t ln, uint32_t col)
            : Statement(StmtKind::LABEL, ln, col), label(std::move(name)), statement(std::move(body)) {}
    };

    // A case label can occur anywhere within the closest enclosing switch.
    struct CaseLabelStmt : Statement {
        ExprPtr value; // null for default
        int64_t constant_value;
        StmtPtr statement;
        CaseLabelStmt(ExprPtr v, int64_t constant, StmtPtr body, uint32_t ln, uint32_t col)
            : Statement(StmtKind::CASE_LABEL, ln, col), value(std::move(v)),
              constant_value(constant), statement(std::move(body)) {}
    };

    struct SwitchStmt : Statement {
        ExprPtr condition;
        StmtPtr body;
        SwitchStmt(ExprPtr cond, StmtPtr stmt, uint32_t ln, uint32_t col)
            : Statement(StmtKind::SWITCH, ln, col), condition(std::move(cond)), body(std::move(stmt)) {}
    };

    // ==================== TOP LEVEL ====================

    // Function parameter
    struct Parameter {
        Type type;
        std::string name;
    };

    // Function definition or extern declaration
    struct Function {
        Type return_type;
        std::string name;
        std::vector<Parameter> parameters;
        std::unique_ptr<BlockStmt> body;
        bool is_extern;
        bool is_static = false;
        uint32_t line;
        uint32_t column;
        bool is_variadic = false;
        std::size_t source_order = 0;
    };

    // Visible composite object type after a file-scope declaration.
    struct GlobalDeclarationType {
        Type type;
        uint32_t array_size = 0;
        bool is_incomplete_array = false;
        std::size_t source_order = 0;
    };

    // Global variable definition or extern declaration
    struct GlobalVar {
        Type type;
        std::string name;
        uint32_t array_size = 0;
        ExprPtr initializer;
        bool is_extern;
        bool is_static = false;
        bool has_extern_specifier = false;
        uint32_t line;
        uint32_t column;
        // An unresolved import can retain an unknown outer array bound.
        bool is_incomplete_array = false;
        std::size_t source_order = 0;
        std::vector<GlobalDeclarationType> declarations;
    };

    // Struct field definition
    struct StructField {
        Type type;
        std::string name;
        uint32_t array_size = 0;
        int32_t bit_width = -1;
        bool is_flexible_array = false;
    };

    // Struct type definition
    struct StructDef {
        std::string name;
        std::vector<StructField> fields;
        uint32_t line;
        uint32_t column;
        uint8_t packing = 8;
    };

    // Enum value definition
    struct EnumValue {
        std::string name;
        int64_t value;
    };

    // Enum type definition
    struct EnumDef {
        std::string name;
        bool is_class;
        std::vector<EnumValue> values;
        uint32_t line;
        uint32_t column;
    };

    // Union type definition
    struct UnionDef {
        std::string name;
        std::vector<StructField> fields;
        uint32_t line;
        uint32_t column;
        uint8_t packing = 8;
    };

    // Entire program (translation unit)
    struct Program {
        std::vector<std::unique_ptr<StructDef>> structs;
        std::vector<std::unique_ptr<EnumDef>> enums;
        std::vector<std::unique_ptr<UnionDef>> unions;
        std::vector<std::unique_ptr<GlobalVar>> globals;
        std::vector<std::unique_ptr<Function>> functions;
    };

} // namespace oscc::frontend