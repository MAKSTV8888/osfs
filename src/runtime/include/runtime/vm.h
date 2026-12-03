#pragma once

#include <runtime/exec_context.h>
#include <runtime/image.h>
#include <runtime/types.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace runtime {

    // Stack-based bytecode virtual machine
    class VM {
    public:
        explicit VM(const VMConfig& config);

        ExecResult execute(const Module& module);

        ExecResult fail(ErrorCode error_code);

        void set_string_addresses(std::vector<uint32_t> addresses);

    private:
        VMConfig _config;

        // Heap-backed buffers
        std::unique_ptr<int64_t[]> _stack;
        std::unique_ptr<Frame[]> _frames;
        std::unique_ptr<int64_t[]> _globals;

        // String addresses
        std::vector<uint32_t> _string_addresses;
    };

} // namespace runtime