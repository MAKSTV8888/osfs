#include <oscc/codegen/bytecode_generator.h>
#include <oscc/target_model/data_model.h>

#include <cstring>

namespace oscc::codegen {

    void BytecodeGenerator::emit(shared::vm::Opcode opcode) {
        if (_current_function == nullptr) {
            return;
        }

        _current_function->instructions.push_back(oscc::vm::make_instruction(opcode));
    }

    void BytecodeGenerator::emit(shared::vm::Opcode opcode, int64_t operand) {
        if (_current_function == nullptr) {
            return;
        }

        _current_function->instructions.push_back(oscc::vm::make_instruction(opcode, operand));
    }

    size_t BytecodeGenerator::emit_jump(shared::vm::Opcode opcode) {
        if (_current_function == nullptr) {
            return 0;
        }

        const size_t index = _current_function->instructions.size();
        _current_function->instructions.push_back(oscc::vm::make_instruction(opcode, -1));
        return index;
    }

    void BytecodeGenerator::patch_jump(size_t instruction_index, int32_t target) {
        if (_current_function == nullptr) {
            return;
        }

        if (instruction_index >= _current_function->instructions.size()) {
            return;
        }

        _current_function->instructions[instruction_index].operand = target;
    }

    int32_t BytecodeGenerator::current_offset() const {
        if (_current_function == nullptr) {
            return 0;
        }

        return static_cast<int32_t>(_current_function->instructions.size());
    }

    void BytecodeGenerator::emit_float_const(float value) {
        int32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(float));
        emit(shared::vm::Opcode::PUSH_CONST, bits);
    }

    void BytecodeGenerator::emit_load_global_value(int32_t index, oscc::frontend::Type type) {
        using namespace oscc::frontend;
        emit(shared::vm::Opcode::LOAD_GLOBAL, index);
        if (type.pointer_depth || type.kind == TypeKind::FUNCTION_POINTER ||
            type.kind == TypeKind::LONG_LONG || type.kind == TypeKind::DOUBLE || type.kind == TypeKind::FLOAT) return;
        // A pointer may have written only the low bytes of a slot. Normalize
        // rather than trusting the remaining bytes left by an earlier store.
        emit(shared::vm::Opcode::I32_TO_I64);
        if (type.kind == TypeKind::CHAR || type.kind == TypeKind::SHORT || type.kind == TypeKind::BOOL)
            emit_implicit_conversion(Type{TypeKind::INT, 0}, type);
    }

    // Scalar float/int conversions are emitted explicitly so the VM can keep
    // using raw 32-bit stack slots for both integer values and float bit patterns.
    void BytecodeGenerator::emit_implicit_conversion(
        oscc::frontend::Type source_type,
        oscc::frontend::Type target_type
    ) {
        const bool source_pointer = source_type.pointer_depth > 0 || source_type.kind == oscc::frontend::TypeKind::FUNCTION_POINTER;
        const bool target_pointer = target_type.pointer_depth > 0 || target_type.kind == oscc::frontend::TypeKind::FUNCTION_POINTER;
        if (target_pointer) {
            if (!source_pointer && source_type.kind != oscc::frontend::TypeKind::LONG_LONG)
                emit(source_type.is_unsigned ? shared::vm::Opcode::U32_TO_I64 : shared::vm::Opcode::I32_TO_I64);
            return;
        }
        if (source_pointer && target_type.kind == oscc::frontend::TypeKind::LONG_LONG) return;
        if (source_pointer) {
            if (target_type.kind == oscc::frontend::TypeKind::BOOL) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                emit(shared::vm::Opcode::CMP_NE_I64);
                return;
            }
            emit(shared::vm::Opcode::I32_TO_I64);
            source_type = oscc::frontend::Type{ oscc::frontend::TypeKind::INT, 0 };
        }

        if (source_type.kind == target_type.kind && source_type.is_unsigned == target_type.is_unsigned) {
            return;
        }

        if (target_type.kind == oscc::frontend::TypeKind::DOUBLE) {
            if (source_type.kind == oscc::frontend::TypeKind::FLOAT) emit(shared::vm::Opcode::F32_TO_F64);
            else if (source_type.kind != oscc::frontend::TypeKind::DOUBLE) {
                if (source_type.kind != oscc::frontend::TypeKind::LONG_LONG)
                    emit(source_type.is_unsigned ? shared::vm::Opcode::U32_TO_I64 : shared::vm::Opcode::I32_TO_I64);
                emit(source_type.is_unsigned ? shared::vm::Opcode::U64_TO_F64 : shared::vm::Opcode::I64_TO_F64);
            }
            return;
        }
        if (source_type.kind == oscc::frontend::TypeKind::DOUBLE) {
            if (target_type.kind == oscc::frontend::TypeKind::FLOAT) {
                emit(shared::vm::Opcode::F64_TO_F32);
                return;
            }
            if (target_type.kind == oscc::frontend::TypeKind::BOOL) {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                emit(shared::vm::Opcode::F64_CMP_NE);
                return;
            }
            emit(target_type.is_unsigned ? shared::vm::Opcode::F64_TO_U64 : shared::vm::Opcode::F64_TO_I64);
            source_type = oscc::frontend::Type{ oscc::frontend::TypeKind::LONG_LONG, 0 };
            source_type.is_unsigned = target_type.is_unsigned;
        }

        const bool source_wide = source_type.kind == oscc::frontend::TypeKind::LONG_LONG;
        const bool target_wide = target_type.kind == oscc::frontend::TypeKind::LONG_LONG;
        if (target_type.kind == oscc::frontend::TypeKind::BOOL && source_wide) {
            emit(shared::vm::Opcode::PUSH_CONST, 0);
            emit(shared::vm::Opcode::CMP_NE_I64);
            return;
        }
        if (source_wide && target_type.kind == oscc::frontend::TypeKind::FLOAT) {
            emit(source_type.is_unsigned ? shared::vm::Opcode::U64_TO_F32 : shared::vm::Opcode::I64_TO_F32);
            return;
        }
        if (target_wide && source_type.kind == oscc::frontend::TypeKind::FLOAT) {
            emit(target_type.is_unsigned ? shared::vm::Opcode::F32_TO_U64 : shared::vm::Opcode::F32_TO_I64);
            return;
        }
        if (target_wide && !source_wide) {
            emit(source_type.is_unsigned ? shared::vm::Opcode::U32_TO_I64 : shared::vm::Opcode::I32_TO_I64);
            return;
        }
        if (source_wide && !target_wide) emit(shared::vm::Opcode::I32_TO_I64);

        if (target_type.kind == oscc::frontend::TypeKind::BOOL) {
            if (source_type.kind == oscc::frontend::TypeKind::FLOAT) {
                emit_float_const(0.0f);
                emit(shared::vm::Opcode::FCMP_NE);
            }
            else {
                emit(shared::vm::Opcode::PUSH_CONST, 0);
                emit(shared::vm::Opcode::CMP_NE);
            }

            return;
        }

        if (target_type.kind == oscc::frontend::TypeKind::FLOAT) {
            if (source_type.is_unsigned) {
                emit(shared::vm::Opcode::U32_TO_I64);
                emit(shared::vm::Opcode::U64_TO_F32);
            } else emit(shared::vm::Opcode::I2F);
            return;
        }

        if (source_type.kind == oscc::frontend::TypeKind::FLOAT) {
            if (target_type.is_unsigned) {
                emit(shared::vm::Opcode::F32_TO_U64);
                emit(shared::vm::Opcode::I32_TO_I64);
            } else emit(shared::vm::Opcode::F2I);
        }

        // A narrow assignment expression has the converted value, not the
        // original RHS. Normalize before duplicating/storing it so locals,
        // globals, arguments and assignment expressions agree.
        if (target_type.kind == oscc::frontend::TypeKind::CHAR ||
            target_type.kind == oscc::frontend::TypeKind::SHORT) {
            const int32_t modulus = target_type.kind == oscc::frontend::TypeKind::CHAR ? 256 : 65536;
            emit(shared::vm::Opcode::PUSH_CONST, modulus);
            emit(shared::vm::Opcode::MOD);
            emit(shared::vm::Opcode::DUP);
            emit(shared::vm::Opcode::PUSH_CONST, 0);
            emit(shared::vm::Opcode::CMP_LT);
            const size_t nonnegative = emit_jump(shared::vm::Opcode::JMP_IF_FALSE);
            emit(shared::vm::Opcode::PUSH_CONST, modulus);
            emit(shared::vm::Opcode::ADD);
            patch_jump(nonnegative, current_offset());

            if (!target_type.is_unsigned) {
                emit(shared::vm::Opcode::DUP);
                emit(shared::vm::Opcode::PUSH_CONST, modulus / 2 - 1);
                emit(shared::vm::Opcode::CMP_GT);
                const size_t in_signed_range = emit_jump(shared::vm::Opcode::JMP_IF_FALSE);
                emit(shared::vm::Opcode::PUSH_CONST, modulus);
                emit(shared::vm::Opcode::SUB);
                patch_jump(in_signed_range, current_offset());
            }
        }
    }

    uint32_t BytecodeGenerator::declare_local(const std::string& name, oscc::frontend::Type type) {
        if (_scopes.empty()) {
            push_scope();
        }

        auto& scope = _scopes.back();

        auto found = scope.find(name);
        if (found != scope.end()) {
            return found->second.bp_offset;
        }

        const uint32_t size = get_type_size(type);
        const uint32_t alignment = get_type_alignment(type);
        const uint32_t offset = (_local_memory_top + alignment - 1) & ~(alignment - 1);

        _local_memory_top = offset + size;

        LocalVar local_var{};
        local_var.bp_offset = offset;
        local_var.type = type;
        local_var.is_array = false;
        local_var.array_size = 0;

        scope.emplace(name, std::move(local_var));

        return offset;
    }

    bool BytecodeGenerator::lookup_local(const std::string& name, LocalVar& out_var) const {
        for (auto it = _scopes.rbegin(); it != _scopes.rend(); ++it) {
            auto found = it->find(name);
            if (found != it->end()) {
                out_var = found->second;
                return true;
            }
        }

        return false;
    }

    bool BytecodeGenerator::lookup_function_index(const std::string& name, int32_t& out_index) const {
        auto found = _function_indices.find(name);
        if (found == _function_indices.end()) {
            return false;
        }

        out_index = found->second;
        return true;
    }

    uint32_t BytecodeGenerator::get_type_size(oscc::frontend::Type type) const {
        uint32_t scalar_size = 0;
        if (target::current_scalar_size(type, scalar_size)) {
            return scalar_size;
        }

        switch (type.kind) {
        case oscc::frontend::TypeKind::STRUCT: {
            StructLayout layout{};
            if (lookup_struct(type.struct_name, layout)) {
                return layout.total_size;
            }
            return 0;
        }

        case oscc::frontend::TypeKind::UNION: {
            StructLayout layout{};
            if (lookup_struct(type.struct_name, layout) ||
                _union_layouts.count(type.struct_name) > 0) {
                if (_union_layouts.count(type.struct_name) > 0) {
                    return _union_layouts.at(type.struct_name).total_size;
                }
            }
            return 0;
        }

        default:
            return 4;
        }
    }

    uint32_t BytecodeGenerator::get_type_alignment(oscc::frontend::Type type) const {
        target::ScalarKind kind{};
        if (target::scalar_kind(type, kind)) return target::msvc_x64_scalar_layout(kind).alignment;
        const auto& layouts = type.kind == oscc::frontend::TypeKind::UNION ? _union_layouts : _struct_layouts;
        const auto found = layouts.find(type.struct_name);
        return found == layouts.end() ? 1u : found->second.alignment;
    }

    shared::vm::Opcode BytecodeGenerator::get_load_opcode(oscc::frontend::Type type) const {
        if (type.pointer_depth > 0 || type.kind == oscc::frontend::TypeKind::FUNCTION_POINTER) {
            return shared::vm::Opcode::LOAD_64;
        }

        switch (type.kind) {
        case oscc::frontend::TypeKind::LONG_LONG:
        case oscc::frontend::TypeKind::DOUBLE: return shared::vm::Opcode::LOAD_64;
        case oscc::frontend::TypeKind::CHAR:
            return type.is_unsigned ? shared::vm::Opcode::LOAD_U8 : shared::vm::Opcode::LOAD_I8;

        case oscc::frontend::TypeKind::BOOL:
            return shared::vm::Opcode::LOAD_U8;

        case oscc::frontend::TypeKind::SHORT:
            return type.is_unsigned ? shared::vm::Opcode::LOAD_U16 : shared::vm::Opcode::LOAD_I16;

        default:
            return shared::vm::Opcode::LOAD_32;
        }
    }

    shared::vm::Opcode BytecodeGenerator::get_store_opcode(oscc::frontend::Type type) const {
        if (type.pointer_depth > 0 || type.kind == oscc::frontend::TypeKind::FUNCTION_POINTER) {
            return shared::vm::Opcode::STORE_64;
        }

        switch (type.kind) {
        case oscc::frontend::TypeKind::LONG_LONG:
        case oscc::frontend::TypeKind::DOUBLE: return shared::vm::Opcode::STORE_64;
        case oscc::frontend::TypeKind::CHAR:
        case oscc::frontend::TypeKind::BOOL:
            return shared::vm::Opcode::STORE_8;

        case oscc::frontend::TypeKind::SHORT:
            return shared::vm::Opcode::STORE_16;

        default:
            return shared::vm::Opcode::STORE_32;
        }
    }

    bool BytecodeGenerator::is_aggregate_type(oscc::frontend::Type type) const {
        return type.pointer_depth == 0 &&
            (type.kind == oscc::frontend::TypeKind::STRUCT ||
                type.kind == oscc::frontend::TypeKind::UNION);
    }

    uint32_t BytecodeGenerator::get_index_element_size(const oscc::frontend::Expression& expression) const {
        auto element = expression.resolved_type;
        if (element.pointer_depth == 0) return 0;
        --element.pointer_depth;
        return get_type_size(element);
    }

    void BytecodeGenerator::push_scope() {
        _scopes.emplace_back();
    }

    void BytecodeGenerator::pop_scope() {
        if (!_scopes.empty()) {
            _scopes.pop_back();
        }
    }

} // namespace oscc::codegen