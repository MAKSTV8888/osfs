#include <oscc/codegen/image_writer.h>

#include <runtime/image.h>

#include <cstring>

#include <shared/opcode.h>

namespace oscc::codegen {

    std::vector<uint8_t> ImageWriter::write_runtime_image(
        const oscc::vm::BytecodeModule& module,
        const std::vector<std::string>& string_table
    ) {
        std::vector<uint8_t> image;

        if (module.functions.empty()) {
            return image;
        }

        std::vector<runtime::FunctionHeader> function_headers;
        std::vector<runtime::Instruction> instructions;

        function_headers.reserve(module.functions.size());

        uint32_t instruction_offset = 0;
        int32_t main_function_index = -1;

        for (uint32_t i = 0; i < module.functions.size(); ++i) {
            const auto& function = module.functions[i];

            if (function.name == "main") {
                main_function_index = static_cast<int32_t>(i);
            }

            runtime::FunctionHeader fh{};
            fh.instruction_offset = instruction_offset;
            fh.instruction_count = static_cast<uint32_t>(function.instructions.size());
            fh.parameter_count = function.parameter_count;
            fh.frame_size = function.frame_size;

            function_headers.push_back(fh);

            for (const auto& instruction : function.instructions) {
                runtime::Instruction out{};
                out.opcode = static_cast<uint8_t>(instruction.opcode);
                out.operand = instruction.operand;
                instructions.push_back(out);
                instruction_offset += sizeof(runtime::Instruction);
            }
        }

        uint32_t entry_function =
            (main_function_index >= 0)
            ? static_cast<uint32_t>(main_function_index)
            : 0;

        if (module.init_function_index >= 0 && main_function_index >= 0) {
            runtime::FunctionHeader invoke_main_header{};
            invoke_main_header.instruction_offset = instruction_offset;
            invoke_main_header.parameter_count = 0;
            invoke_main_header.frame_size = 0;

            runtime::Instruction call_init{};
            call_init.opcode = static_cast<uint8_t>(shared::vm::Opcode::CALL);
            call_init.operand = module.init_function_index;
            instructions.push_back(call_init);
            instruction_offset += sizeof(runtime::Instruction);

            runtime::Instruction pop_init_result{};
            pop_init_result.opcode = static_cast<uint8_t>(shared::vm::Opcode::POP);
            pop_init_result.operand = 0;
            instructions.push_back(pop_init_result);
            instruction_offset += sizeof(runtime::Instruction);

            runtime::Instruction call_main{};
            call_main.opcode = static_cast<uint8_t>(shared::vm::Opcode::CALL);
            call_main.operand = main_function_index;
            instructions.push_back(call_main);
            instruction_offset += sizeof(runtime::Instruction);

            runtime::Instruction ret{};
            ret.opcode = static_cast<uint8_t>(shared::vm::Opcode::RET);
            ret.operand = 0;
            instructions.push_back(ret);
            instruction_offset += sizeof(runtime::Instruction);

            invoke_main_header.instruction_count = 4;
            function_headers.push_back(invoke_main_header);

            entry_function = static_cast<uint32_t>(function_headers.size() - 1);
        }

        // Build string blob: [len][chars][len][chars]...
        std::vector<uint8_t> string_blob;

        for (const auto& str : string_table) {
            const uint32_t len = static_cast<uint32_t>(str.size());

            string_blob.insert(
                string_blob.end(),
                reinterpret_cast<const uint8_t*>(&len),
                reinterpret_cast<const uint8_t*>(&len) + sizeof(len)
            );

            string_blob.insert(
                string_blob.end(),
                str.begin(),
                str.end()
            );
        }

        runtime::ImageHeader header{};
        header.magic = runtime::IMAGE_MAGIC;
        header.version = runtime::IMAGE_VERSION;
        header.function_count = static_cast<uint32_t>(function_headers.size());
        header.entry_function = entry_function;
        header.functions_offset = sizeof(runtime::ImageHeader);
        header.instructions_offset =
            header.functions_offset +
            static_cast<uint32_t>(function_headers.size() * sizeof(runtime::FunctionHeader));
        header.strings_offset =
            header.instructions_offset +
            static_cast<uint32_t>(instructions.size() * sizeof(runtime::Instruction));
        header.strings_size = static_cast<uint32_t>(string_blob.size());

        const uint32_t total_size =
            header.strings_offset + header.strings_size;

        image.resize(total_size, 0);

        std::memcpy(
            image.data(),
            &header,
            sizeof(header)
        );

        std::memcpy(
            image.data() + header.functions_offset,
            function_headers.data(),
            function_headers.size() * sizeof(runtime::FunctionHeader)
        );

        if (!instructions.empty()) {
            std::memcpy(
                image.data() + header.instructions_offset,
                instructions.data(),
                instructions.size() * sizeof(runtime::Instruction)
            );
        }

        if (!string_blob.empty()) {
            std::memcpy(
                image.data() + header.strings_offset,
                string_blob.data(),
                string_blob.size()
            );
        }

        return image;
    }

} // namespace oscc::codegen