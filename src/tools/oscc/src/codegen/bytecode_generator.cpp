#include <oscc/codegen/bytecode_generator.h>

#include <cstring>

namespace oscc::codegen {

    oscc::vm::BytecodeModule BytecodeGenerator::generate(const oscc::frontend::Program& program) {
        _module = {};
        _current_function = nullptr;
        _current_return_type = oscc::frontend::Type{ oscc::frontend::TypeKind::VOID, 0 };
        _function_indices.clear();
        _scopes.clear();
        _local_memory_top = 0;
        _loops.clear();
        _global_vars.clear();
        _program = &program;
        _string_table.clear();
        _struct_layouts.clear();
        _union_layouts.clear();
        _enum_constants.clear();
        _next_global_index = 0;

        collect_structs(program);
        collect_enums(program);
        collect_unions(program);

        for (size_t i = 0; i < program.functions.size(); ++i) {
            if (!program.functions[i]) {
                continue;
            }

            _function_indices.emplace(program.functions[i]->name, static_cast<int32_t>(i));
        }

        _module.global_indices.resize(program.globals.size());
        _module.global_sizes.resize(program.globals.size());
        _module.global_byte_sizes.resize(program.globals.size());
        for (size_t i = 0; i < program.globals.size(); ++i) {
            if (!program.globals[i]) {
                continue;
            }

            GlobalVarInfo global_var{};
            const auto& g = *program.globals[i];
            const uint64_t bytes = uint64_t{get_type_size(g.type)} * (g.array_size ? g.array_size : 1);
            const uint32_t slots = (g.array_size || is_aggregate_type(g.type)) ? static_cast<uint32_t>((bytes + 7) / 8) : 1;
            global_var.index = _next_global_index;
            global_var.type = g.type;
            global_var.is_array = g.array_size != 0;
            global_var.array_size = g.array_size;
            _module.global_indices[i] = static_cast<uint32_t>(_next_global_index);
            _module.global_sizes[i] = slots;
            _module.global_byte_sizes[i] = static_cast<uint32_t>(bytes);
            _next_global_index += slots;
            _global_vars.emplace(g.name, std::move(global_var));
        }
        _module.named_global_slot_count = static_cast<uint32_t>(_next_global_index);

        for (const auto& function : program.functions) {
            if (function && !function->is_extern) {
                generate_function(*function);
            }
        }

        // Generate hidden @init function for global variables
        bool needs_init = false;
        for (const auto& g : program.globals) {
            if (g && !g->is_extern) {
                needs_init = true;
                break;
            }
        }

        if (needs_init) {
            oscc::vm::BytecodeFunction init_func;
            init_func.name = "@init";
            init_func.parameter_count = 0;
            _module.functions.push_back(std::move(init_func));

            _current_function = &_module.functions.back();
            _current_return_type = oscc::frontend::Type{ oscc::frontend::TypeKind::VOID, 0 };
            _scopes.clear();
            _local_memory_top = 0;
            _loops.clear();

            push_scope();

            for (size_t i = 0; i < program.globals.size(); ++i) {
                const auto& global = program.globals[i];
                if (!global || global->is_extern || global->array_size || is_aggregate_type(global->type)) {
                    continue;
                }

                if (global->initializer) {
                    generate_expression_as(*global->initializer, global->type);
                }
                else {
                    emit(shared::vm::Opcode::PUSH_CONST, 0);
                }

                emit(shared::vm::Opcode::STORE_GLOBAL, _module.global_indices[i]);
            }

            emit(shared::vm::Opcode::PUSH_CONST, 0);
            emit(shared::vm::Opcode::RET);

            const uint32_t aligned_frame_size = (_local_memory_top + 7) & ~7u;
            _current_function->frame_size = aligned_frame_size;

            pop_scope();

            _module.init_function_index = static_cast<int32_t>(_module.functions.size() - 1);
            _current_function = nullptr;
        }

        _module.global_slot_count = static_cast<uint32_t>(_next_global_index);
        return _module;
    }

    const std::vector<std::string>& BytecodeGenerator::get_string_table() const {
        return _string_table;
    }

    void BytecodeGenerator::generate_function(const oscc::frontend::Function& function) {
        oscc::vm::BytecodeFunction bytecode_function;
        bytecode_function.name = function.name;
        bytecode_function.parameter_count = static_cast<uint32_t>(function.parameters.size());

        _module.functions.push_back(std::move(bytecode_function));
        _current_function = &_module.functions.back();
        _current_return_type = function.return_type;

        _scopes.clear();
        _local_memory_top = 0;
        _loops.clear();

        push_scope();

        for (const auto& parameter : function.parameters) {
            // The migrating VM passes each scalar in an eight-byte frame slot.
            // Narrow parameters continue to read their low bytes.
            const uint32_t offset = declare_local(parameter.name, parameter.type);
            if (_local_memory_top < offset + 8) {
                _local_memory_top = offset + 8;
            }
        }

        if (function.body) {
            generate_statement(*function.body);
        }

        if (_current_function->instructions.empty() ||
            _current_function->instructions.back().opcode != shared::vm::Opcode::RET) {
            emit(shared::vm::Opcode::PUSH_CONST, 0);
            emit(shared::vm::Opcode::RET);
        }

        const uint32_t aligned_frame_size = (_local_memory_top + 7) & ~7u;
        _current_function->frame_size = aligned_frame_size;

        pop_scope();
        _current_return_type = oscc::frontend::Type{ oscc::frontend::TypeKind::VOID, 0 };
        _current_function = nullptr;
    }

} // namespace oscc::codegen