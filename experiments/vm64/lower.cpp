#include "lower.h"
#include "aggregate_resolver.h"

#include <oscc/target_model/data_model.h>

#include <bit>
#include <cstdint>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace oscc::experiment {
    namespace {
        using namespace frontend;
        using runtime::vm64::Opcode;
        using runtime::vm64::OwnedFunction;
        using runtime::vm64::OwnedProgram;

        bool int_type(const Type& type) {
            return type.array_extents.empty() && type.kind == TypeKind::INT && type.pointer_depth == 0 &&
                   !type.is_unsigned;
        }

        bool signed_scalar(const Type& type) {
            if (!type.array_extents.empty() || type.pointer_depth != 0 || type.is_unsigned) {
                return false;
            }
            return type.kind == TypeKind::CHAR || type.kind == TypeKind::SHORT ||
                   type.kind == TypeKind::INT || type.kind == TypeKind::LONG;
        }

        bool float_scalar(const Type& type) {
            return type.array_extents.empty() && type.kind == TypeKind::FLOAT && type.pointer_depth == 0;
        }

        bool numeric_scalar(const Type& type) {
            return signed_scalar(type) || float_scalar(type);
        }

        Opcode load_scalar(const Type& type) {
            if (float_scalar(type)) {
                return Opcode::LOAD_U32;
            }
            if (type.kind == TypeKind::CHAR) {
                return Opcode::LOAD_I8;
            }
            if (type.kind == TypeKind::SHORT) {
                return Opcode::LOAD_I16;
            }
            return Opcode::LOAD_I32;
        }

        Opcode store_scalar(const Type& type) {
            if (type.kind == TypeKind::CHAR) {
                return Opcode::STORE_8;
            }
            if (type.kind == TypeKind::SHORT) {
                return Opcode::STORE_16;
            }
            return Opcode::STORE_32;
        }

        bool scalar_pointer(const Type& type) {
            if (!type.array_extents.empty() || type.pointer_depth != 1 || type.is_unsigned) {
                return false;
            }
            return type.kind == TypeKind::CHAR || type.kind == TypeKind::SHORT ||
                   type.kind == TypeKind::INT || type.kind == TypeKind::LONG || type.kind == TypeKind::FLOAT;
        }

        uint32_t pointee_size(const Type& type) {
            switch (type.kind) {
            case TypeKind::CHAR:
                return 1;
            case TypeKind::SHORT:
                return 2;
            default:
                return 4; // int, long, float
            }
        }

        bool function_pointer(const Type& type) {
            if (type.kind != TypeKind::FUNCTION_POINTER || type.pointer_depth != 0 || !type.fn_return_type ||
                !int_type(*type.fn_return_type)) {
                return false;
            }
            for (const auto& parameter : type.fn_param_types) {
                if (!numeric_scalar(parameter) && !scalar_pointer(parameter)) {
                    return false;
                }
            }
            return true;
        }

        bool same_subset_type(const Type& a, const Type& b) {
            if (numeric_scalar(a) && numeric_scalar(b)) {
                return a.kind == b.kind;
            }
            if (scalar_pointer(a) && scalar_pointer(b)) {
                return a.kind == b.kind;
            }
            if (!function_pointer(a) || !function_pointer(b) ||
                a.fn_param_types.size() != b.fn_param_types.size()) {
                return false;
            }
            for (size_t i = 0; i < a.fn_param_types.size(); ++i) {
                const Type& left = a.fn_param_types[i];
                const Type& right = b.fn_param_types[i];
                if (left.kind != right.kind || left.pointer_depth != right.pointer_depth ||
                    left.is_unsigned != right.is_unsigned) {
                    return false;
                }
            }
            return true;
        }

        bool value_pointer(const Type& type) {
            return scalar_pointer(type) || function_pointer(type);
        }

        bool convertible_subset_type(const Type& target, const Type& source) {
            return (numeric_scalar(target) && numeric_scalar(source)) ||
                   (value_pointer(target) && value_pointer(source) && same_subset_type(target, source));
        }

        bool convertible_expression(const Type& target, const Expression& expression) {
            if (value_pointer(target) && expression.kind == ExprKind::NULLPTR_LITERAL) {
                return true;
            }
            if (signed_scalar(target) && expression.kind == ExprKind::SIZEOF_EXPR) {
                return true;
            }
            return convertible_subset_type(target, expression.resolved_type);
        }

        bool condition_type(const Type& type) {
            return numeric_scalar(type) || value_pointer(type) ||
                   (type.kind == TypeKind::VOID && type.pointer_depth == 1);
        }

        struct Local {
            Type type;
            int32_t offset;
            uint32_t array_size;
            bool global;
        };

        struct Loop {
            std::vector<size_t> break_jumps;
            std::vector<size_t> continue_jumps;
        };

        struct StringData {
            int32_t address;
            std::string bytes;
        };

        class Lowerer {
        public:
            explicit Lowerer(const Program& source) : _source(source) {
            }

            bool lower(Vm64Subset& output, std::string& error) {
                if (!_source.enums.empty()) {
                    return fail(error, "enum declarations are not supported");
                }
                // Aggregate declarations can supply types to sizeof only.
                // Validate all definitions so unsupported by-value fields or
                // cycles cannot silently become accepted declarations.
                if (!validate_aggregate_layouts(_source, error)) {
                    return false;
                }
                if (_source.functions.empty() || _source.functions.size() > static_cast<size_t>(INT32_MAX)) {
                    return fail(error, "invalid function count");
                }
                Vm64Subset lowered;
                OwnedProgram& result = lowered.program;
                const bool has_globals = !_source.globals.empty();
                if (_source.globals.size() > static_cast<size_t>((INT32_MAX - 8) / 8)) {
                    return fail(error, "global storage is too large");
                }
                // Reserve one slot for a possible global/string initializer.
                // It is removed if neither feature is needed.
                result.functions.resize(_source.functions.size() + 1);
                for (size_t i = 0; i < _source.globals.size(); ++i) {
                    const auto& global = _source.globals[i];
                    if (!global || global->is_extern || global->array_size ||
                        (!numeric_scalar(global->type) && !value_pointer(global->type))) {
                        return fail(error, "unsupported global declaration");
                    }
                    const int32_t offset = static_cast<int32_t>(8 + i * 8);
                    if (!_globals.emplace(global->name, Local{ global->type, offset, 0, true }).second) {
                        return fail(error, "duplicate global");
                    }
                }
                _data_end = 8 + static_cast<uint64_t>(_source.globals.size()) * 8;
                result.required_heap_end = _data_end;
                bool found_main = false;
                for (size_t i = 0; i < _source.functions.size(); ++i) {
                    const auto& function = _source.functions[i];
                    if (!function || function->is_extern || !function->body ||
                        !int_type(function->return_type)) {
                        return fail(error, "only defined functions returning int are supported");
                    }
                    if (!_functions.emplace(function->name, static_cast<int32_t>(i)).second) {
                        return fail(error, "duplicate function");
                    }
                    if (function->name == "main") {
                        if (!function->parameters.empty()) {
                            return fail(error, "main must have no parameters");
                        }
                        found_main = true;
                        result.entry_function = static_cast<uint32_t>(i);
                    }
                }
                if (!found_main) {
                    return fail(error, "missing main");
                }
                for (size_t i = 0; i < _source.functions.size(); ++i) {
                    if (!lower_function(*_source.functions[i], result.functions[i], error)) {
                        return false;
                    }
                }
                if (has_globals || !_strings.empty()) {
                    if (!lower_globals(result, error)) {
                        return false;
                    }
                    result.required_heap_end = (_data_end + 7) & ~uint64_t{ 7 };
                }
                else {
                    result.functions.pop_back();
                }
                output = std::move(lowered);
                error.clear();
                return true;
            }

        private:
            static bool fail(std::string& error, const char* message) {
                error = message;
                return false;
            }

            void emit(Opcode op, int32_t operand = 0) {
                _current->instructions.push_back({ op, operand });
            }

            bool emit_string_address(const std::string& bytes, std::string& error) {
                // String bytes are materialized by the synthetic initializer.
                // Keep both generated code and immediate addresses bounded.
                constexpr uint64_t max_string_bytes = 256 * 1024;
                const uint64_t remaining = max_string_bytes - _string_bytes;
                if (bytes.size() >= remaining) {
                    return fail(error, "string data limit exceeded");
                }
                const uint64_t length = static_cast<uint64_t>(bytes.size()) + 1;
                if (_data_end > static_cast<uint64_t>(INT32_MAX) ||
                    length > static_cast<uint64_t>(INT32_MAX) + 1 - _data_end) {
                    return fail(error, "string addresses exceed experimental range");
                }
                const auto address = static_cast<int32_t>(_data_end);
                _strings.push_back({ address, bytes });
                _data_end += length;
                _string_bytes += length;
                emit(Opcode::PUSH_I32, address);
                return true;
            }

            int32_t position() const {
                return static_cast<int32_t>(_current->instructions.size());
            }

            size_t jump(Opcode opcode) {
                const size_t index = _current->instructions.size();
                emit(opcode);
                return index;
            }

            void patch(size_t index, int32_t target) {
                _current->instructions[index].operand = target;
            }

            const Local* lookup(const std::string& name) const {
                for (auto scope = _scopes.rbegin(); scope != _scopes.rend(); ++scope) {
                    const auto found = scope->find(name);
                    if (found != scope->end()) {
                        return &found->second;
                    }
                }
                const auto global = _globals.find(name);
                return global == _globals.end() ? nullptr : &global->second;
            }

            void emit_address(const Local& local) {
                emit(local.global ? Opcode::PUSH_I32 : Opcode::LOCAL_ADDR, local.offset);
            }

            bool add_local(
                const std::string& name, const Type& type, std::string& error, uint32_t array_size = 0
            ) {
                if (array_size && !numeric_scalar(type)) {
                    return fail(error, "only numeric scalar arrays are supported");
                }
                if (!numeric_scalar(type) && !value_pointer(type)) {
                    return fail(error, "unsupported local or parameter type");
                }
                const uint64_t bytes = array_size ? uint64_t{ array_size } * pointee_size(type) : 8;
                const uint64_t aligned = (bytes + 7) & ~uint64_t{ 7 };
                if (aligned > INT32_MAX || _next_offset > static_cast<uint64_t>(INT32_MAX) - aligned) {
                    return fail(error, "frame too large");
                }
                const Local local{ type, static_cast<int32_t>(_next_offset), array_size, false };
                if (!_scopes.back().emplace(name, local).second) {
                    return fail(error, "duplicate local");
                }
                _next_offset += aligned;
                return true;
            }

            bool lower_globals(OwnedProgram& output, std::string& error) {
                const uint32_t main = output.entry_function;
                output.entry_function = static_cast<uint32_t>(_source.functions.size());
                _current = &output.functions.back();
                _scopes.clear();
                for (const auto& global : _source.globals) {
                    const Local& local = _globals.at(global->name);
                    // The supplied guest memory need not start zero-filled.
                    emit_address(local);
                    emit(Opcode::PUSH_I32, 0);
                    emit(Opcode::STORE_64);
                    if (!global->initializer) {
                        continue;
                    }
                    const Expression* literal = global->initializer.get();
                    if (literal->kind == ExprKind::UNARY) {
                        const auto& unary = static_cast<const UnaryExpr&>(*literal);
                        if (unary.op != UnaryOp::NEGATE || !unary.operand) {
                            return fail(error, "unsupported global initializer");
                        }
                        literal = unary.operand.get();
                        if (literal->kind != ExprKind::INT_LITERAL &&
                            literal->kind != ExprKind::CHAR_LITERAL &&
                            literal->kind != ExprKind::FLOAT_LITERAL) {
                            return fail(error, "global negation requires a numeric literal");
                        }
                    }
                    else if (literal->kind == ExprKind::IDENTIFIER && function_pointer(global->type)) {
                        const auto& name = static_cast<const IdentifierExpr&>(*literal).name;
                        if (_functions.find(name) == _functions.end() ||
                            _globals.find(name) != _globals.end()) {
                            return fail(error, "global function pointer requires a function name");
                        }
                    }
                    else if (literal->kind != ExprKind::INT_LITERAL &&
                             literal->kind != ExprKind::CHAR_LITERAL &&
                             literal->kind != ExprKind::FLOAT_LITERAL &&
                             literal->kind != ExprKind::NULLPTR_LITERAL &&
                             literal->kind != ExprKind::STRING_LITERAL) {
                        return fail(error, "only literal or function-name global initializers are supported");
                    }
                    if (!convertible_expression(global->type, *global->initializer)) {
                        return fail(error, "unsupported global initializer type");
                    }
                    emit_address(local);
                    if (!lower_expression(*global->initializer, error)) {
                        return false;
                    }
                    convert(global->initializer->resolved_type, global->type);
                    emit(value_pointer(global->type) ? Opcode::STORE_64 : store_scalar(global->type));
                }
                // Emit after global initialization so strings discovered in
                // both function bodies and global initializers are included.
                // Global initializers store addresses but do not read the data.
                for (const auto& string : _strings) {
                    for (size_t i = 0; i <= string.bytes.size(); ++i) {
                        const auto address = static_cast<int32_t>(static_cast<uint64_t>(string.address) + i);
                        const int32_t value =
                            i == string.bytes.size() ? 0 : static_cast<uint8_t>(string.bytes[i]);
                        emit(Opcode::PUSH_I32, address);
                        emit(Opcode::PUSH_I32, value);
                        emit(Opcode::STORE_8);
                    }
                }
                emit(Opcode::CALL, static_cast<int32_t>(main));
                emit(Opcode::RET);
                return true;
            }

            bool lower_function(const Function& function, OwnedFunction& output, std::string& error) {
                if (function.parameters.size() > static_cast<size_t>(INT32_MAX / 8)) {
                    return fail(error, "too many parameters");
                }
                _current = &output;
                _next_offset = 0;
                _scopes.clear();
                _loops.clear();
                _scopes.emplace_back();
                for (const auto& parameter : function.parameters) {
                    if (!add_local(parameter.name, parameter.type, error)) {
                        return false;
                    }
                }
                output.parameter_count = static_cast<uint32_t>(function.parameters.size());
                if (function.body->statements.empty() || !function.body->statements.back() ||
                    function.body->statements.back()->kind != StmtKind::RETURN) {
                    return fail(error, "function must end with an explicit return");
                }
                // The function body shares its scope with parameters, as in C.
                if (!lower_statements(function.body->statements, error)) {
                    return false;
                }
                output.frame_size = _next_offset;
                return true;
            }

            bool lower_statements(const std::vector<StmtPtr>& statements, std::string& error) {
                for (const auto& statement : statements) {
                    if (!statement) {
                        return fail(error, "missing statement");
                    }
                    if (!lower_statement(*statement, error)) {
                        return false;
                    }
                }
                return true;
            }

            void convert(const Type& source, const Type& target) {
                if (float_scalar(source) && signed_scalar(target)) {
                    emit(Opcode::F32_TO_I32);
                }
                else if (signed_scalar(source) && float_scalar(target)) {
                    emit(Opcode::I32_TO_F32);
                }
            }

            bool lower_condition(const Expression& expression, std::string& error) {
                if (!condition_type(expression.resolved_type) || !lower_expression(expression, error)) {
                    return false;
                }
                if (float_scalar(expression.resolved_type)) {
                    emit(Opcode::PUSH_I32, 0); // float positive zero bits
                    emit(Opcode::CMP_NE_F32);
                }
                return true;
            }

            bool lower_direct_value(const Expression& expression, std::string& error) {
                if (expression.kind != ExprKind::SIZEOF_EXPR) {
                    return lower_expression(expression, error);
                }
                const auto& size = static_cast<const SizeofExpr&>(expression);
                // This experimental subset only admits direct conversions of
                // sizeof to signed scalars, within the checked int32 range.
                const Type* type_ptr = &size.target_type;
                uint64_t array_size = 0;
                if (size.target_expr) {
                    // Only identifiers are supported here. Do not lower the
                    // operand: sizeof never evaluates it. Array metadata lives
                    // in the local symbol, not in the frontend Type.
                    if (size.target_expr->kind != ExprKind::IDENTIFIER) {
                        return fail(error, "only sizeof identifier expressions are supported");
                    }
                    const auto& identifier = static_cast<const IdentifierExpr&>(*size.target_expr);
                    const Local* local = lookup(identifier.name);
                    if (!local) {
                        return fail(error, "unknown sizeof identifier");
                    }
                    type_ptr = &local->type;
                    array_size = local->array_size;
                }
                const Type& type = *type_ptr;
                uint64_t byte_size = 0;
                if (array_size) {
                    if (!numeric_scalar(type)) {
                        return fail(error, "unsupported sizeof array type");
                    }
                    byte_size = array_size * pointee_size(type);
                }
                else if (type.pointer_depth == 0 &&
                         (type.kind == TypeKind::STRUCT || type.kind == TypeKind::UNION)) {
                    target::AggregateLayout layout;
                    if (!resolve_aggregate_layout(_source, type.kind, type.struct_name, layout, error)) {
                        return false;
                    }
                    byte_size = layout.size;
                }
                else {
                    if (type.pointer_depth == 0 && !numeric_scalar(type) && !function_pointer(type)) {
                        return fail(error, "unsupported sizeof type");
                    }
                    target::ScalarKind kind{};
                    if (!target::scalar_kind(type, kind)) {
                        return fail(error, "unsupported sizeof type");
                    }
                    byte_size = target::msvc_x64_scalar_layout(kind).size;
                }
                // Do not truncate sizes outside this subset's int32 range.
                if (byte_size > static_cast<uint64_t>(INT32_MAX)) {
                    return fail(error, "sizeof exceeds experimental int range");
                }
                emit(Opcode::PUSH_I32, static_cast<int32_t>(byte_size));
                return true;
            }

            bool lower_statement(const Statement& statement, std::string& error) {
                switch (statement.kind) {
                case StmtKind::BLOCK: {
                    const auto& block = static_cast<const BlockStmt&>(statement);
                    _scopes.emplace_back();
                    const bool ok = lower_statements(block.statements, error);
                    _scopes.pop_back();
                    return ok;
                }
                case StmtKind::DECL_GROUP: {
                    const auto& group = static_cast<const DeclGroupStmt&>(statement);
                    for (const auto& declaration : group.declarations) {
                        if (declaration && !lower_statement(*declaration, error)) {
                            return false;
                        }
                    }
                    return true;
                }
                case StmtKind::VAR_DECL: {
                    const auto& variable = static_cast<const VarDeclStmt&>(statement);
                    if (variable.is_static) {
                        return fail(error, "static variables are not supported");
                    }
                    if (variable.array_size) {
                        if (variable.initializer) {
                            return fail(error, "array initializer is not supported");
                        }
                        return add_local(variable.name, variable.type, error, variable.array_size);
                    }
                    if (!variable.initializer ||
                        !convertible_expression(variable.type, *variable.initializer) ||
                        (variable.initializer->kind == ExprKind::SIZEOF_EXPR &&
                         !signed_scalar(variable.type))) {
                        return fail(error, "unsupported variable declaration or initializer");
                    }
                    if (!add_local(variable.name, variable.type, error)) {
                        return false;
                    }
                    const Local* local = lookup(variable.name);
                    emit_address(*local);
                    if (!lower_direct_value(*variable.initializer, error)) {
                        return false;
                    }
                    convert(variable.initializer->resolved_type, variable.type);
                    emit(value_pointer(variable.type) ? Opcode::STORE_64 : store_scalar(variable.type));
                    return true;
                }
                case StmtKind::EXPR_STMT: {
                    const auto& expr = static_cast<const ExprStmt&>(statement);
                    if (!expr.expression) {
                        return true;
                    }
                    if (!lower_expression(*expr.expression, error)) {
                        return false;
                    }
                    emit(Opcode::POP);
                    return true;
                }
                case StmtKind::IF: {
                    const auto& branch = static_cast<const IfStmt&>(statement);
                    if (!branch.condition || !branch.then_branch ||
                        !condition_type(branch.condition->resolved_type)) {
                        return fail(error, "unsupported if condition");
                    }
                    if (!lower_condition(*branch.condition, error)) {
                        return false;
                    }
                    const size_t false_jump = jump(Opcode::JMP_IF_FALSE);
                    if (!lower_statement(*branch.then_branch, error)) {
                        return false;
                    }
                    if (branch.else_branch) {
                        const size_t end_jump = jump(Opcode::JMP);
                        patch(false_jump, position());
                        if (!lower_statement(*branch.else_branch, error)) {
                            return false;
                        }
                        patch(end_jump, position());
                    }
                    else {
                        patch(false_jump, position());
                    }
                    return true;
                }
                case StmtKind::WHILE: {
                    const auto& loop = static_cast<const WhileStmt&>(statement);
                    if (!loop.condition || !loop.body || !condition_type(loop.condition->resolved_type)) {
                        return fail(error, "unsupported while condition");
                    }
                    const int32_t start = position();
                    if (!lower_condition(*loop.condition, error)) {
                        return false;
                    }
                    const size_t exit = jump(Opcode::JMP_IF_FALSE);
                    _loops.push_back({});
                    if (!lower_statement(*loop.body, error)) {
                        return false;
                    }
                    emit(Opcode::JMP, start);
                    const int32_t end = position();
                    patch(exit, end);
                    for (size_t index : _loops.back().break_jumps) {
                        patch(index, end);
                    }
                    for (size_t index : _loops.back().continue_jumps) {
                        patch(index, start);
                    }
                    _loops.pop_back();
                    return true;
                }
                case StmtKind::DO_WHILE: {
                    const auto& loop = static_cast<const DoWhileStmt&>(statement);
                    if (!loop.condition || !loop.body || !condition_type(loop.condition->resolved_type)) {
                        return fail(error, "unsupported do-while condition");
                    }
                    const int32_t start = position();
                    _loops.push_back({});
                    if (!lower_statement(*loop.body, error)) {
                        return false;
                    }
                    const int32_t condition = position();
                    if (!lower_condition(*loop.condition, error)) {
                        return false;
                    }
                    emit(Opcode::JMP_IF_TRUE, start);
                    const int32_t end = position();
                    for (size_t index : _loops.back().break_jumps) {
                        patch(index, end);
                    }
                    for (size_t index : _loops.back().continue_jumps) {
                        patch(index, condition);
                    }
                    _loops.pop_back();
                    return true;
                }
                case StmtKind::FOR: {
                    const auto& loop = static_cast<const ForStmt&>(statement);
                    if (!loop.body || (loop.condition && !condition_type(loop.condition->resolved_type))) {
                        return fail(error, "unsupported for condition");
                    }
                    _scopes.emplace_back();
                    if (loop.init && !lower_statement(*loop.init, error)) {
                        return false;
                    }
                    const int32_t condition = position();
                    if (loop.condition) {
                        if (!lower_condition(*loop.condition, error)) {
                            return false;
                        }
                    }
                    else {
                        emit(Opcode::PUSH_I32, 1);
                    }
                    const size_t exit = jump(Opcode::JMP_IF_FALSE);
                    _loops.push_back({});
                    if (!lower_statement(*loop.body, error)) {
                        return false;
                    }
                    const int32_t update = position();
                    if (loop.update) {
                        if (!lower_expression(*loop.update, error)) {
                            return false;
                        }
                        emit(Opcode::POP);
                    }
                    emit(Opcode::JMP, condition);
                    const int32_t end = position();
                    patch(exit, end);
                    for (size_t index : _loops.back().break_jumps) {
                        patch(index, end);
                    }
                    for (size_t index : _loops.back().continue_jumps) {
                        patch(index, update);
                    }
                    _loops.pop_back();
                    _scopes.pop_back();
                    return true;
                }
                case StmtKind::BREAK:
                    if (_loops.empty()) {
                        return fail(error, "break outside loop");
                    }
                    _loops.back().break_jumps.push_back(jump(Opcode::JMP));
                    return true;
                case StmtKind::CONTINUE:
                    if (_loops.empty()) {
                        return fail(error, "continue outside loop");
                    }
                    _loops.back().continue_jumps.push_back(jump(Opcode::JMP));
                    return true;
                case StmtKind::RETURN: {
                    const auto& ret = static_cast<const ReturnStmt&>(statement);
                    if (!ret.value || (!numeric_scalar(ret.value->resolved_type) &&
                                       ret.value->kind != ExprKind::SIZEOF_EXPR)) {
                        return fail(error, "unsupported return type");
                    }
                    if (!lower_direct_value(*ret.value, error)) {
                        return false;
                    }
                    convert(ret.value->resolved_type, Type{ TypeKind::INT, 0 });
                    emit(Opcode::RET);
                    return true;
                }
                default:
                    return fail(error, "unsupported statement");
                }
            }

            bool lower_address(const Expression& expression, std::string& error) {
                if (expression.kind == ExprKind::IDENTIFIER) {
                    const auto& name = static_cast<const IdentifierExpr&>(expression).name;
                    const Local* local = lookup(name);
                    if (!local || local->array_size ||
                        !same_subset_type(local->type, expression.resolved_type)) {
                        return fail(error, "unsupported assignment target");
                    }
                    emit_address(*local);
                    return true;
                }
                if (expression.kind == ExprKind::INDEX) {
                    const auto& index = static_cast<const IndexExpr&>(expression);
                    if (!index.base || !index.index || !scalar_pointer(index.base->resolved_type) ||
                        !signed_scalar(index.index->resolved_type) ||
                        !numeric_scalar(expression.resolved_type) ||
                        expression.resolved_type.kind != index.base->resolved_type.kind) {
                        return fail(error, "unsupported array index");
                    }
                    if (!lower_expression(*index.base, error) || !lower_expression(*index.index, error)) {
                        return false;
                    }
                    emit(Opcode::PUSH_I32, static_cast<int32_t>(pointee_size(index.base->resolved_type)));
                    emit(Opcode::MUL_I64);
                    emit(Opcode::ADD_I64);
                    return true;
                }
                if (expression.kind == ExprKind::UNARY) {
                    const auto& unary = static_cast<const UnaryExpr&>(expression);
                    if (unary.op == UnaryOp::DEREFERENCE && unary.operand &&
                        scalar_pointer(unary.operand->resolved_type) &&
                        numeric_scalar(expression.resolved_type) &&
                        unary.operand->resolved_type.kind == expression.resolved_type.kind) {
                        return lower_expression(*unary.operand, error);
                    }
                }
                return fail(error, "unsupported assignment target");
            }

            bool lower_expression(const Expression& expression, std::string& error) {
                switch (expression.kind) {
                case ExprKind::ASSIGNMENT: {
                    const auto& assignment = static_cast<const AssignmentExpr&>(expression);
                    if (assignment.is_compound) {
                        if (!assignment.target || !assignment.value ||
                            !numeric_scalar(assignment.target->resolved_type) ||
                            !numeric_scalar(assignment.value->resolved_type) ||
                            !numeric_scalar(assignment.operation_type)) {
                            return fail(error, "unsupported compound assignment types in experimental VM64");
                        }
                        const bool floating = float_scalar(assignment.operation_type);
                        Opcode op;
                        switch (assignment.compound_op) {
                        case BinaryOp::ADD: op = floating ? Opcode::ADD_F32 : Opcode::ADD_I32; break;
                        case BinaryOp::SUB: op = floating ? Opcode::SUB_F32 : Opcode::SUB_I32; break;
                        case BinaryOp::MUL: op = floating ? Opcode::MUL_F32 : Opcode::MUL_I32; break;
                        case BinaryOp::DIV: op = floating ? Opcode::DIV_F32 : Opcode::DIV_I32; break;
                        case BinaryOp::MOD:
                            if (floating) return fail(error, "unsupported floating modulo");
                            op = Opcode::MOD_I32;
                            break;
                        default: return fail(error, "unsupported compound operator in experimental VM64");
                        }
                        if (!lower_address(*assignment.target, error)) return false;
                        emit(Opcode::DUP);
                        emit(Opcode::DUP);
                        emit(load_scalar(assignment.target->resolved_type));
                        convert(assignment.target->resolved_type, assignment.operation_type);
                        if (!lower_expression(*assignment.value, error)) return false;
                        convert(assignment.value->resolved_type, assignment.operation_type);
                        emit(op);
                        convert(assignment.operation_type, assignment.target->resolved_type);
                        emit(store_scalar(assignment.target->resolved_type));
                        emit(load_scalar(assignment.target->resolved_type));
                        return true;
                    }
                    if (!assignment.target || !assignment.value ||
                        !convertible_expression(assignment.target->resolved_type, *assignment.value)) {
                        return fail(error, "unsupported assignment types");
                    }
                    if (!lower_address(*assignment.target, error)) {
                        return false;
                    }
                    // Store consumes the address and value. Keep a duplicate
                    // address so the assignment expression returns the stored value.
                    emit(Opcode::DUP);
                    if (!lower_expression(*assignment.value, error)) {
                        return false;
                    }
                    convert(assignment.value->resolved_type, assignment.target->resolved_type);
                    const bool pointer = value_pointer(assignment.target->resolved_type);
                    emit(pointer ? Opcode::STORE_64 : store_scalar(assignment.target->resolved_type));
                    emit(pointer ? Opcode::LOAD_64 : load_scalar(assignment.target->resolved_type));
                    return true;
                }
                case ExprKind::UPDATE: {
                    const auto& update = static_cast<const UpdateExpr&>(expression);
                    if (!update.target || !numeric_scalar(update.target->resolved_type)) {
                        return fail(error, "unsupported update target");
                    }
                    const bool post =
                        update.op == UpdateOp::POST_INCREMENT || update.op == UpdateOp::POST_DECREMENT;
                    const bool increment =
                        update.op == UpdateOp::POST_INCREMENT || update.op == UpdateOp::PRE_INCREMENT;
                    if (!lower_address(*update.target, error)) {
                        return false;
                    }
                    if (post) {
                        emit(Opcode::DUP);
                        emit(load_scalar(update.target->resolved_type));
                        emit(Opcode::SWAP);
                    }
                    else {
                        emit(Opcode::DUP);
                    }
                    emit(Opcode::DUP);
                    emit(load_scalar(update.target->resolved_type));
                    if (float_scalar(update.target->resolved_type)) {
                        emit(Opcode::PUSH_I32, std::bit_cast<int32_t>(1.0f));
                        emit(increment ? Opcode::ADD_F32 : Opcode::SUB_F32);
                    }
                    else {
                        emit(Opcode::PUSH_I32, 1);
                        emit(increment ? Opcode::ADD_I32 : Opcode::SUB_I32);
                    }
                    emit(store_scalar(update.target->resolved_type));
                    if (!post) {
                        emit(load_scalar(update.target->resolved_type));
                    }
                    return true;
                }
                case ExprKind::NULLPTR_LITERAL:
                    emit(Opcode::PUSH_I32, 0);
                    return true;
                case ExprKind::STRING_LITERAL:
                    return emit_string_address(
                        static_cast<const StringLiteralExpr&>(expression).value, error
                    );
                case ExprKind::FLOAT_LITERAL: {
                    const float value = static_cast<const FloatLiteralExpr&>(expression).value;
                    emit(Opcode::PUSH_U32, std::bit_cast<int32_t>(value));
                    return true;
                }
                case ExprKind::CHAR_LITERAL: {
                    const auto value = static_cast<const CharLiteralExpr&>(expression).value;
                    const uint8_t bits = static_cast<uint8_t>(value);
                    const int32_t extended = bits < 128 ? bits : static_cast<int32_t>(bits) - 256;
                    emit(Opcode::PUSH_I32, extended);
                    return true;
                }
                case ExprKind::INT_LITERAL: {
                    const auto value = static_cast<const IntLiteralExpr&>(expression).value;
                    if (!signed_scalar(expression.resolved_type)) {
                        return fail(error, "integer literal type unsupported in experimental VM64");
                    }
                    if (value < INT32_MIN || value > INT32_MAX) {
                        return fail(error, "integer literal outside int range");
                    }
                    emit(Opcode::PUSH_I32, static_cast<int32_t>(value));
                    return true;
                }
                case ExprKind::IDENTIFIER: {
                    const auto& name = static_cast<const IdentifierExpr&>(expression).name;
                    const Local* local = lookup(name);
                    if (!local) {
                        const auto function = _functions.find(name);
                        if (function == _functions.end() || !function_pointer(expression.resolved_type)) {
                            return fail(error, "unknown or unsupported identifier");
                        }
                        emit(Opcode::FUNCTION_ADDR, function->second);
                        return true;
                    }
                    if (local->array_size) {
                        if (!scalar_pointer(expression.resolved_type) ||
                            expression.resolved_type.kind != local->type.kind) {
                            return fail(error, "unsupported array type");
                        }
                        emit_address(*local);
                        return true;
                    }
                    if (!same_subset_type(local->type, expression.resolved_type)) {
                        return fail(error, "unsupported identifier type");
                    }
                    emit_address(*local);
                    emit(value_pointer(local->type) ? Opcode::LOAD_64 : load_scalar(local->type));
                    return true;
                }
                case ExprKind::INDEX:
                    if (!lower_address(expression, error)) {
                        return false;
                    }
                    emit(load_scalar(expression.resolved_type));
                    return true;
                case ExprKind::UNARY: {
                    const auto& unary = static_cast<const UnaryExpr&>(expression);
                    if (!unary.operand) {
                        return fail(error, "missing unary operand");
                    }
                    if (unary.op == UnaryOp::ADDRESS_OF && unary.operand->kind == ExprKind::INDEX &&
                        scalar_pointer(expression.resolved_type) &&
                        expression.resolved_type.kind == unary.operand->resolved_type.kind) {
                        return lower_address(*unary.operand, error);
                    }
                    if (unary.op == UnaryOp::ADDRESS_OF && unary.operand->kind == ExprKind::IDENTIFIER) {
                        const auto& name = static_cast<const IdentifierExpr&>(*unary.operand).name;
                        const Local* local = lookup(name);
                        if (!local || local->array_size || !numeric_scalar(local->type) ||
                            !scalar_pointer(expression.resolved_type) ||
                            local->type.kind != expression.resolved_type.kind) {
                            return fail(error, "unsupported address operand");
                        }
                        emit_address(*local);
                        return true;
                    }
                    if (unary.op == UnaryOp::DEREFERENCE && scalar_pointer(unary.operand->resolved_type) &&
                        numeric_scalar(expression.resolved_type) &&
                        unary.operand->resolved_type.kind == expression.resolved_type.kind) {
                        if (!lower_expression(*unary.operand, error)) {
                            return false;
                        }
                        emit(load_scalar(expression.resolved_type));
                        return true;
                    }
                    if (unary.op == UnaryOp::NOT && condition_type(unary.operand->resolved_type)) {
                        if (!lower_condition(*unary.operand, error)) {
                            return false;
                        }
                        emit(Opcode::NOT);
                        return true;
                    }
                    if (unary.op == UnaryOp::NEGATE && float_scalar(unary.operand->resolved_type)) {
                        if (!lower_expression(*unary.operand, error)) {
                            return false;
                        }
                        // Flip the IEEE sign bit: subtracting from positive zero
                        // would produce the wrong sign for +0 and can alter NaNs.
                        emit(Opcode::PUSH_U32, std::bit_cast<int32_t>(uint32_t{ 0x80000000u }));
                        emit(Opcode::BIT_XOR_U32);
                        return true;
                    }
                    if (unary.op == UnaryOp::NEGATE && signed_scalar(unary.operand->resolved_type)) {
                        emit(Opcode::PUSH_I32, 0);
                        if (!lower_expression(*unary.operand, error)) {
                            return false;
                        }
                        emit(Opcode::SUB_I32);
                        return true;
                    }
                    return fail(error, "unsupported unary expression");
                }
                case ExprKind::BINARY: {
                    const auto& comma = static_cast<const BinaryExpr&>(expression);
                    if (comma.op == BinaryOp::COMMA) {
                        if (!comma.left || !comma.right || !lower_expression(*comma.left, error)) return false;
                        emit(Opcode::POP);
                        return lower_expression(*comma.right, error);
                    }
                    const auto& binary = static_cast<const BinaryExpr&>(expression);
                    if (!binary.left || !binary.right) {
                        return fail(error, "missing binary operand");
                    }
                    const bool left_pointer = value_pointer(binary.left->resolved_type);
                    const bool right_pointer = value_pointer(binary.right->resolved_type);
                    const bool left_null = binary.left->kind == ExprKind::NULLPTR_LITERAL;
                    const bool right_null = binary.right->kind == ExprKind::NULLPTR_LITERAL;
                    if (((left_pointer && right_pointer &&
                          same_subset_type(binary.left->resolved_type, binary.right->resolved_type)) ||
                         (left_pointer && right_null) || (left_null && right_pointer)) &&
                        (binary.op == BinaryOp::EQ || binary.op == BinaryOp::NEQ)) {
                        if (!lower_expression(*binary.left, error) ||
                            !lower_expression(*binary.right, error)) {
                            return false;
                        }
                        emit(binary.op == BinaryOp::EQ ? Opcode::CMP_EQ : Opcode::CMP_NE);
                        return true;
                    }
                    if (scalar_pointer(binary.left->resolved_type) &&
                        signed_scalar(binary.right->resolved_type) &&
                        (binary.op == BinaryOp::ADD || binary.op == BinaryOp::SUB)) {
                        if (!lower_expression(*binary.left, error) ||
                            !lower_expression(*binary.right, error)) {
                            return false;
                        }
                        emit(
                            Opcode::PUSH_I32, static_cast<int32_t>(pointee_size(binary.left->resolved_type))
                        );
                        emit(Opcode::MUL_I64);
                        emit(binary.op == BinaryOp::ADD ? Opcode::ADD_I64 : Opcode::SUB_I64);
                        return true;
                    }
                    if (scalar_pointer(binary.right->resolved_type) &&
                        signed_scalar(binary.left->resolved_type) && binary.op == BinaryOp::ADD) {
                        if (!lower_expression(*binary.left, error)) {
                            return false;
                        }
                        emit(
                            Opcode::PUSH_I32, static_cast<int32_t>(pointee_size(binary.right->resolved_type))
                        );
                        emit(Opcode::MUL_I64);
                        if (!lower_expression(*binary.right, error)) {
                            return false;
                        }
                        emit(Opcode::ADD_I64);
                        return true;
                    }
                    if (binary.op == BinaryOp::AND || binary.op == BinaryOp::OR) {
                        if (!condition_type(binary.left->resolved_type) ||
                            !condition_type(binary.right->resolved_type)) {
                            return fail(error, "unsupported logical operand");
                        }
                        if (!lower_condition(*binary.left, error)) {
                            return false;
                        }
                        const bool is_and = binary.op == BinaryOp::AND;
                        const size_t shortcut = jump(is_and ? Opcode::JMP_IF_FALSE : Opcode::JMP_IF_TRUE);
                        if (!lower_condition(*binary.right, error)) {
                            return false;
                        }
                        emit(Opcode::NOT);
                        emit(Opcode::NOT);
                        const size_t end = jump(Opcode::JMP);
                        patch(shortcut, position());
                        emit(Opcode::PUSH_I32, is_and ? 0 : 1);
                        patch(end, position());
                        return true;
                    }
                    if (!numeric_scalar(binary.left->resolved_type) ||
                        !numeric_scalar(binary.right->resolved_type)) {
                        return fail(error, "unsupported binary operand types");
                    }
                    if (float_scalar(binary.left->resolved_type) ||
                        float_scalar(binary.right->resolved_type)) {
                        Opcode float_op;
                        bool swap_float = false;
                        switch (binary.op) {
                        case BinaryOp::ADD:
                            float_op = Opcode::ADD_F32;
                            break;
                        case BinaryOp::SUB:
                            float_op = Opcode::SUB_F32;
                            break;
                        case BinaryOp::MUL:
                            float_op = Opcode::MUL_F32;
                            break;
                        case BinaryOp::DIV:
                            float_op = Opcode::DIV_F32;
                            break;
                        case BinaryOp::EQ:
                            float_op = Opcode::CMP_EQ_F32;
                            break;
                        case BinaryOp::NEQ:
                            float_op = Opcode::CMP_NE_F32;
                            break;
                        case BinaryOp::LT:
                            float_op = Opcode::CMP_LT_F32;
                            break;
                        case BinaryOp::GT:
                            float_op = Opcode::CMP_LT_F32;
                            swap_float = true;
                            break;
                        case BinaryOp::LTE:
                            float_op = Opcode::CMP_LE_F32;
                            break;
                        case BinaryOp::GTE:
                            float_op = Opcode::CMP_LE_F32;
                            swap_float = true;
                            break;
                        default:
                            return fail(error, "unsupported float operator");
                        }
                        const Type float_type{ TypeKind::FLOAT, 0 };
                        if (!lower_expression(*binary.left, error)) {
                            return false;
                        }
                        convert(binary.left->resolved_type, float_type);
                        if (!lower_expression(*binary.right, error)) {
                            return false;
                        }
                        convert(binary.right->resolved_type, float_type);
                        if (swap_float) {
                            emit(Opcode::SWAP);
                        }
                        emit(float_op);
                        return true;
                    }
                    Opcode op;
                    bool swap = false;
                    bool invert = false;
                    switch (binary.op) {
                    case BinaryOp::ADD:
                        op = Opcode::ADD_I32;
                        break;
                    case BinaryOp::SUB:
                        op = Opcode::SUB_I32;
                        break;
                    case BinaryOp::MUL:
                        op = Opcode::MUL_I32;
                        break;
                    case BinaryOp::DIV:
                        op = Opcode::DIV_I32;
                        break;
                    case BinaryOp::MOD:
                        op = Opcode::MOD_I32;
                        break;
                    case BinaryOp::EQ:
                        op = Opcode::CMP_EQ;
                        break;
                    case BinaryOp::NEQ:
                        op = Opcode::CMP_NE;
                        break;
                    case BinaryOp::LT:
                        op = Opcode::CMP_LT_I32;
                        break;
                    case BinaryOp::GT:
                        op = Opcode::CMP_LT_I32;
                        swap = true;
                        break;
                    case BinaryOp::LTE:
                        op = Opcode::CMP_LT_I32;
                        swap = true;
                        invert = true;
                        break;
                    case BinaryOp::GTE:
                        op = Opcode::CMP_LT_I32;
                        invert = true;
                        break;
                    default:
                        return fail(error, "unsupported binary operator");
                    }
                    if (!lower_expression(*binary.left, error) || !lower_expression(*binary.right, error)) {
                        return false;
                    }
                    if (swap) {
                        emit(Opcode::SWAP);
                    }
                    emit(op);
                    if (invert) {
                        emit(Opcode::NOT);
                    }
                    return true;
                }
                case ExprKind::CALL: {
                    const auto& call = static_cast<const CallExpr&>(expression);
                    const auto found = _functions.find(call.callee);
                    const Function* direct = nullptr;
                    const Local* indirect = nullptr;
                    const Type* signature = nullptr;
                    if (call.callee_expr) {
                        signature = &call.callee_expr->resolved_type;
                    }
                    else if (found != _functions.end()) {
                        direct = _source.functions[static_cast<size_t>(found->second)].get();
                    }
                    else {
                        indirect = lookup(call.callee);
                        if (indirect) {
                            signature = &indirect->type;
                        }
                    }
                    if (!direct && (!signature || !function_pointer(*signature))) {
                        return fail(error, "unsupported call target");
                    }
                    const size_t parameter_count =
                        direct ? direct->parameters.size() : signature->fn_param_types.size();
                    if (call.arguments.size() != parameter_count) {
                        return fail(error, "wrong argument count");
                    }
                    for (size_t i = 0; i < call.arguments.size(); ++i) {
                        const Type& parameter =
                            direct ? direct->parameters[i].type : signature->fn_param_types[i];
                        if (!call.arguments[i] || !convertible_expression(parameter, *call.arguments[i])) {
                            return fail(error, "unsupported argument type");
                        }
                        if (!lower_expression(*call.arguments[i], error)) {
                            return false;
                        }
                        convert(call.arguments[i]->resolved_type, parameter);
                    }
                    if (direct) {
                        emit(Opcode::CALL, found->second);
                    }
                    else {
                        // CALL_INDIRECT consumes the function value after the
                        // arguments, matching the VM64 stack convention.
                        if (call.callee_expr) {
                            if (!lower_expression(*call.callee_expr, error)) {
                                return false;
                            }
                        }
                        else {
                            emit_address(*indirect);
                            emit(Opcode::LOAD_64);
                        }
                        emit(Opcode::CALL_INDIRECT);
                    }
                    return true;
                }
                default:
                    return fail(error, "unsupported expression");
                }
            }

            const Program& _source;
            std::unordered_map<std::string, int32_t> _functions;
            std::unordered_map<std::string, Local> _globals;
            std::vector<std::unordered_map<std::string, Local>> _scopes;
            std::vector<Loop> _loops;
            std::vector<StringData> _strings;
            OwnedFunction* _current = nullptr;
            uint64_t _next_offset = 0;
            uint64_t _data_end = 8;
            uint64_t _string_bytes = 0;
        };
    } // namespace

    bool lower_vm64_subset(const frontend::Program& program, Vm64Subset& output, std::string& error) {
        return Lowerer(program).lower(output, error);
    }
} // namespace oscc::experiment
