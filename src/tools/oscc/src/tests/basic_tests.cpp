#include "test_helpers.h"

#include <shared/opcode.h>
#include <runtime/vm64_api.h>
#include <runtime/vm64_image.h>
#include <array>
#include <cstring>

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#elif defined(__linux__)
#include <sys/mman.h>
#endif

using namespace test;

int run_basic_tests() {
    std::cout << "\n=== Basic Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // Exercise the exported runtime entry point, including the Windows DLL,
    // with a serialized image. VM64 is still a reference experiment.
    {
        using namespace runtime::vm64;
        const std::array<Instruction, 2> code{{ { Opcode::PUSH_POOL64, 0 }, { Opcode::RET, 0 } }};
        const std::array<Function, 1> functions{{ { code, 0, 0 } }};
        const std::array<Value, 1> constants{{ 0x10000002aULL }};
        std::vector<uint8_t> image;
        const bool encoded = encode_test_image({ functions, constants, 0 }, image) == ImageError::None;
        std::array<uint8_t, 256> memory{};
        runtime::VM64Config config{};
        config.memory_base = memory.data();
        config.memory_size = memory.size();
        const auto result = encoded ? runtime::execute_experimental_vm64_image(image.data(), image.size(), config)
                                    : runtime::VM64Result{ runtime::VM64Status::InvalidImage, 0, 0 };
        check("runtime VM64 API preserves 64-bit result", result.status == runtime::VM64Status::Success && result.value == 0x10000002aULL);
        check("runtime VM64 API rejects null image", runtime::execute_experimental_vm64_image(nullptr, image.size(), config).status == runtime::VM64Status::InvalidArgument);
        auto bad = image;
        if (!bad.empty()) bad[0] = 0;
        check("runtime VM64 API rejects corrupt image", encoded && runtime::execute_experimental_vm64_image(bad.data(), bad.size(), config).status == runtime::VM64Status::InvalidImage);
        auto limited = config; limited.max_image_bytes = 1;
        check("runtime VM64 API enforces image limit", encoded && runtime::execute_experimental_vm64_image(image.data(), image.size(), limited).status == runtime::VM64Status::ImageLimitExceeded);
        limited = config; limited.max_steps = 1;
        const auto stopped = encoded ? runtime::execute_experimental_vm64_image(image.data(), image.size(), limited)
                                     : runtime::VM64Result{ runtime::VM64Status::InvalidImage, 0, 0 };
        check("runtime VM64 API reports instruction limit", stopped.status == runtime::VM64Status::ExecutionFailed && stopped.detail == static_cast<int32_t>(Error::StepLimit));
        limited = config; limited.memory_base = nullptr;
        check("runtime VM64 API rejects null memory", encoded && runtime::execute_experimental_vm64_image(image.data(), image.size(), limited).status == runtime::VM64Status::InvalidArgument);
        limited = config; limited.max_frames = 0;
        const auto invalid_limits = encoded ? runtime::execute_experimental_vm64_image(image.data(), image.size(), limited)
                                            : runtime::VM64Result{ runtime::VM64Status::InvalidImage, 0, 0 };
        check("runtime VM64 API rejects invalid execution limits", invalid_limits.status == runtime::VM64Status::ExecutionFailed && invalid_limits.detail == static_cast<int32_t>(Error::InvalidProgram));
        std::array<uint8_t, 256> overlap{};
        if (encoded && image.size() <= overlap.size()) std::copy(image.begin(), image.end(), overlap.begin());
        auto overlap_config = config; overlap_config.memory_base = overlap.data();
        const auto overlap_result = encoded && image.size() <= overlap.size()
            ? runtime::execute_experimental_vm64_image(overlap.data(), image.size(), overlap_config)
            : runtime::VM64Result{ runtime::VM64Status::InvalidImage, 0, 0 };
        check("runtime VM64 API permits overlapping image and memory", overlap_result.status == runtime::VM64Status::Success && overlap_result.value == 0x10000002aULL);
        std::vector<uint8_t> high_image;
        const bool high_encoded = encode_test_image({ functions, constants, 0, 512 }, high_image) == ImageError::None;
        const auto before = memory;
        check("runtime VM64 API rejects oversized heap before writes", high_encoded &&
            runtime::execute_experimental_vm64_image(high_image.data(), high_image.size(), config).status == runtime::VM64Status::ImageLimitExceeded && memory == before);
    }

    {
        // The same exported API must not narrow guest addresses at 4 GiB.
        constexpr uint64_t high = 0x100000000ULL;
        constexpr size_t committed = 131072;
        const size_t length = static_cast<size_t>(high + committed);
        uint8_t* region = nullptr;
#if defined(_WIN32)
        region = static_cast<uint8_t*>(VirtualAlloc(nullptr, length, MEM_RESERVE, PAGE_NOACCESS));
        if (region && !VirtualAlloc(region + high, committed, MEM_COMMIT, PAGE_READWRITE)) {
            VirtualFree(region, 0, MEM_RELEASE); region = nullptr;
        }
#elif defined(__linux__)
        void* mapping = mmap(nullptr, length, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mapping != MAP_FAILED) {
            region = static_cast<uint8_t*>(mapping);
            if (mprotect(region + high, committed, PROT_READ | PROT_WRITE) != 0) {
                munmap(region, length); region = nullptr;
            }
        }
#endif
        if (region) {
            using namespace runtime::vm64;
            const std::array<Instruction, 6> code{{
                { Opcode::PUSH_POOL64, 0 }, { Opcode::PUSH_I32, 42 }, { Opcode::STORE_64, 0 },
                { Opcode::PUSH_POOL64, 0 }, { Opcode::LOAD_64, 0 }, { Opcode::RET, 0 }
            }};
            const std::array<Function, 1> functions{{ { code, 0, 8 } }};
            const std::array<Value, 1> constants{{ high + 8 }};
            std::vector<uint8_t> image;
            const bool encoded = encode_test_image({ functions, constants, 0, high + 65536 }, image) == ImageError::None;
            runtime::VM64Config config{};
            config.memory_base = region;
            config.memory_size = length;
            const auto result = encoded ? runtime::execute_experimental_vm64_image(image.data(), image.size(), config)
                                        : runtime::VM64Result{ runtime::VM64Status::InvalidImage, 0, 0 };
            check("runtime VM64 API guest address above 4 GiB", result.status == runtime::VM64Status::Success && result.value == 42);
#if defined(_WIN32)
            VirtualFree(region, 0, MEM_RELEASE);
#elif defined(__linux__)
            munmap(region, length);
#endif
        }
        else std::cout << "  [SKIP] runtime VM64 API sparse memory above 4 GiB unavailable\n";
    }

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