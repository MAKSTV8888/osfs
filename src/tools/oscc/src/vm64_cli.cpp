#include "vm64_cli.h"
#include "lower.h"

#include <oscc/frontend/parser.h>
#include <oscc/frontend/preprocessor.h>
#include <oscc/semantic/semantic_analyzer.h>
#include <runtime/vm64_image.h>
#include <runtime/vm64_api.h>

#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>

namespace {
    using namespace runtime::vm64;

    // Deliberate limits for this experimental CLI, not a production policy.
    constexpr size_t guest_memory_size = 4 * 1024 * 1024;
    constexpr uint64_t max_steps = 1000000;

    void print_errors(const std::vector<oscc::frontend::CompileError>& errors) {
        for (const auto& error : errors) {
            std::cerr << error.file << ':' << error.line << ':' << error.column
                      << ": error: " << error.message << '\n';
        }
    }

    const char* image_error(ImageError error) {
        switch (error) {
        case ImageError::None:
            return "none";
        case ImageError::InvalidFormat:
            return "invalid image format";
        case ImageError::InvalidProgram:
            return "invalid program";
        case ImageError::LimitExceeded:
            return "image resource limit exceeded";
        }
        return "unknown image error";
    }

    const char* runtime_error(Error error) {
        switch (error) {
        case Error::None:
            return "none";
        case Error::InvalidProgram:
            return "invalid program or memory limits";
        case Error::InvalidInstruction:
            return "invalid instruction";
        case Error::InvalidFunction:
            return "invalid function";
        case Error::InvalidJump:
            return "invalid jump";
        case Error::InvalidConstant:
            return "invalid constant";
        case Error::StackUnderflow:
            return "stack underflow";
        case Error::StackOverflow:
            return "stack overflow or insufficient guest memory";
        case Error::InvalidMemory:
            return "invalid guest memory access";
        case Error::DivisionByZero:
            return "division by zero";
        case Error::DivisionOverflow:
            return "division overflow";
        case Error::InvalidConversion:
            return "invalid conversion";
        case Error::InvalidShift:
            return "invalid shift";
        case Error::StepLimit:
            return "instruction step limit exceeded";
        }
        return "unknown runtime error";
    }

    int compile(const std::string& input, const std::string& output, const std::string& sysroot) {
        std::error_code ec;
        if (std::filesystem::equivalent(input, output, ec)) {
            std::cerr << "error: output must not be the input file\n";
            return 1;
        }
        oscc::frontend::Preprocessor preprocessor(sysroot);
        if (!preprocessor.process(input)) {
            print_errors(preprocessor.get_errors());
            return 1;
        }
        oscc::frontend::Parser parser(preprocessor.get_tokens());
        auto program = parser.parse_program();
        if (parser.has_errors()) {
            print_errors(parser.get_errors());
            return 1;
        }
        oscc::semantic::SemanticAnalyzer semantic;
        if (!semantic.analyze(*program, input)) {
            print_errors(semantic.get_errors());
            return 1;
        }
        oscc::experiment::Vm64Subset lowered;
        std::string detail;
        if (!oscc::experiment::lower_vm64_subset(*program, lowered, detail)) {
            std::cerr << "error: unsupported VM64 subset: " << detail << '\n';
            return 1;
        }
        std::vector<Function> functions;
        functions.reserve(lowered.program.functions.size());
        for (const auto& f : lowered.program.functions) {
            functions.push_back({ f.instructions, f.parameter_count, f.frame_size });
        }
        ImageLimits limits;
        limits.max_required_heap_end = guest_memory_size;
        std::vector<uint8_t> image;
        const ImageError error = encode_test_image(
            { functions,
              lowered.program.constants,
              lowered.program.entry_function,
              lowered.program.required_heap_end },
            image,
            limits
        );
        if (error != ImageError::None) {
            std::cerr << "error: cannot encode VM64 image: " << image_error(error) << '\n';
            return 1;
        }
        std::ofstream file(output, std::ios::binary | std::ios::trunc);
        if (!file ||
            !file.write(
                reinterpret_cast<const char*>(image.data()), static_cast<std::streamsize>(image.size())
            ) ||
            !file.flush()) {
            std::cerr << "error: cannot write '" << output << "'\n";
            return 1;
        }
        file.close();
        if (!file) {
            std::cerr << "error: cannot close '" << output << "'\n";
            return 1;
        }
        std::cout << "experimental VM64 image: " << output << " (" << image.size() << " bytes)\n";
        return 0;
    }

    int run(const std::string& path, bool use_masm) {
        ImageLimits image_limits;
        image_limits.max_required_heap_end = guest_memory_size;
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file) {
            std::cerr << "error: cannot open '" << path << "'\n";
            return 1;
        }
        const std::streampos end = file.tellg();
        if (end < std::streampos(0) || static_cast<uint64_t>(end) > image_limits.max_bytes) {
            std::cerr << "error: invalid or oversized image\n";
            return 1;
        }
        std::vector<uint8_t> bytes(static_cast<size_t>(end));
        file.seekg(0);
        if (!file ||
            (!bytes.empty() &&
             !file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))) {
            std::cerr << "error: cannot read '" << path << "'\n";
            return 1;
        }
        std::vector<uint8_t> memory(guest_memory_size);
        runtime::VM64Config config;
        config.memory_base = memory.data();
        config.memory_size = memory.size();
        config.max_steps = max_steps;
        const auto result =
            use_masm ? runtime::execute_experimental_vm64_masm(bytes.data(), bytes.size(), config)
                     : runtime::execute_experimental_vm64_image(bytes.data(), bytes.size(), config);
        if (result.status != runtime::VM64Status::Success) {
            if (result.status == runtime::VM64Status::ExecutionFailed) {
                std::cerr << "error: VM64 execution failed: "
                          << runtime_error(static_cast<Error>(result.detail)) << '\n';
            }
            else if (result.status == runtime::VM64Status::BackendUnavailable) {
                std::cerr << "error: experimental VM64 MASM backend unavailable\n";
            }
            else if (result.status == runtime::VM64Status::UnsupportedProgram) {
                std::cerr << "error: program unsupported by experimental VM64 MASM subset\n";
            }
            else {
                std::cerr << "error: invalid image or VM64 resource limit (status "
                          << static_cast<int>(result.status) << ")\n";
            }
            return 1;
        }
        std::cout << "VM64 result: " << std::bit_cast<int64_t>(result.value) << '\n';
        return 0;
    }
} // namespace

int run_experimental_vm64_cli(int argc, char* argv[]) {
    const std::string mode = argv[1];
    if (mode == "--experimental-vm64-run" || mode == "--experimental-vm64-run-masm") {
        if (argc != 3) {
            std::cerr << "usage: oscc " << mode << " <image.tv64>\n";
            return 1;
        }
        return run(argv[2], mode == "--experimental-vm64-run-masm");
    }
    if (argc < 3) {
        std::cerr << "usage: oscc --experimental-vm64-compile <input.cp> -o <image.tv64> [--sysroot path]\n";
        return 1;
    }
    std::string output;
    std::string sysroot = "sysroot";
    bool sysroot_given = false;
    for (int i = 3; i < argc; ++i) {
        const std::string option = argv[i];
        if (option == "-o" && i + 1 < argc && output.empty()) {
            output = argv[++i];
        }
        else if (option == "--sysroot" && i + 1 < argc && !sysroot_given) {
            sysroot = argv[++i];
            sysroot_given = true;
        }
        else {
            std::cerr << "error: unknown, incomplete or repeated option '" << option << "'\n";
            return 1;
        }
    }
    if (output.empty()) {
        std::cerr << "error: VM64 compilation requires -o <image.tv64>\n";
        return 1;
    }
    return compile(argv[2], output, sysroot);
}
