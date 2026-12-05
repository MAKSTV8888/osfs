#include <iostream>
#include <fstream>
#include "vm64_cli.h"

#include <oscc/codegen/app_writer.h>
#include <oscc/codegen/bytecode_generator.h>
#include <oscc/codegen/image_writer.h>
#include <oscc/frontend/ast_printer.h>
#include <oscc/frontend/parser.h>
#include <oscc/frontend/preprocessor.h>
#include <oscc/semantic/semantic_analyzer.h>
#include <oscc/vm/bytecode_module.h>
#include <oscc/vm/instruction.h>
#include <oscc/codegen/object_writer.h>
#include <oscc/linker/linker.h>

#include <shared/app_format.h>

extern int run_all_tests(bool run_benchmarks);

namespace {

    std::string json_escape(const std::string& text) {
        std::string result;
        result.reserve(text.size() + 8);

        for (char ch : text) {
            switch (ch) {
            case '"':
                result += "\\\"";
                break;

            case '\\':
                result += "\\\\";
                break;

            case '\n':
                result += "\\n";
                break;

            case '\r':
                result += "\\r";
                break;

            case '\t':
                result += "\\t";
                break;

            default:
                if (static_cast<unsigned char>(ch) < 0x20) {
                    constexpr char hex[] = "0123456789abcdef";
                    const auto byte = static_cast<unsigned char>(ch);
                    result += "\\u00";
                    result += hex[byte >> 4];
                    result += hex[byte & 0xf];
                } else {
                    result += ch;
                }
                break;
            }
        }

        return result;
    }

    void print_errors_json(const std::vector<oscc::frontend::CompileError>& errors) {
        std::cout << "[";

        for (size_t i = 0; i < errors.size(); ++i) {
            if (i > 0) {
                std::cout << ",";
            }

            const auto& error = errors[i];

            std::cout
                << "{\"file\":\"" << json_escape(error.file)
                << "\",\"line\":" << error.line
                << ",\"column\":" << error.column
                << ",\"message\":\"" << json_escape(error.message)
                << "\"}";
        }

        std::cout << "]\n";
    }

} // namespace

int main(int argc, char* argv[]) {
    if (argc > 1 && (std::string(argv[1]) == "--experimental-vm64-compile" ||
                     std::string(argv[1]) == "--experimental-vm64-run" ||
                     std::string(argv[1]) == "--experimental-vm64-run-masm")) {
        return run_experimental_vm64_cli(argc, argv);
    }
    if (argc > 1 && std::string(argv[1]) == "--test") {
        const bool run_benchmarks = argc <= 2 || std::string(argv[2]) != "--no-bench";
        return run_all_tests(run_benchmarks);
    }

    if (argc > 1 && std::string(argv[1]) == "--check") {
        std::string input_path;
        std::string sysroot = "sysroot";
        bool sysroot_given = false;
        std::string argument_error;
        for (int i = 2; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--sysroot") {
                if (sysroot_given || i + 1 == argc || std::string(argv[i + 1]).empty() ||
                    std::string(argv[i + 1]).starts_with("-")) {
                    argument_error = "--sysroot requires one directory";
                    break;
                }
                sysroot = argv[++i];
                sysroot_given = true;
            } else if (arg.empty() || arg.starts_with("-") || !input_path.empty()) {
                argument_error = "invalid --check argument: " + arg;
                break;
            } else {
                input_path = arg;
            }
        }
        if (input_path.empty() && argument_error.empty()) argument_error = "--check requires an input file";
        if (!argument_error.empty()) {
            print_errors_json({oscc::frontend::CompileError{argument_error, "", 0, 0}});
            return 1;
        }

        oscc::frontend::Preprocessor preprocessor(sysroot);

        if (!preprocessor.process(input_path)) {
            print_errors_json(preprocessor.get_errors());
            return 1;
        }

        oscc::frontend::Parser parser(preprocessor.get_tokens());
        auto program = parser.parse_program();

        if (parser.has_errors()) {
            print_errors_json(parser.get_errors());
            return 1;
        }

        oscc::semantic::SemanticAnalyzer semantic_analyzer(false);
        if (!semantic_analyzer.analyze(*program, input_path)) {
            print_errors_json(semantic_analyzer.get_errors());
            return 1;
        }

        std::cout << "[]\n";
        return 0;
    }

    if (argc > 2 && std::string(argv[1]) == "-c") {
        std::string input_path = argv[2];
        std::string output_path;
        std::string sysroot = "sysroot";
        bool verbose = false;

        for (int i = 3; i < argc; ++i) {
            std::string arg = argv[i];

            if (arg == "-o" && i + 1 < argc) {
                output_path = argv[++i];
            }
            else if (arg == "-v") {
                verbose = true;
            }
            else if (arg == "--sysroot" && i + 1 < argc) {
                sysroot = argv[++i];
            }
        }

        if (output_path.empty()) {
            // Default output: replace .cp extension with .cpo
            output_path = input_path;
            const size_t dot = output_path.rfind('.');
            if (dot != std::string::npos) {
                output_path = output_path.substr(0, dot);
            }
            output_path += ".cpo";
        }

        // ==================== FRONTEND ====================

        oscc::frontend::Preprocessor preprocessor(sysroot);

        if (!preprocessor.process(input_path)) {
            for (const auto& error : preprocessor.get_errors()) {
                std::cout
                    << error.file << ":"
                    << error.line << ":"
                    << error.column << ": error: "
                    << error.message << "\n";
            }
            return 1;
        }

        oscc::frontend::Parser parser(preprocessor.get_tokens());
        auto program = parser.parse_program();

        if (parser.has_errors()) {
            for (const auto& error : parser.get_errors()) {
                std::cout
                    << error.file << ":"
                    << error.line << ":"
                    << error.column << ": error: "
                    << error.message << "\n";
            }
            return 1;
        }

        if (verbose) {
            std::cout << "parse success\n\n";

            oscc::frontend::AstPrinter printer;
            printer.print_program(*program, std::cout);

            std::cout << "\n";
        }

        // ==================== SEMANTIC ====================

        oscc::semantic::SemanticAnalyzer semantic_analyzer(false);
        if (!semantic_analyzer.analyze(*program, input_path)) {
            for (const auto& error : semantic_analyzer.get_errors()) {
                std::cout
                    << error.file << ":"
                    << error.line << ":"
                    << error.column << ": error: "
                    << error.message << "\n";
            }
            return 1;
        }

        if (verbose) {
            std::cout << "semantic success\n\n";
        }

        // ==================== CODEGEN ====================

        oscc::codegen::BytecodeGenerator generator;
        oscc::vm::BytecodeModule module = generator.generate(*program);

        if (verbose) {
            std::cout << "bytecode:\n";

            for (size_t function_index = 0; function_index < module.functions.size(); ++function_index) {
                const auto& function = module.functions[function_index];

                std::cout << "\nfunction[" << function_index << "] " << function.name << "\n";
                std::cout << "params=" << function.parameter_count
                    << " frame_size=" << function.frame_size << "\n";

                for (size_t i = 0; i < function.instructions.size(); ++i) {
                    const auto& instruction = function.instructions[i];

                    std::cout << "  " << i << ": "
                        << oscc::vm::opcode_to_string(instruction.opcode);

                    switch (instruction.opcode) {
                    case shared::vm::Opcode::PUSH_CONST:
                    case shared::vm::Opcode::LOAD_GLOBAL:
                    case shared::vm::Opcode::STORE_GLOBAL:
                case shared::vm::Opcode::LOAD_GLOBAL_ADDR:
                    case shared::vm::Opcode::JMP:
                    case shared::vm::Opcode::JMP_IF_FALSE:
                    case shared::vm::Opcode::JMP_IF_TRUE:
                    case shared::vm::Opcode::CALL:
                    case shared::vm::Opcode::SYSCALL:
                    case shared::vm::Opcode::LOAD_STRING:
                    case shared::vm::Opcode::LOAD_LOCAL_ADDR:
                        std::cout << " " << instruction.operand;
                        break;

                    default:
                        break;
                    }

                    std::cout << "\n";
                }
            }

            std::cout << "\n";
        }

        // ==================== OBJECT ====================

        oscc::codegen::ObjectWriter object_writer;
        std::vector<uint8_t> object = object_writer.write_object(
            module,
            *program,
            generator.get_string_table()
        );

        if (object.empty()) {
            std::cout << "error: object generation failed\n";
            return 1;
        }

        // ==================== WRITE ====================

        std::ofstream out(output_path, std::ios::binary);
        if (!out.is_open()) {
            std::cout << "error: cannot create '" << output_path << "'\n";
            return 1;
        }

        out.write(reinterpret_cast<const char*>(object.data()), object.size());
        out.close();

        std::cout << "compiled: " << output_path
            << " (" << object.size() << " bytes)\n";

        return 0;
    }

    if (argc > 2 && std::string(argv[1]) == "--link") {
        std::vector<std::string> object_paths;
        std::string output_path = "output.app";

        for (int i = 2; i < argc; ++i) {
            std::string arg = argv[i];

            if (arg == "-o" && i + 1 < argc) {
                output_path = argv[++i];
            }
            else {
                object_paths.push_back(arg);
            }
        }

        if (object_paths.empty()) {
            std::cout << "error: no input object files provided\n";
            return 1;
        }

        oscc::linker::Linker linker;
        std::vector<uint8_t> image = linker.link(object_paths);

        if (linker.has_errors()) {
            for (const auto& error : linker.get_errors()) {
                std::cout << "link error: " << error << "\n";
            }
            return 1;
        }

        if (image.empty()) {
            std::cout << "error: link failed\n";
            return 1;
        }

        oscc::codegen::AppWriter app_writer;
        std::vector<uint8_t> app = app_writer.write_app(image);

        if (app.empty()) {
            std::cout << "error: app generation failed\n";
            return 1;
        }

        std::ofstream out(output_path, std::ios::binary);
        if (!out.is_open()) {
            std::cout << "error: cannot create '" << output_path << "'\n";
            return 1;
        }

        out.write(reinterpret_cast<const char*>(app.data()), app.size());
        out.close();

        std::cout << "linked: " << output_path
            << " (" << app.size() << " bytes)\n";

        return 0;
    }

    // ==================== INPUT ====================

    std::string input_path;
    std::string output_path = "output.app";
    std::string sysroot = "sysroot";
    bool verbose = false;

    if (argc > 1 && std::string(argv[1]) != "--test") {
        input_path = argv[1];

        for (int i = 2; i < argc; ++i) {
            std::string arg = argv[i];

            if (arg == "-o" && i + 1 < argc) {
                output_path = argv[++i];
            }
            else if (arg == "-v") {
                verbose = true;
            }
            else if (arg == "--sysroot" && i + 1 < argc) {
                sysroot = argv[++i];
            }
        }
    }
    else {
        std::cout << "usage: oscc <input.cp> [-o output.app] [-v] [--sysroot path]\n";
        std::cout << "       oscc -c <input.cp> [-o output.cpo] [-v] [--sysroot path]\n";
        std::cout << "       oscc --link <input1.cpo> <input2.cpo> ... [-o output.app]\n";
        std::cout << "       oscc --check <input.cp> [--sysroot path]\n";
        std::cout << "       oscc --test [--no-bench]\n";
        std::cout << "       oscc --experimental-vm64-compile <input.cp> -o <image.tv64> [--sysroot path]\n";
        std::cout << "       oscc --experimental-vm64-run <image.tv64>\n";
        std::cout << "       oscc --experimental-vm64-run-masm <image.tv64> (Windows x64 subset)\n";
        return 1;
    }

    // ==================== FRONTEND ====================

    oscc::frontend::Preprocessor preprocessor(sysroot);

    if (!preprocessor.process(input_path)) {
        for (const auto& error : preprocessor.get_errors()) {
            std::cout
                << error.file << ":"
                << error.line << ":"
                << error.column << ": error: "
                << error.message << "\n";
        }
        return 1;
    }

    oscc::frontend::Parser parser(preprocessor.get_tokens());
    std::unique_ptr<oscc::frontend::Program> program = parser.parse_program();

    if (parser.has_errors()) {
        for (const auto& error : parser.get_errors()) {
            std::cout
                << error.file << ":"
                << error.line << ":"
                << error.column << ": error: "
                << error.message << "\n";
        }

        return 1;
    }

    if (verbose) {
        std::cout << "parse success\n\n";

        oscc::frontend::AstPrinter printer;
        printer.print_program(*program, std::cout);

        std::cout << "\n";
    }

    // ==================== SEMANTIC ====================

    oscc::semantic::SemanticAnalyzer semantic_analyzer(false);
    if (!semantic_analyzer.analyze(*program, input_path)) {
        const auto& errors = semantic_analyzer.get_errors();
        for (const auto& error : errors) {
            std::cout
                << error.file << ":"
                << error.line << ":"
                << error.column << ": error: "
                << error.message << "\n";
        }

        return 1;
    }

    if (verbose) {
        std::cout << "semantic success\n\n";
    }

    // ==================== CODEGEN ====================

    oscc::codegen::BytecodeGenerator generator;
    oscc::vm::BytecodeModule module = generator.generate(*program);

    if (verbose) {
        std::cout << "bytecode:\n";

        for (size_t function_index = 0; function_index < module.functions.size(); ++function_index) {
            const auto& function = module.functions[function_index];

            std::cout << "\nfunction[" << function_index << "] " << function.name << "\n";
            std::cout << "params=" << function.parameter_count
                << " frame_size=" << function.frame_size << "\n";

            for (size_t i = 0; i < function.instructions.size(); ++i) {
                const auto& instruction = function.instructions[i];

                std::cout << "  " << i << ": "
                    << oscc::vm::opcode_to_string(instruction.opcode);

                switch (instruction.opcode) {
                case shared::vm::Opcode::PUSH_CONST:
                case shared::vm::Opcode::LOAD_GLOBAL:
                case shared::vm::Opcode::STORE_GLOBAL:
                case shared::vm::Opcode::LOAD_GLOBAL_ADDR:
                case shared::vm::Opcode::JMP:
                case shared::vm::Opcode::JMP_IF_FALSE:
                case shared::vm::Opcode::JMP_IF_TRUE:
                case shared::vm::Opcode::CALL:
                case shared::vm::Opcode::SYSCALL:
                case shared::vm::Opcode::LOAD_STRING:
                case shared::vm::Opcode::LOAD_LOCAL_ADDR:
                    std::cout << " " << instruction.operand;
                    break;

                default:
                    break;
                }

                std::cout << "\n";
            }
        }

        std::cout << "\n";
    }

    // ==================== IMAGE ====================

    oscc::codegen::ImageWriter image_writer;
    std::vector<uint8_t> image = image_writer.write_runtime_image(module, generator.get_string_table());

    if (image.empty()) {
        std::cout << "error: image generation failed\n";
        return 1;
    }

    // ==================== APP ====================

    oscc::codegen::AppWriter app_writer;
    std::vector<uint8_t> app = app_writer.write_app(image);

    if (app.empty()) {
        std::cout << "error: app generation failed\n";
        return 1;
    }

    // ==================== WRITE ====================

    std::ofstream out(output_path, std::ios::binary);
    if (!out.is_open()) {
        std::cout << "error: cannot create '" << output_path << "'\n";
        return 1;
    }

    out.write(reinterpret_cast<const char*>(app.data()), app.size());
    out.close();

    std::cout << "compiled: " << output_path
        << " (" << app.size() << " bytes)\n";

    return 0;
}