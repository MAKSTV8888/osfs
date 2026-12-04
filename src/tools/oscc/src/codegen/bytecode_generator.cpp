#include <oscc/codegen/bytecode_generator.h>

#include <algorithm>
#include <cstring>

namespace oscc::codegen {

    oscc::vm::BytecodeModule BytecodeGenerator::generate(const oscc::frontend::Program& program) {
        _module = {};
        _current_function = nullptr;
        _current_return_type = oscc::frontend::Type{ oscc::frontend::TypeKind::VOID, 0 };
        _current_variadic_slot = UINT32_MAX;
        _function_indices.clear();
        _scopes.clear();
        _local_memory_top = 0;
        _loops.clear();
        _switch_dispatch.clear();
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

        _module.function_indices.resize(program.functions.size());
        uint32_t defined_count = 0;
        for (const auto& function : program.functions) {
            if (function && !function->is_extern) {
                ++defined_count;
            }
        }
        _module.defined_function_count = defined_count;
        uint32_t next_defined = 0, next_import = defined_count;
        for (size_t i = 0; i < program.functions.size(); ++i) {
            const auto& function = program.functions[i];
            if (!function) {
                continue;
            }
            const uint32_t index = function->is_extern ? next_import++ : next_defined++;
            _module.function_indices[i] = index;
            _function_indices.emplace(function->name, static_cast<int32_t>(index));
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
            const uint64_t bytes = uint64_t{ get_type_size(g.type) } * (g.array_size ? g.array_size : 1);
            const uint32_t slots =
                (g.array_size || g.is_incomplete_array || is_aggregate_type(g.type)) ? static_cast<uint32_t>((bytes + 7) / 8) : 1;
            global_var.index = _next_global_index;
            global_var.type = g.type;
            global_var.is_array = g.array_size != 0 || g.is_incomplete_array;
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

            std::vector<size_t> initialization_order;
            for (size_t i = 0; i < program.globals.size(); ++i) initialization_order.push_back(i);
            std::stable_sort(initialization_order.begin(), initialization_order.end(), [&](size_t a, size_t b) {
                if (!program.globals[a]) return static_cast<bool>(program.globals[b]);
                if (!program.globals[b]) return false;
                return program.globals[a]->source_order < program.globals[b]->source_order;
            });
            for (size_t i : initialization_order) {
                const auto& global = program.globals[i];
                if (!global || global->is_extern) {
                    continue;
                }
                if (global->initializer) {
                    emit(shared::vm::Opcode::LOAD_GLOBAL_ADDR, _module.global_indices[i]);
                    generate_initializer(*global->initializer, global->type, global->array_size);
                }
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
        const bool returns_aggregate = is_aggregate_type(function.return_type);
        bytecode_function.parameter_count =
            static_cast<uint32_t>(function.parameters.size()) + (returns_aggregate ? 1u : 0u) +
            (function.is_variadic ? 1u : 0u);

        _module.functions.push_back(std::move(bytecode_function));
        _current_function = &_module.functions.back();
        _current_return_type = function.return_type;
        _current_variadic_slot = function.is_variadic
            ? static_cast<uint32_t>((function.parameters.size() + (returns_aggregate ? 1u : 0u)) * 8)
            : UINT32_MAX;

        _scopes.clear();
        _local_memory_top = 0;
        _loops.clear();
        _labels.clear();
        _goto_jumps.clear();

        push_scope();

        // All physical arguments occupy eight-byte slots first. Aggregate
        // arguments arrive as addresses to caller-owned snapshots and are
        // copied to distinct callee storage before the function body runs.
        reserve_frame(uint64_t{ _current_function->parameter_count } * 8, 8);
        for (size_t i = 0; i < function.parameters.size(); ++i) {
            const auto& parameter = function.parameters[i];
            const uint32_t slot = static_cast<uint32_t>((i + (returns_aggregate ? 1 : 0)) * 8);
            if (is_aggregate_type(parameter.type)) {
                const uint32_t destination = declare_local(parameter.name, parameter.type);
                emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, slot);
                emit(shared::vm::Opcode::LOAD_64);
                emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, destination);
                emit_aggregate_copy(get_type_size(parameter.type));
                emit(shared::vm::Opcode::POP);
            }
            else {
                LocalVar local{};
                local.bp_offset = slot;
                local.type = parameter.type;
                _scopes.back().emplace(parameter.name, std::move(local));
            }
        }

        if (function.body) {
            generate_statement(*function.body);
        }

        // A branch or a label can target the end even when the final emitted
        // instruction happens to be a return on a different control-flow path.
        if (returns_aggregate) {
            emit(shared::vm::Opcode::LOAD_LOCAL_ADDR, 0);
            emit(shared::vm::Opcode::LOAD_64);
        }
        else {
            emit(shared::vm::Opcode::PUSH_CONST, 0);
        }
        emit(shared::vm::Opcode::RET);

        for (const auto& jump : _goto_jumps) {
            const auto label = _labels.find(jump.first);
            if (label == _labels.end()) _module.valid = false;
            else patch_jump(jump.second, label->second);
        }
        _goto_jumps.clear();
        _labels.clear();
        const uint32_t aligned_frame_size = (_local_memory_top + 7) & ~7u;
        _current_function->frame_size = aligned_frame_size;

        pop_scope();
        _current_return_type = oscc::frontend::Type{ oscc::frontend::TypeKind::VOID, 0 };
        _current_function = nullptr;
        _current_variadic_slot = UINT32_MAX;
    }

} // namespace oscc::codegen