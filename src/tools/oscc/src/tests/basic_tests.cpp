#include "test_helpers.h"

#include <shared/opcode.h>
#include <cstring>

using namespace test;

int run_basic_tests() {
    std::cout << "\n=== Basic Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // ---- Return ----
    std::cout << "-- Return --\n";

    check("test result distinguishes negative exit from VM failure",
        RunResult{ RunStatus::Success, -1, 0 } == -1 &&
        RunResult{ RunStatus::VmError, 0, 1 } != -1);

    check("test result distinguishes program exit from semantic failure",
        RunResult{ RunStatus::Success, -9998, 0 } == -9998 &&
        RunResult{ RunStatus::SemanticError, 0, 0 } != -9998);

    check("program may return the former semantic error sentinel",
        compile_and_run("int main() { return -9998; }") == -9998);

    check("embedded NUL rejected by direct lexer", [&]() {
        std::string code = "int main() { return 0; }";
        code.push_back('\0');
        code += "invalid";
        return compile_and_run(code).status == RunStatus::LexerError;
        }());

    check("carriage return in character rejected by direct lexer",
        compile_and_run("int main() { return '\r'; }").status == RunStatus::LexerError);

    check("newline in string rejected by direct lexer",
        compile_and_run("int main() { char* s = \"first\nsecond\"; return 0; }").status == RunStatus::LexerError);

    check("unterminated block comment rejected by direct lexer",
        compile_and_run("int main() { return 0; } /* unfinished").status == RunStatus::LexerError);

    check("invalid token cannot be silently discarded by harness",
        compile_and_run("int main() { return ~1; }").status == RunStatus::LexerError);

    check("output syscall rejects unterminated guest string", [&]() {
        uint8_t memory[] = { 'x', 'y' };
        int32_t address = 0;
        test_output().clear();
        return test_syscall_handler(1, &address, 1, nullptr, memory, 2) == -1 && test_output().empty();
        }());

    check("invalid VM image cannot pass as program exit minus one",
        [&]() {
            const RunResult result = run_image(std::vector<uint8_t>{ 0 });
            return result.status == RunStatus::VmError && result.error_code == 1 && result != -1;
        }());

    // Construct a minimal current-format image directly so malformed string
    // sections exercise the shared loader on both reference and MASM builds.
    const auto image_with_strings = [](const std::vector<uint8_t>& strings) {
        runtime::ImageHeader header{};
        header.magic = runtime::IMAGE_MAGIC;
        header.version = runtime::IMAGE_VERSION;
        header.function_count = 1;
        header.functions_offset = sizeof(runtime::ImageHeader);
        header.instructions_offset = header.functions_offset + sizeof(runtime::FunctionHeader);
        header.strings_offset = header.instructions_offset + 2 * sizeof(runtime::Instruction);
        header.strings_size = static_cast<uint32_t>(strings.size());
        const runtime::FunctionHeader function{ 0, 2, 0, 0 };
        const runtime::Instruction code[] = {
            { static_cast<uint8_t>(shared::vm::Opcode::PUSH_CONST), 42 },
            { static_cast<uint8_t>(shared::vm::Opcode::RET), 0 }
        };
        std::vector<uint8_t> image(header.strings_offset + strings.size());
        std::memcpy(image.data(), &header, sizeof(header));
        std::memcpy(image.data() + header.functions_offset, &function, sizeof(function));
        std::memcpy(image.data() + header.instructions_offset, code, sizeof(code));
        if (!strings.empty()) std::memcpy(image.data() + header.strings_offset, strings.data(), strings.size());
        return image;
    };
    check("image loader accepts a complete string section",
        run_image(image_with_strings({ 3, 0, 0, 0, 'a', 'b', 'c' })) == 42);
    check("image loader rejects a truncated string length",
        run_image(image_with_strings({ 0, 0 })).status == RunStatus::VmError);
    check("image loader rejects an out of bounds string",
        run_image(image_with_strings({ 255, 255, 255, 255 })).status == RunStatus::VmError);
    check("image loader rejects string without guest memory", [&]() {
        const auto image = image_with_strings({ 3, 0, 0, 0, 'a', 'b', 'c' });
        const auto result = runtime::execute_image(image.data(), static_cast<uint32_t>(image.size()), runtime::create_default_config());
        return !result.success && result.error_code == static_cast<int32_t>(runtime::ErrorCode::StackOverflow);
        }());
    check("image loader reserves room for string terminator", [&]() {
        const auto image = image_with_strings({ 3, 0, 0, 0, 'a', 'b', 'c' });
        uint8_t memory[3]{};
        auto config = runtime::create_default_config();
        config.memory_base = memory; config.memory_size = sizeof(memory);
        const auto result = runtime::execute_image(image.data(), static_cast<uint32_t>(image.size()), config);
        return !result.success && result.error_code == static_cast<int32_t>(runtime::ErrorCode::StackOverflow);
        }());
    check("image loader accepts exact string buffer", [&]() {
        const auto image = image_with_strings({ 3, 0, 0, 0, 'a', 'b', 'c' });
        uint8_t memory[4]{};
        auto config = runtime::create_default_config();
        config.memory_base = memory; config.memory_size = sizeof(memory);
        const auto result = runtime::execute_image(image.data(), static_cast<uint32_t>(image.size()), config);
        return result.success && result.exit_code == 42 && std::memcmp(memory, "abc", 4) == 0;
        }());
    check("image loader rejects wrapping string section size", [&]() {
        auto image = image_with_strings({});
        runtime::ImageHeader header{};
        std::memcpy(&header, image.data(), sizeof(header));
        header.strings_size = UINT32_MAX;
        std::memcpy(image.data(), &header, sizeof(header));
        return run_image(image).status == RunStatus::VmError;
        }());

    check("return 0",
        compile_and_run("int main() { return 0; }") == 0);

    check("return 42",
        compile_and_run("int main() { return 42; }") == 42);

    check("return negative",
        compile_and_run("int main() { return -1; }") == -1);

    // ---- Arithmetic ----
    std::cout << "\n-- Arithmetic --\n";

    check("add",
        compile_and_run("int main() { return 2 + 3; }") == 5);

    check("sub",
        compile_and_run("int main() { return 10 - 3; }") == 7);

    check("mul",
        compile_and_run("int main() { return 4 * 5; }") == 20);

    check("div",
        compile_and_run("int main() { return 10 / 3; }") == 3);

    check("mod",
        compile_and_run("int main() { return 10 % 3; }") == 1);

    check("complex expr",
        compile_and_run("int main() { return 2 + 3 * 4; }") == 14);

    check("parens",
        compile_and_run("int main() { return (2 + 3) * 4; }") == 20);

    // ---- Variables ----
    std::cout << "\n-- Variables --\n";

    check("var decl and return",
        compile_and_run("int main() { int x = 10; return x; }") == 10);

    check("var assign",
        compile_and_run("int main() { int x = 5; x = 20; return x; }") == 20);

    check("multiple vars",
        compile_and_run("int main() { int a = 3; int b = 7; return a + b; }") == 10);

    check("char var",
        compile_and_run("int main() { char c = 'A'; return c; }") == 65);

    // ---- If / Else ----
    std::cout << "\n-- If / Else --\n";

    check("if true",
        compile_and_run("int main() { if (1) { return 10; } return 20; }") == 10);

    check("if false",
        compile_and_run("int main() { if (0) { return 10; } return 20; }") == 20);

    check("if else true",
        compile_and_run("int main() { if (1) { return 10; } else { return 20; } }") == 10);

    check("if else false",
        compile_and_run("int main() { if (0) { return 10; } else { return 20; } }") == 20);

    check("if with comparison",
        compile_and_run("int main() { int x = 5; if (x > 3) { return 1; } return 0; }") == 1);

    // ---- Compound Assignment ----
    std::cout << "\n-- Compound Assignment --\n";

    check("plus assign",
        compile_and_run(R"(
        int main() {
            int a = 10;
            a += 5;
            return a;
        }
    )") == 15);

    check("minus assign",
        compile_and_run(R"(
        int main() {
            int a = 10;
            a -= 3;
            return a;
        }
    )") == 7);

    check("star assign",
        compile_and_run(R"(
        int main() {
            int a = 4;
            a *= 3;
            return a;
        }
    )") == 12);

    check("slash assign",
        compile_and_run(R"(
        int main() {
            int a = 10;
            a /= 2;
            return a;
        }
    )") == 5);

    check("percent assign",
        compile_and_run(R"(
        int main() {
            int a = 10;
            a %= 3;
            return a;
        }
    )") == 1);

    check("compound chain",
        compile_and_run(R"(
        int main() {
            int a = 10;
            a += 5;
            a -= 3;
            a *= 2;
            a /= 4;
            a %= 3;
            return a;
        }
    )") == 0);

    cleanup_test_dir();

    return 0;
}