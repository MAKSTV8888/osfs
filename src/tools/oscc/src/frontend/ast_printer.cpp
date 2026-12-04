#include <oscc/frontend/ast_printer.h>

namespace oscc::frontend {

    namespace {

        const char* type_to_string(TypeKind kind) {
            switch (kind) {
            case TypeKind::VOID:
                return "void";

            case TypeKind::INT:
                return "int";

            case TypeKind::CHAR:
                return "char";

            case TypeKind::BOOL:
                return "bool";

            case TypeKind::STRUCT:
                return "struct";

            case TypeKind::FLOAT:
                return "float";
            case TypeKind::DOUBLE:
                return "double";

            case TypeKind::SHORT:
                return "short";

            case TypeKind::LONG_LONG:
                return "long long";
            case TypeKind::LONG:
                return "long";

            case TypeKind::ENUM:
                return "enum";

            case TypeKind::UNION:
                return "union";

            case TypeKind::FUNCTION_POINTER:
                return "fnptr";

            default:
                return "unknown";
            }
        }

        const char* binary_op_to_string(BinaryOp op) {
            switch (op) {
            case BinaryOp::COMMA:
                return ",";
            case BinaryOp::BIT_AND:
                return "&";
            case BinaryOp::BIT_OR:
                return "|";
            case BinaryOp::BIT_XOR:
                return "^";
            case BinaryOp::SHIFT_LEFT:
                return "<<";
            case BinaryOp::SHIFT_RIGHT:
                return ">>";
            case BinaryOp::ADD:
                return "+";

            case BinaryOp::SUB:
                return "-";

            case BinaryOp::MUL:
                return "*";

            case BinaryOp::DIV:
                return "/";

            case BinaryOp::MOD:
                return "%";

            case BinaryOp::EQ:
                return "==";

            case BinaryOp::NEQ:
                return "!=";

            case BinaryOp::LT:
                return "<";

            case BinaryOp::GT:
                return ">";

            case BinaryOp::LTE:
                return "<=";

            case BinaryOp::GTE:
                return ">=";

            case BinaryOp::AND:
                return "&&";

            case BinaryOp::OR:
                return "||";

            default:
                return "?";
            }
        }

        const char* unary_op_to_string(UnaryOp op) {
            switch (op) {
            case UnaryOp::BIT_NOT:
                return "~";
            case UnaryOp::POSITIVE:
                return "+";
            case UnaryOp::NEGATE:
                return "-";

            case UnaryOp::NOT:
                return "!";

            case UnaryOp::ADDRESS_OF:
                return "&";

            case UnaryOp::DEREFERENCE:
                return "*";

            default:
                return "?";
            }
        }

        const char* update_op_to_string(UpdateOp op) {
            switch (op) {
            case UpdateOp::PRE_INCREMENT:
                return "pre++";

            case UpdateOp::PRE_DECREMENT:
                return "pre--";

            case UpdateOp::POST_INCREMENT:
                return "post++";

            case UpdateOp::POST_DECREMENT:
                return "post--";

            default:
                return "?";
            }
        }

    } // namespace

    void AstPrinter::print_program(const Program& program, std::ostream& stream) {
        stream << "Program\n";

        for (const auto& struct_def : program.structs) {
            if (struct_def) {
                stream << "  Struct " << struct_def->name << "\n";

                for (const auto& field : struct_def->fields) {
                    stream << "    ";
                    print_type(field.type, stream);
                    stream << " " << field.name;
                    if (field.is_flexible_array) {
                        stream << "[]";
                    }
                    else if (field.array_size) {
                        stream << "[" << field.array_size << "]";
                    }
                    stream << "\n";
                }
            }
        }

        for (const auto& enum_def : program.enums) {
            if (enum_def) {
                stream << "  Enum " << enum_def->name;

                if (enum_def->is_class) {
                    stream << " class";
                }

                stream << "\n";

                for (const auto& value : enum_def->values) {
                    stream << "    " << value.name << " = " << value.value << "\n";
                }
            }
        }

        for (const auto& union_def : program.unions) {
            if (union_def) {
                stream << "  Union " << union_def->name << "\n";

                for (const auto& field : union_def->fields) {
                    stream << "    ";
                    print_type(field.type, stream);
                    stream << " " << field.name;
                    if (field.is_flexible_array) {
                        stream << "[]";
                    }
                    else if (field.array_size) {
                        stream << "[" << field.array_size << "]";
                    }
                    stream << "\n";
                }
            }
        }

        for (const auto& global : program.globals) {
            if (global) {
                stream << "  ";

                if (global->is_extern) {
                    stream << "extern ";
                }

                stream << "Global ";
                print_type(global->type, stream);
                stream << " " << global->name;
                if (global->array_size) {
                    stream << "[" << global->array_size << "]";
                }
                stream << "\n";

                if (global->initializer) {
                    print_expression(*global->initializer, stream, 2);
                }
            }
        }

        for (const auto& function : program.functions) {
            if (function) {
                print_function(*function, stream, 1);
            }
        }
    }

    void AstPrinter::print_function(const Function& function, std::ostream& stream, uint32_t indent) {
        write_indent(stream, indent);

        if (function.is_extern) {
            stream << "extern ";
        }

        stream << "Function " << function.name << "\n";

        write_indent(stream, indent + 1);
        stream << "ReturnType: ";
        print_type(function.return_type, stream);
        stream << "\n";

        write_indent(stream, indent + 1);
        stream << "Parameters\n";

        if (function.parameters.empty()) {
            write_indent(stream, indent + 2);
            stream << "(none)\n";
        }
        else {
            for (const Parameter& parameter : function.parameters) {
                write_indent(stream, indent + 2);
                print_type(parameter.type, stream);
                stream << " " << parameter.name << "\n";
            }
        }

        if (function.is_extern) {
            write_indent(stream, indent + 1);
            stream << "Body (extern)\n";
        }
        else {
            write_indent(stream, indent + 1);
            stream << "Body\n";

            if (function.body) {
                print_statement(*function.body, stream, indent + 2);
            }
        }
    }

    void AstPrinter::print_statement(const Statement& statement, std::ostream& stream, uint32_t indent) {
        switch (statement.kind) {
        case StmtKind::BLOCK: {
            const auto& node = static_cast<const BlockStmt&>(statement);

            write_indent(stream, indent);
            stream << "Block\n";

            for (const auto& child : node.statements) {
                if (child) {
                    print_statement(*child, stream, indent + 1);
                }
            }

            break;
        }

        case StmtKind::DECL_GROUP: {
            const auto& node = static_cast<const DeclGroupStmt&>(statement);
            write_indent(stream, indent);
            stream << "DeclarationGroup\n";
            for (const auto& declaration : node.declarations) {
                if (declaration) {
                    print_statement(*declaration, stream, indent + 1);
                }
            }
            break;
        }

        case StmtKind::VAR_DECL: {
            const auto& node = static_cast<const VarDeclStmt&>(statement);

            write_indent(stream, indent);
            stream << "VarDecl ";

            if (node.is_static) {
                stream << "static ";
            }

            print_type(node.type, stream);
            stream << " " << node.name;

            if (node.array_size > 0) {
                stream << "[" << node.array_size << "]";
            }

            stream << "\n";

            if (node.initializer) {
                print_expression(*node.initializer, stream, indent + 1);
            }

            break;
        }

        case StmtKind::EXPR_STMT: {
            const auto& node = static_cast<const ExprStmt&>(statement);

            write_indent(stream, indent);
            stream << "ExprStmt\n";

            if (node.expression) {
                print_expression(*node.expression, stream, indent + 1);
            }

            break;
        }

        case StmtKind::IF: {
            const auto& node = static_cast<const IfStmt&>(statement);

            write_indent(stream, indent);
            stream << "If\n";

            write_indent(stream, indent + 1);
            stream << "Condition\n";
            if (node.condition) {
                print_expression(*node.condition, stream, indent + 2);
            }

            write_indent(stream, indent + 1);
            stream << "Then\n";
            if (node.then_branch) {
                print_statement(*node.then_branch, stream, indent + 2);
            }

            if (node.else_branch) {
                write_indent(stream, indent + 1);
                stream << "Else\n";
                print_statement(*node.else_branch, stream, indent + 2);
            }

            break;
        }

        case StmtKind::WHILE: {
            const auto& node = static_cast<const WhileStmt&>(statement);

            write_indent(stream, indent);
            stream << "While\n";

            write_indent(stream, indent + 1);
            stream << "Condition\n";
            if (node.condition) {
                print_expression(*node.condition, stream, indent + 2);
            }

            write_indent(stream, indent + 1);
            stream << "Body\n";
            if (node.body) {
                print_statement(*node.body, stream, indent + 2);
            }

            break;
        }

        case StmtKind::DO_WHILE: {
            const auto& node = static_cast<const DoWhileStmt&>(statement);

            write_indent(stream, indent);
            stream << "DoWhile\n";

            write_indent(stream, indent + 1);
            stream << "Body\n";
            if (node.body) {
                print_statement(*node.body, stream, indent + 2);
            }

            write_indent(stream, indent + 1);
            stream << "Condition\n";
            if (node.condition) {
                print_expression(*node.condition, stream, indent + 2);
            }

            break;
        }

        case StmtKind::BREAK: {
            write_indent(stream, indent);
            stream << "Break\n";
            break;
        }

        case StmtKind::CONTINUE: {
            write_indent(stream, indent);
            stream << "Continue\n";
            break;
        }

        case StmtKind::FOR: {
            const auto& node = static_cast<const ForStmt&>(statement);

            write_indent(stream, indent);
            stream << "For\n";

            write_indent(stream, indent + 1);
            stream << "Init\n";
            if (node.init) {
                print_statement(*node.init, stream, indent + 2);
            }

            write_indent(stream, indent + 1);
            stream << "Condition\n";
            if (node.condition) {
                print_expression(*node.condition, stream, indent + 2);
            }

            write_indent(stream, indent + 1);
            stream << "Update\n";
            if (node.update) {
                print_expression(*node.update, stream, indent + 2);
            }

            write_indent(stream, indent + 1);
            stream << "Body\n";
            if (node.body) {
                print_statement(*node.body, stream, indent + 2);
            }

            break;
        }

        case StmtKind::RETURN: {
            const auto& node = static_cast<const ReturnStmt&>(statement);

            write_indent(stream, indent);
            stream << "Return\n";

            if (node.value) {
                print_expression(*node.value, stream, indent + 1);
            }

            break;
        }

        case StmtKind::GOTO: {
            write_indent(stream, indent);
            stream << "Goto " << static_cast<const GotoStmt&>(statement).label << "\n";
            break;
        }
        case StmtKind::LABEL: {
            const auto& label = static_cast<const LabelStmt&>(statement);
            write_indent(stream, indent);
            stream << "Label " << label.label << "\n";
            if (label.statement) print_statement(*label.statement, stream, indent + 1);
            break;
        }

        case StmtKind::CASE_LABEL: {
            const auto& label = static_cast<const CaseLabelStmt&>(statement);
            write_indent(stream, indent);
            stream << (label.value ? "Case\n" : "Default\n");
            if (label.value) print_expression(*label.value, stream, indent + 1);
            if (label.statement) print_statement(*label.statement, stream, indent + 1);
            break;
        }
        case StmtKind::SWITCH: {
            const auto& node = static_cast<const SwitchStmt&>(statement);
            write_indent(stream, indent);
            stream << "Switch\n";
            if (node.condition) print_expression(*node.condition, stream, indent + 1);
            if (node.body) print_statement(*node.body, stream, indent + 1);
            break;
        }

        default:
            write_indent(stream, indent);
            stream << "UnknownStatement\n";
            break;
        }
    }

    void AstPrinter::print_expression(const Expression& expression, std::ostream& stream, uint32_t indent) {
        switch (expression.kind) {
        case ExprKind::ASSIGNMENT: {
            const auto& node = static_cast<const AssignmentExpr&>(expression);

            write_indent(stream, indent);
            stream << (node.is_compound ? "CompoundAssignment " : "Assignment");
            if (node.is_compound) {
                stream << binary_op_to_string(node.compound_op) << "=";
            }
            stream << "\n";

            if (node.target) {
                write_indent(stream, indent + 1);
                stream << "Target\n";
                print_expression(*node.target, stream, indent + 2);
            }

            if (node.value) {
                write_indent(stream, indent + 1);
                stream << "Value\n";
                print_expression(*node.value, stream, indent + 2);
            }

            break;
        }

        case ExprKind::INT_LITERAL: {
            const auto& node = static_cast<const IntLiteralExpr&>(expression);

            write_indent(stream, indent);
            stream << "IntLiteral " << node.value << "\n";
            break;
        }

        case ExprKind::CHAR_LITERAL: {
            const auto& node = static_cast<const CharLiteralExpr&>(expression);

            write_indent(stream, indent);
            stream << "CharLiteral " << static_cast<int>(node.value) << "\n";
            break;
        }

        case ExprKind::COMPOUND_LITERAL: {
            const auto& node = static_cast<const CompoundLiteralExpr&>(expression);
            write_indent(stream, indent);
            stream << "CompoundLiteral ";
            print_type(node.object_type, stream);
            stream << "\n";
            if (node.initializer) print_expression(*node.initializer, stream, indent + 1);
            break;
        }

        case ExprKind::INITIALIZER_LIST: {
            const auto& list = static_cast<const InitializerListExpr&>(expression);
            write_indent(stream, indent);
            stream << "InitializerList\n";
            for (const auto& entry : list.entries) {
                write_indent(stream, indent + 1);
                if (!entry.member.empty()) {
                    stream << "." << entry.member;
                }
                else if (entry.index >= 0) {
                    stream << "[" << entry.index << "]";
                }
                else {
                    stream << "element";
                }
                stream << "\n";
                if (entry.value) {
                    print_expression(*entry.value, stream, indent + 2);
                }
            }
            break;
        }

        case ExprKind::STRING_LITERAL: {
            const auto& node = static_cast<const StringLiteralExpr&>(expression);

            write_indent(stream, indent);
            stream << "StringLiteral \"" << node.value << "\"\n";
            break;
        }

        case ExprKind::BOOL_LITERAL: {
            const auto& node = static_cast<const BoolLiteralExpr&>(expression);

            write_indent(stream, indent);
            stream << "BoolLiteral " << (node.value ? "true" : "false") << "\n";
            break;
        }

        case ExprKind::NULLPTR_LITERAL: {
            write_indent(stream, indent);
            stream << "NullptrLiteral\n";
            break;
        }

        case ExprKind::ALIGNOF_EXPR: {
            const auto& node = static_cast<const AlignofExpr&>(expression);
            write_indent(stream, indent);
            stream << "Alignof ";
            print_type(node.target_type, stream);
            stream << "\n";
            break;
        }

        case ExprKind::SIZEOF_EXPR: {
            const auto& node = static_cast<const SizeofExpr&>(expression);

            write_indent(stream, indent);
            stream << "Sizeof";

            if (node.target_expr) {
                stream << "\n";
                print_expression(*node.target_expr, stream, indent + 1);
            }
            else {
                stream << " ";
                print_type(node.target_type, stream);
                stream << "\n";
            }

            break;
        }

        case ExprKind::IDENTIFIER: {
            const auto& node = static_cast<const IdentifierExpr&>(expression);

            write_indent(stream, indent);
            stream << "Identifier " << node.name << "\n";
            break;
        }

        case ExprKind::BINARY: {
            const auto& node = static_cast<const BinaryExpr&>(expression);

            write_indent(stream, indent);
            stream << "Binary " << binary_op_to_string(node.op) << "\n";

            if (node.left) {
                print_expression(*node.left, stream, indent + 1);
            }

            if (node.right) {
                print_expression(*node.right, stream, indent + 1);
            }

            break;
        }

        case ExprKind::UNARY: {
            const auto& node = static_cast<const UnaryExpr&>(expression);

            write_indent(stream, indent);
            stream << "Unary " << unary_op_to_string(node.op) << "\n";

            if (node.operand) {
                print_expression(*node.operand, stream, indent + 1);
            }

            break;
        }

        case ExprKind::INDEX: {
            const auto& node = static_cast<const IndexExpr&>(expression);

            write_indent(stream, indent);
            stream << "Index\n";

            if (node.base) {
                write_indent(stream, indent + 1);
                stream << "Base\n";
                print_expression(*node.base, stream, indent + 2);
            }

            if (node.index) {
                write_indent(stream, indent + 1);
                stream << "Subscript\n";
                print_expression(*node.index, stream, indent + 2);
            }

            break;
        }

        case ExprKind::MEMBER_ACCESS: {
            const auto& node = static_cast<const MemberAccessExpr&>(expression);

            write_indent(stream, indent);
            stream << "MemberAccess ." << node.member << "\n";

            if (node.object) {
                print_expression(*node.object, stream, indent + 1);
            }

            break;
        }

        case ExprKind::UPDATE: {
            const auto& node = static_cast<const UpdateExpr&>(expression);

            write_indent(stream, indent);
            stream << "Update " << update_op_to_string(node.op) << "\n";

            if (node.target) {
                print_expression(*node.target, stream, indent + 1);
            }

            break;
        }

        case ExprKind::CALL: {
            const auto& node = static_cast<const CallExpr&>(expression);

            write_indent(stream, indent);
            stream << "Call " << node.callee << "\n";

            for (const auto& argument : node.arguments) {
                if (argument) {
                    print_expression(*argument, stream, indent + 1);
                }
            }

            break;
        }

        case ExprKind::FLOAT_LITERAL: {
            const auto& node = static_cast<const FloatLiteralExpr&>(expression);

            write_indent(stream, indent);
            stream << "FloatLiteral " << node.value << "\n";
            break;
        }

        case ExprKind::SCOPE_ACCESS: {
            const auto& node = static_cast<const ScopeAccessExpr&>(expression);

            write_indent(stream, indent);
            stream << "ScopeAccess " << node.scope_name << "::" << node.member_name << "\n";
            break;
        }

        case ExprKind::CAST: {
            const auto& node = static_cast<const CastExpr&>(expression);

            write_indent(stream, indent);
            stream << "Cast ";
            print_type(node.target_type, stream);
            stream << "\n";

            if (node.operand) {
                print_expression(*node.operand, stream, indent + 1);
            }

            break;
        }

        case ExprKind::TERNARY: {
            const auto& node = static_cast<const TernaryExpr&>(expression);

            write_indent(stream, indent);
            stream << "Ternary\n";

            if (node.condition) {
                write_indent(stream, indent + 1);
                stream << "Condition\n";
                print_expression(*node.condition, stream, indent + 2);
            }

            if (node.then_expr) {
                write_indent(stream, indent + 1);
                stream << "Then\n";
                print_expression(*node.then_expr, stream, indent + 2);
            }

            if (node.else_expr) {
                write_indent(stream, indent + 1);
                stream << "Else\n";
                print_expression(*node.else_expr, stream, indent + 2);
            }

            break;
        }

        default:
            write_indent(stream, indent);
            stream << "UnknownExpression\n";
            break;
        }
    }

    void AstPrinter::print_type(const Type& type, std::ostream& stream) {
        if (type.kind == TypeKind::STRUCT) {
            stream << type.struct_name;
        }
        else {
            stream << type_to_string(type.kind);
        }

        for (uint32_t i = 0; i < type.pointer_depth; ++i) {
            stream << "*";
        }
    }

    void AstPrinter::write_indent(std::ostream& stream, uint32_t indent) {
        for (uint32_t i = 0; i < indent; ++i) {
            stream << "  ";
        }
    }

} // namespace oscc::frontend