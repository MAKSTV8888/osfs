#include <oscc/vm/bytecode_module.h>

namespace oscc::vm {

    BytecodeFunction* find_function(BytecodeModule& module, const std::string& name) {
        for (auto& function : module.functions) {
            if (function.name == name) {
                return &function;
            }
        }

        return nullptr;
    }

    const BytecodeFunction* find_function(const BytecodeModule& module, const std::string& name) {
        for (const auto& function : module.functions) {
            if (function.name == name) {
                return &function;
            }
        }

        return nullptr;
    }

} // namespace oscc::vm