#pragma once

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>

#include <oscc/frontend/lexer.h>
#include <oscc/frontend/parser.h>
#include <oscc/frontend/preprocessor.h>
#include <oscc/frontend/token.h>
#include <oscc/semantic/semantic_analyzer.h>
#include <oscc/codegen/bytecode_generator.h>
#include <oscc/codegen/image_writer.h>

#include <runtime/api.h>

namespace test {

    // ==================== COUNTERS ====================

    inline int& passed() {
        static int value = 0;
        return value;
    }

    inline int& failed() {
        static int value = 0;
        return value;
    }

    inline void check(const char* name, bool result) {
        if (result) {
            std::cout << "  [PASS] " << name << "\n";
            ++passed();
        }
        else {
            std::cout << "  [FAIL] " << name << "\n";
            ++failed();
        }
    }

    // ==================== OUTPUT CAPTURE ====================

    inline std::string& test_output() {
        static std::string value;
        return value;
    }

    inline int32_t test_syscall_handler(
        int32_t syscall_id,
        int32_t* args,
        uint32_t arg_count,
        void* user_data,
        uint8_t* memory_base,
        uint32_t memory_size
    ) {
        (void)user_data;

        switch (syscall_id) {
        case 1: {
            if (arg_count < 1 || args == nullptr) {
                return -1;
            }
            int32_t addr = args[0];
            if (addr < 0 || memory_base == nullptr) {
                return -1;
            }
            if (static_cast<uint32_t>(addr) >= memory_size) {
                return -1;
            }

            const uint8_t* start = memory_base + addr;
            const uint8_t* end = memory_base + memory_size;
            const uint8_t* terminator = std::find(start, end, uint8_t{ 0 });
            if (terminator == end) {
                return -1;
            }
            test_output().append(
                reinterpret_cast<const char*>(start), static_cast<size_t>(terminator - start)
            );
            return 0;
        }

        default:
            return -1;
        }
    }

    inline std::string get_output() {
        return test_output();
    }

    // A failed compilation or VM execution must never be confused with a
    // legitimate program exit value, including negative values.
    enum class RunStatus {
        Success,
        PreprocessError,
        LexerError,
        ParseError,
        SemanticError,
        LinkError,
        ImageError,
        VmError
    };

    struct RunResult {
        RunStatus status;
        int32_t value;
        int32_t error_code;

        bool operator==(int32_t expected) const {
            return status == RunStatus::Success && value == expected;
        }

        bool operator!=(int32_t expected) const {
            return !(*this == expected);
        }
    };

    // ==================== VM EXECUTION ====================

    inline RunResult run_image(const std::vector<uint8_t>& image) {
        if (image.empty()) {
            return { RunStatus::ImageError, 0, 0 };
        }

        std::vector<uint8_t> test_memory(64 * 1024, 0);

        runtime::VMConfig config = runtime::create_default_config();
        config.syscall_handler = test_syscall_handler;
        config.user_data = nullptr;
        config.memory_base = test_memory.data();
        config.memory_size = static_cast<uint32_t>(test_memory.size());
        config.heap_start = 4;

        runtime::ExecResult result =
            runtime::execute_image(image.data(), static_cast<uint32_t>(image.size()), config);

        if (!result.success) {
            std::cout << "    [ERROR] vm failed with error code " << result.error_code << "\n";
            return { RunStatus::VmError, 0, result.error_code };
        }

        return { RunStatus::Success, result.exit_code, 0 };
    }

    // ==================== COMPILE HELPERS ====================

    inline RunResult compile_and_run(const std::string& code) {
        test_output().clear();

        oscc::frontend::Lexer lexer(code, "<test>");

        std::vector<oscc::frontend::Token> tokens;
        while (true) {
            oscc::frontend::Token token = lexer.get_next_token();
            if (token.type == oscc::frontend::TokenType::ERROR_TOKEN) {
                std::cout << "    [ERROR] lexer failed at line " << token.line << " col " << token.column
                          << "\n";
                return { RunStatus::LexerError, 0, 0 };
            }
            tokens.push_back(token);

            if (token.type == oscc::frontend::TokenType::END_OF_FILE) {
                break;
            }
        }

        oscc::frontend::Parser parser(std::move(tokens));
        auto program = parser.parse_program();

        if (parser.has_errors()) {
            std::cout << "    [ERROR] parse failed\n";
            for (const auto& err : parser.get_errors()) {
                std::cout << "      " << err.message << " at line " << err.line << " col " << err.column
                          << "\n";
            }
            return { RunStatus::ParseError, 0, 0 };
        }

        oscc::semantic::SemanticAnalyzer semantic(false);
        if (!semantic.analyze(*program, "<test>")) {
            std::cout << "    [ERROR] semantic failed\n";
            for (const auto& err : semantic.get_errors()) {
                std::cout << "      " << err.message << " at line " << err.line << " col " << err.column
                          << "\n";
            }
            return { RunStatus::SemanticError, 0, 0 };
        }

        if (trace) std::cout << "  [TRACE] codegen begin\n";
        oscc::codegen::BytecodeGenerator generator;
        auto module = generator.generate(*program);

        oscc::codegen::ImageWriter writer;
        auto image = writer.write_runtime_image(module, generator.get_string_table());

        return run_image(image);
    }

    // ==================== FILE HELPERS ====================

    // Own an atomically created, private fixture directory per process. Never
    // remove a fixed path from the user's working directory.
    class TestDirectory {
    public:
        TestDirectory() {
            namespace fs = std::filesystem;
            std::random_device random;
            const fs::path root = fs::temp_directory_path();
            for (int attempt = 0; attempt < 128; ++attempt) {
                fs::path candidate =
                    root / ("oscc-tests-" + std::to_string(random()) + "-" + std::to_string(random()));
                std::error_code ec;
                if (fs::create_directory(candidate, ec)) {
                    _path = candidate.string();
                    return;
                }
                if (ec) {
                    throw fs::filesystem_error("cannot create test directory", candidate, ec);
                }
            }
            throw std::runtime_error("cannot create a unique test directory");
        }

        ~TestDirectory() {
            std::error_code ignored;
            std::filesystem::remove_all(_path, ignored);
        }

        TestDirectory(const TestDirectory&) = delete;
        TestDirectory& operator=(const TestDirectory&) = delete;

        const std::string& path() const {
            return _path;
        }

    private:
        std::string _path;
    };

    inline const std::string& test_dir() {
        static TestDirectory directory;
        return directory.path();
    }

    inline void write_test_file(const std::string& relative_path, const std::string& content) {
        namespace fs = std::filesystem;

        const fs::path full_path = fs::path(test_dir()) / fs::path(relative_path);
        const fs::path parent = full_path.parent_path();

        if (!parent.empty()) {
            fs::create_directories(parent);
        }

        std::ofstream out(full_path, std::ios::binary);
        out << content;
    }

    inline void cleanup_test_dir() {
        namespace fs = std::filesystem;

        for (const auto& entry : fs::directory_iterator(test_dir())) {
            fs::remove_all(entry.path());
        }
    }

    inline std::string test_file_path(const std::string& relative_path) {
        namespace fs = std::filesystem;
        return (fs::path(test_dir()) / fs::path(relative_path)).string();
    }

    inline RunResult compile_file_and_run(
        const std::string& main_file, const std::string& sysroot_override = {}
    ) {
        test_output().clear();

        const std::string sysroot = sysroot_override.empty() ? test_file_path("sysroot") : sysroot_override;
        const std::string input_path = test_file_path(main_file);

        oscc::frontend::Preprocessor preprocessor(sysroot);
        const bool trace = main_file == "comment.cp";
        if (trace) std::cout << "  [TRACE] preprocess begin\n";
        const bool preprocess_success = preprocessor.process(input_path);
        if (trace) std::cout << "  [TRACE] preprocess end\n";

        if (!preprocess_success || preprocessor.has_errors()) {
            std::cout << "    [ERROR] preprocess failed\n";
            for (const auto& error : preprocessor.get_errors()) {
                std::cout << "      " << error.message << " at line " << error.line << " col " << error.column
                          << "\n";
            }
            return { RunStatus::PreprocessError, 0, 0 };
        }

        if (trace) std::cout << "  [TRACE] parser begin\n";
        oscc::frontend::Parser parser(preprocessor.get_tokens());
        auto program = parser.parse_program();
        if (trace) std::cout << "  [TRACE] parser end\n";

        if (parser.has_errors()) {
            std::cout << "    [ERROR] parse failed\n";
            for (const auto& error : parser.get_errors()) {
                std::cout << "      " << error.message << " at line " << error.line << " col " << error.column
                          << "\n";
            }
            return { RunStatus::ParseError, 0, 0 };
        }

        if (trace) std::cout << "  [TRACE] semantic begin\n";
        oscc::semantic::SemanticAnalyzer semantic(false);
        if (!semantic.analyze(*program, input_path)) {
            std::cout << "    [ERROR] semantic failed\n";
            for (const auto& error : semantic.get_errors()) {
                std::cout << "      " << error.message << " at line " << error.line << " col " << error.column
                          << "\n";
            }
            return { RunStatus::SemanticError, 0, 0 };
        }

        oscc::codegen::BytecodeGenerator generator;
        auto module = generator.generate(*program);

        oscc::codegen::ImageWriter writer;
        auto image = writer.write_runtime_image(module, generator.get_string_table());

        if (trace) std::cout << "  [TRACE] VM begin\n";
        auto result = run_image(image);
        if (trace) std::cout << "  [TRACE] VM end\n";
        return result;
    }

    inline bool preprocess_fails(const std::string& main_file, const std::string& expected_substr) {
        const std::string sysroot = test_file_path("sysroot");
        const std::string input_path = test_file_path(main_file);

        oscc::frontend::Preprocessor preprocessor(sysroot);

        const bool success = preprocessor.process(input_path);

        if (success && !preprocessor.has_errors()) {
            return false;
        }

        for (const auto& error : preprocessor.get_errors()) {
            if (error.message.find(expected_substr) != std::string::npos) {
                return true;
            }
        }

        return false;
    }

    inline bool preprocess_error_count(const std::string& main_file, size_t expected_count) {
        const std::string sysroot = test_file_path("sysroot");
        const std::string input_path = test_file_path(main_file);

        oscc::frontend::Preprocessor preprocessor(sysroot);
        preprocessor.process(input_path);

        return preprocessor.get_errors().size() == expected_count;
    }

    inline bool parse_fails_in_file(const std::string& main_file, const std::string& expected_file_substr) {
        const std::string sysroot = test_file_path("sysroot");
        const std::string input_path = test_file_path(main_file);

        oscc::frontend::Preprocessor preprocessor(sysroot);

        if (!preprocessor.process(input_path)) {
            return false;
        }

        oscc::frontend::Parser parser(preprocessor.get_tokens());
        parser.parse_program();

        if (!parser.has_errors()) {
            return false;
        }

        for (const auto& error : parser.get_errors()) {
            if (error.file.find(expected_file_substr) != std::string::npos) {
                return true;
            }
        }

        return false;
    }

} // namespace test