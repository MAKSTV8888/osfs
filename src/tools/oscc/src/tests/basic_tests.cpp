#include "test_helpers.h"

#include <shared/opcode.h>
#include <shared/app_format.h>
#include <oscc/codegen/app_writer.h>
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
        using namespace runtime::vm64;
        uint8_t guest[256]{};
        runtime::VM64Config config{};
        config.memory_base = guest; config.memory_size = sizeof(guest);
#if defined(_WIN32) && defined(_M_X64)
        const auto compare = [&](const std::vector<Instruction>& code, const std::vector<Value>& constants,
                                 runtime::VM64Config limits = {}) {
            const std::array<Function, 1> functions{{ { code, 0, 0 } }};
            std::vector<uint8_t> image;
            if (encode_test_image({ functions, constants, 0 }, image) != ImageError::None) return false;
            limits.memory_base = guest; limits.memory_size = sizeof(guest);
            const auto expected = runtime::execute_experimental_vm64_image(image.data(), image.size(), limits);
            const auto actual = runtime::execute_experimental_vm64_masm(image.data(), image.size(), limits);
            return expected.status == actual.status && expected.detail == actual.detail && expected.value == actual.value;
        };
        const std::array<Opcode, 12> binary_ops{{ Opcode::ADD_I32, Opcode::SUB_I32, Opcode::MUL_I32,
            Opcode::ADD_I64, Opcode::SUB_I64, Opcode::MUL_I64, Opcode::CMP_EQ, Opcode::CMP_NE,
            Opcode::CMP_LT_I32, Opcode::CMP_LT_U32, Opcode::CMP_LT_I64, Opcode::CMP_LT_U64 }};
        const std::array<Value, 8> edges{{ 0, 1, UINT64_MAX, 0x80000000ULL, 0xffffffffULL,
            0x100000000ULL, 0x8000000000000000ULL, 0x7fffffffffffffffULL }};
        bool binary_ok = true;
        for (Opcode op : binary_ops) for (Value a : edges) for (Value b : edges) {
            const std::vector<Instruction> code{ { Opcode::PUSH_POOL64, 0 }, { Opcode::PUSH_POOL64, 1 }, { op, 0 }, { Opcode::RET, 0 } };
            if (!compare(code, { a, b })) binary_ok = false;
        }
        check("VM64 MASM stack arithmetic matches reference", binary_ok);
        bool basic_ok = true;
        basic_ok &= compare({ { Opcode::PUSH_I32, -1 }, { Opcode::RET, 0 } }, {});
        basic_ok &= compare({ { Opcode::PUSH_U32, -1 }, { Opcode::HALT, 0 } }, {});
        basic_ok &= compare({ { Opcode::PUSH_I32, 1 }, { Opcode::PUSH_I32, 41 }, { Opcode::SWAP, 0 },
                              { Opcode::DUP, 0 }, { Opcode::POP, 0 }, { Opcode::ADD_I32, 0 }, { Opcode::RET, 0 } }, {});
        basic_ok &= compare({ { Opcode::PUSH_I32, 0 }, { Opcode::NOT, 0 }, { Opcode::RET, 0 } }, {});
        basic_ok &= compare({ { Opcode::PUSH_I32, 0 }, { Opcode::JMP_IF_FALSE, 4 }, { Opcode::PUSH_I32, 0 },
                              { Opcode::RET, 0 }, { Opcode::PUSH_I32, 42 }, { Opcode::RET, 0 } }, {});
        basic_ok &= compare({ { Opcode::PUSH_I32, 1 }, { Opcode::JMP_IF_TRUE, 4 }, { Opcode::PUSH_I32, 0 },
                              { Opcode::RET, 0 }, { Opcode::PUSH_I32, 42 }, { Opcode::RET, 0 } }, {});
        basic_ok &= compare({ { Opcode::JMP, 2 }, { Opcode::PUSH_I32, 0 }, { Opcode::PUSH_I32, 42 }, { Opcode::RET, 0 } }, {});
        check("VM64 MASM stack and branches match reference", basic_ok);
        runtime::VM64Config limited{}; limited.max_values = 1;
        bool errors_ok = compare({ { Opcode::POP, 0 }, { Opcode::RET, 0 } }, {});
        errors_ok &= compare({ { Opcode::PUSH_I32, 1 }, { Opcode::DUP, 0 }, { Opcode::RET, 0 } }, {}, limited);
        errors_ok &= compare({ { Opcode::PUSH_I32, 1 } }, {});
        limited = {}; limited.max_steps = 10;
        errors_ok &= compare({ { Opcode::JMP, 0 } }, {}, limited);
        check("VM64 MASM error and resource limits match reference", errors_ok);
        const auto compare_memory = [&](const std::vector<Instruction>& code, const std::vector<Value>& constants,
                                        uint64_t frame_size = 32) {
            const std::array<Function, 1> functions{{ { code, 0, frame_size } }};
            std::vector<uint8_t> image;
            if (encode_test_image({ functions, constants, 0 }, image) != ImageError::None) return false;
            std::array<uint8_t, 256> reference{}, actual{};
            reference.fill(0xa5); actual = reference;
            runtime::VM64Config settings{};
            settings.memory_base = reference.data(); settings.memory_size = reference.size();
            const auto expected = runtime::execute_experimental_vm64_image(image.data(), image.size(), settings);
            settings.memory_base = actual.data();
            const auto got = runtime::execute_experimental_vm64_masm(image.data(), image.size(), settings);
            return expected.status == got.status && expected.detail == got.detail && expected.value == got.value && reference == actual;
        };
        const std::array<Opcode, 7> loads{{ Opcode::LOAD_I8, Opcode::LOAD_U8, Opcode::LOAD_I16,
            Opcode::LOAD_U16, Opcode::LOAD_I32, Opcode::LOAD_U32, Opcode::LOAD_64 }};
        const std::array<Opcode, 4> stores{{ Opcode::STORE_8, Opcode::STORE_16, Opcode::STORE_32, Opcode::STORE_64 }};
        const std::array<Value, 10> addresses{{ 0, 1, 7, 8, 247, 248, 249, 255, 256, UINT64_MAX }};
        bool memory_ok = true;
        for (Opcode op : loads) for (Value address : addresses)
            memory_ok &= compare_memory({ { Opcode::PUSH_POOL64, 0 }, { op, 0 }, { Opcode::RET, 0 } }, { address });
        for (Opcode op : stores) for (Value address : addresses)
            memory_ok &= compare_memory({ { Opcode::PUSH_POOL64, 0 }, { Opcode::PUSH_POOL64, 1 },
                                          { op, 0 }, { Opcode::PUSH_I32, 42 }, { Opcode::RET, 0 } },
                                        { address, 0x8765432187654321ULL });
        memory_ok &= compare_memory({ { Opcode::LOCAL_ADDR, 8 }, { Opcode::PUSH_I32, -1 }, { Opcode::STORE_32, 0 },
                                      { Opcode::LOCAL_ADDR, 8 }, { Opcode::LOAD_I32, 0 }, { Opcode::RET, 0 } }, {});
        memory_ok &= compare_memory({ { Opcode::LOCAL_ADDR, 0 }, { Opcode::LOAD_64, 0 }, { Opcode::RET, 0 } }, {});
        memory_ok &= compare_memory({ { Opcode::LOCAL_ADDR, 32 }, { Opcode::LOAD_64, 0 }, { Opcode::RET, 0 } }, {});
        memory_ok &= compare_memory({ { Opcode::POP, 0 }, { Opcode::RET, 0 } }, {}, 256);
        check("VM64 MASM guest memory and local frame match reference", memory_ok);
        const std::array<Instruction, 2> unsupported_code{{ { Opcode::PUSH_I32, 8 }, { Opcode::DIV_I32, 0 } }};
        const std::array<Function, 1> unsupported_functions{{ { unsupported_code, 0, 0 } }};
        std::vector<uint8_t> unsupported_image;
        const bool encoded = encode_test_image({ unsupported_functions, {}, 0 }, unsupported_image) == ImageError::None;
        const auto result = encoded ? runtime::execute_experimental_vm64_masm(unsupported_image.data(), unsupported_image.size(), config)
                                    : runtime::VM64Result{ runtime::VM64Status::InvalidImage, 0, 0 };
        check("VM64 MASM rejects unsupported opcode", result.status == runtime::VM64Status::UnsupportedProgram);
#else
        check("VM64 MASM reports unavailable on non-Windows hosts",
            runtime::execute_experimental_vm64_masm(nullptr, 0, config).status == runtime::VM64Status::BackendUnavailable);
#endif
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
            const auto masm_result = encoded ? runtime::execute_experimental_vm64_masm(image.data(), image.size(), config)
                                             : runtime::VM64Result{ runtime::VM64Status::InvalidImage, 0, 0 };
            check("runtime VM64 MASM guest address above 4 GiB", masm_result.status == runtime::VM64Status::Success && masm_result.value == 42);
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
        compile_and_run("int main() { return @1; }").status == RunStatus::LexerError);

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
    {
        // Test the same OSAP parser used by kernel::launch_app against actual
        // writer output and malformed files, independent of filesystem access.
        const auto image = image_with_strings({});
        oscc::codegen::AppWriter writer;
        const auto app = writer.write_app(image);
        if (app.size() < sizeof(shared::app::Header) + sizeof(shared::app::SectionHeader)) {
            check("app writer produces a complete header", false);
            return 1;
        }
        shared::app::CodeRange range{ 11, 22 };
        const bool parsed = shared::app::find_code(app.data(), app.size(), range);
        check("app writer and kernel parser agree", parsed && range.size == image.size() &&
            std::equal(image.begin(), image.end(), app.begin() + static_cast<size_t>(range.offset)));
        std::vector<uint8_t> payload;
        if (parsed) payload.assign(app.begin() + static_cast<size_t>(range.offset), app.begin() + static_cast<size_t>(range.offset + range.size));
        check("app parser payload executes", parsed && run_image(payload) == 42);
        shared::app::SectionHeader wrap{}; wrap.offset = UINT32_MAX - 1; wrap.size = 8;
        check("app section arithmetic does not wrap", !shared::app::validate_section(wrap, 100));
        const auto rejects = [&](const std::vector<uint8_t>& bad) {
            shared::app::CodeRange unchanged{ 11, 22 };
            return !shared::app::find_code(bad.data(), bad.size(), unchanged) && unchanged.offset == 11 && unchanged.size == 22;
        };
        bool truncated_ok = true;
        for (size_t size = 0; size < app.size(); ++size) {
            if (!rejects(std::vector<uint8_t>(app.begin(), app.begin() + size))) { truncated_ok = false; break; }
        }
        check("app parser rejects every truncation", truncated_ok);
        check("app parser rejects null and inconsistent size", !shared::app::find_code(nullptr, 0, range) &&
            !shared::app::find_code(app.data(), uint64_t{UINT32_MAX} + 1, range));
        const auto bad_header = [&](auto change) {
            auto bytes = app;
            shared::app::Header h{}; std::memcpy(&h, bytes.data(), sizeof(h));
            change(h); std::memcpy(bytes.data(), &h, sizeof(h));
            return rejects(bytes);
        };
        check("app parser rejects invalid header fields",
            bad_header([](auto& h) { h.magic = 0; }) &&
            bad_header([](auto& h) { h.version = 2; }) &&
            bad_header([](auto& h) { h.total_size--; }) &&
            bad_header([](auto& h) { h.section_count = shared::app::MAX_SECTIONS + 1; }) &&
            bad_header([](auto& h) { h.entry_section = 1; }) &&
            bad_header([](auto& h) { h.entry_offset = 1; }) &&
            bad_header([](auto& h) { h.entry_function = 1; }) &&
            bad_header([](auto& h) { h.reserved[0] = 1; }));
        const auto bad_section = [&](auto change) {
            auto bytes = app;
            shared::app::SectionHeader s{}; std::memcpy(&s, bytes.data() + sizeof(shared::app::Header), sizeof(s));
            change(s); std::memcpy(bytes.data() + sizeof(shared::app::Header), &s, sizeof(s));
            return rejects(bytes);
        };
        check("app parser rejects invalid section ranges and types",
            bad_section([](auto& s) { s.offset = UINT32_MAX - 1; s.size = 8; }) &&
            bad_section([](auto& s) { s.offset = 0; }) &&
            bad_section([](auto& s) { s.size = 0; }) &&
            bad_section([](auto& s) { s.size = UINT32_MAX; }) &&
            bad_section([](auto& s) { s.type = static_cast<uint32_t>(shared::app::SectionType::Data); }));
        auto overlap = app;
        shared::app::Header h{}; std::memcpy(&h, overlap.data(), sizeof(h));
        shared::app::SectionHeader section{};
        section.type = static_cast<uint32_t>(shared::app::SectionType::Code);
        section.offset = static_cast<uint32_t>(range.offset);
        section.size = static_cast<uint32_t>(range.size);
        overlap.insert(overlap.begin() + sizeof(h) + sizeof(section), sizeof(section), 0);
        h.section_count = 2; h.total_size = static_cast<uint32_t>(overlap.size());
        section.offset += sizeof(section);
        std::memcpy(overlap.data(), &h, sizeof(h));
        std::memcpy(overlap.data() + sizeof(h), &section, sizeof(section));
        std::memcpy(overlap.data() + sizeof(h) + sizeof(section), &section, sizeof(section));
        check("app parser rejects overlapping sections", rejects(overlap));
        section.offset += section.size - 1;
        section.size = 1;
        std::memcpy(overlap.data() + sizeof(h) + sizeof(section), &section, sizeof(section));
        check("app parser rejects one-byte overlap", rejects(overlap));
        section.offset += 1;
        overlap.push_back(42);
        ++h.total_size;
        std::memcpy(overlap.data(), &h, sizeof(h));
        std::memcpy(overlap.data() + sizeof(h) + sizeof(section), &section, sizeof(section));
        shared::app::CodeRange second{};
        check("app parser accepts adjacent sections", shared::app::find_code(overlap.data(), overlap.size(), second) && second.size == image.size());
        uint64_t seed = 0x9e3779b97f4a7c15ULL;
        const auto random = [&]() { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; };
        bool mutations_ok = true;
        for (int i = 0; i < 5000 && mutations_ok; ++i) {
            auto bytes = app;
            for (int j = 0; j < 1 + i % 3; ++j) bytes[random() % bytes.size()] = static_cast<uint8_t>(random());
            shared::app::CodeRange result{ 11, 22 };
            if (shared::app::find_code(bytes.data(), bytes.size(), result))
                mutations_ok = result.size != 0 && result.offset <= bytes.size() && result.size <= bytes.size() - result.offset;
            else mutations_ok = result.offset == 11 && result.size == 22;
        }
        check("app parser bounded under mutated headers", mutations_ok);
    }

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
        uint8_t memory[11]{};
        auto config = runtime::create_default_config();
        config.memory_base = memory; config.memory_size = sizeof(memory);
        const auto result = runtime::execute_image(image.data(), static_cast<uint32_t>(image.size()), config);
        return !result.success && result.error_code == static_cast<int32_t>(runtime::ErrorCode::StackOverflow);
        }());
    check("image loader accepts exact string buffer", [&]() {
        const auto image = image_with_strings({ 3, 0, 0, 0, 'a', 'b', 'c' });
        uint8_t memory[12]{};
        auto config = runtime::create_default_config();
        config.memory_base = memory; config.memory_size = sizeof(memory);
        const auto result = runtime::execute_image(image.data(), static_cast<uint32_t>(image.size()), config);
        return result.success && result.exit_code == 42 && std::memcmp(memory + 8, "abc", 4) == 0;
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