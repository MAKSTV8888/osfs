#include "lower.h"
#include "aggregate_resolver.h"

#include <oscc/codegen/bytecode_generator.h>
#include <oscc/codegen/image_writer.h>
#include <oscc/frontend/lexer.h>
#include <oscc/frontend/parser.h>
#include <oscc/frontend/preprocessor.h>
#include <oscc/semantic/semantic_analyzer.h>
#include <runtime/api.h>
#include <runtime/vm64_image.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <random>
#include <stdexcept>
#include <span>
#include <string>
#include <vector>

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#elif defined(__linux__)
#include <sys/mman.h>
#endif

namespace {
    using namespace oscc::frontend;
    using namespace runtime::vm64;

#if defined(_MSC_VER) && defined(_M_X64)
    // Native MSVC counterparts of the parsed declarations below. The oracle
    // checks the complete parser -> AST resolver path, not production codegen.
    struct NativePair {
        char c;
        int i;
        short s;
    };
    union NativeChoice {
        char c;
        int i;
    };
    struct NativeBox {
        char tag;
        NativeChoice choice;
        int* p;
    };
    struct NativeNode {
        NativeNode* next;
        int value;
    };
    struct NativeTwo {
        NativePair first;
        NativePair second;
    };
#endif

    enum class Stage {
        Success,
        Lexer,
        Preprocess,
        Parser,
        Semantic,
        Unsupported,
        Encode,
        Decode,
        VM,
        Differential
    };

    struct Outcome {
        Stage stage;
        Value value;
        std::string message;
    };

    Outcome run_tokens(std::vector<Token> tokens, std::span<uint8_t> memory, bool compare_old = true) {
        Parser parser(std::move(tokens));
        auto ast = parser.parse_program();
        if (parser.has_errors()) {
            return { Stage::Parser, 0, parser.get_errors().front().message };
        }

        oscc::semantic::SemanticAnalyzer analyzer;
        if (!analyzer.analyze(*ast, "<vm64-test>")) {
            return { Stage::Semantic, 0, analyzer.get_errors().front().message };
        }

        oscc::experiment::Vm64Subset lowered;
        std::string error;
        if (!oscc::experiment::lower_vm64_subset(*ast, lowered, error)) {
            return { Stage::Unsupported, 0, error };
        }
        std::vector<runtime::vm64::Function> views;
        for (const auto& function : lowered.program.functions) {
            views.push_back({ function.instructions, function.parameter_count, function.frame_size });
        }
        std::vector<uint8_t> bytes;
        if (encode_test_image(
                { views,
                  lowered.program.constants,
                  lowered.program.entry_function,
                  lowered.program.required_heap_end },
                bytes
            ) != ImageError::None) {
            return { Stage::Encode, 0, "invalid lowered program" };
        }
        OwnedProgram decoded;
        if (decode_test_image(bytes, decoded) != ImageError::None) {
            return { Stage::Decode, 0, "invalid test image" };
        }
        if (decoded.required_heap_end != lowered.program.required_heap_end) {
            return { Stage::Decode, 0, "heap metadata mismatch" };
        }
        Limits limits{};
        // After serialization, the decoded image supplies the requirement.
        limits.heap_end = decoded.required_heap_end;
        limits.max_steps = 10000;
        const Result result = decoded.execute(memory, limits);
        if (!result.success()) {
            return { Stage::VM, 0, std::to_string(static_cast<int>(result.error)) };
        }

        if (!compare_old) {
            return { Stage::Success, result.value, {} };
        }

        // For the common subset, run the same analyzed AST through the old
        // code generator and reference VM on a separate, small memory buffer.
        oscc::codegen::BytecodeGenerator old_generator;
        const auto module = old_generator.generate(*ast);
        oscc::codegen::ImageWriter writer;
        const auto old_image = writer.write_runtime_image(module, old_generator.get_string_table());
        std::vector<uint8_t> old_memory(4096);
        runtime::VMConfig old_config = runtime::create_default_config();
        old_config.memory_base = old_memory.data();
        old_config.memory_size = static_cast<uint32_t>(old_memory.size());
        old_config.heap_start = 4;
        const auto old_result =
            runtime::execute_image(old_image.data(), static_cast<uint32_t>(old_image.size()), old_config);
        if (!old_result.success ||
            static_cast<Value>(static_cast<int64_t>(old_result.exit_code)) != result.value) {
            return { Stage::Differential, result.value, "old backend disagreed or failed" };
        }
        return { Stage::Success, result.value, {} };
    }

    Outcome run(const std::string& source, std::span<uint8_t> memory, bool compare_old = true) {
        Lexer lexer(source, "<vm64-test>");
        std::vector<Token> tokens;
        while (true) {
            Token token = lexer.get_next_token();
            if (token.type == TokenType::ERROR_TOKEN) {
                return { Stage::Lexer, 0, token.value };
            }
            const bool end = token.type == TokenType::END_OF_FILE;
            tokens.push_back(std::move(token));
            if (end) {
                break;
            }
        }
        return run_tokens(std::move(tokens), memory, compare_old);
    }

    class FixtureDirectory {
    public:
        FixtureDirectory() {
            std::random_device random;
            const auto root = std::filesystem::temp_directory_path();
            for (int attempt = 0; attempt < 128; ++attempt) {
                auto candidate =
                    root / ("oscc-vm64-" + std::to_string(random()) + "-" + std::to_string(random()));
                std::error_code error;
                if (std::filesystem::create_directory(candidate, error)) {
                    _path = std::move(candidate);
                    return;
                }
                if (error) {
                    throw std::filesystem::filesystem_error("cannot create test fixture", candidate, error);
                }
            }
            throw std::runtime_error("cannot create unique test fixture");
        }
        ~FixtureDirectory() {
            std::error_code ignored;
            std::filesystem::remove_all(_path, ignored);
        }
        const std::filesystem::path& path() const {
            return _path;
        }
        FixtureDirectory(const FixtureDirectory&) = delete;
        FixtureDirectory& operator=(const FixtureDirectory&) = delete;

    private:
        std::filesystem::path _path;
    };

    bool write(const std::filesystem::path& path, const std::string& content) {
        std::ofstream output(path, std::ios::binary);
        output << content;
        return output.good();
    }

    Outcome run_file(const std::filesystem::path& file, std::span<uint8_t> memory) {
        Preprocessor preprocessor("");
        if (!preprocessor.process(file.string()) || preprocessor.has_errors()) {
            return { Stage::Preprocess, 0, "preprocessing failed" };
        }
        return run_tokens(preprocessor.get_tokens(), memory);
    }
} // namespace

int main() {
    int passed = 0, failed = 0;
    std::vector<uint8_t> memory(4096);
    auto value = [&](const char* name, const std::string& code, Value expected) {
        const Outcome result = run(code, memory);
        if (result.stage == Stage::Success && result.value == expected) {
            ++passed;
        }
        else {
            std::cerr << "FAIL " << name << ": stage=" << static_cast<int>(result.stage)
                      << " value=" << result.value << " detail=" << result.message << '\n';
            ++failed;
        }
    };
    auto target_value = [&](const char* name, const std::string& code, Value expected) {
        const Outcome result = run(code, memory, false);
        if (result.stage == Stage::Success && result.value == expected) {
            ++passed;
        }
        else {
            std::cerr << "FAIL " << name << ": stage=" << static_cast<int>(result.stage)
                      << " value=" << result.value << " detail=" << result.message << '\n';
            ++failed;
        }
    };
    auto rejected = [&](const char* name, const std::string& code, Stage stage) {
        const Outcome result = run(code, memory);
        if (result.stage == stage) {
            ++passed;
        }
        else {
            std::cerr << "FAIL " << name << ": stage=" << static_cast<int>(result.stage)
                      << " expected=" << static_cast<int>(stage) << " detail=" << result.message << '\n';
            ++failed;
        }
    };

    value("constant", "int main() { return 42; }", 42);
    value("signed arithmetic", "int main() { return -9 / 2 + 46; }", 42);
    value("local variables", "int main() { int a = 19; int b = 23; return a + b; }", 42);
    target_value("sizeof pointer is 8", "int main() { return sizeof(int*); }", 8);
    target_value(
        "sizeof pointer direct initializer", "int main() { int size = sizeof(int*); return size; }", 8
    );
    value("sizeof float is 4", "int main() { return sizeof(float); }", 4);
    value("sizeof float direct initializer", "int main() { int n = sizeof(float); return n; }", 4);
    target_value("sizeof void pointer is 8", "int main() { return sizeof(void*); }", 8);
    value("sizeof long is 4", "int main() { return sizeof(long); }", 4);
    value("sizeof short is 2", "int main() { return sizeof(short); }", 2);
    target_value("sizeof local pointer", "int main() { int x = 1; int* p = &x; return sizeof(p); }", 8);
    target_value("sizeof local array", "int main() { int values[3]; return sizeof(values); }", 12);
    target_value("sizeof global", "char global; int main() { return sizeof(global); }", 1);
    target_value(
        "sizeof shadowed identifier",
        "int main() { int value = 0; { char value = 3; return sizeof(value); } return 0; }",
        1
    );
    target_value(
        "sizeof identifier initializer",
        "int main() { float value = 1.0f; int n = sizeof(value); return n; }",
        4
    );
    rejected(
        "sizeof update expression remains unsupported",
        "int main() { int x = 1; return sizeof(x++); }",
        Stage::Unsupported
    );
    rejected(
        "sizeof in arithmetic is not yet supported",
        "int main() { return sizeof(int*) + 1; }",
        Stage::Unsupported
    );
    target_value(
        "sizeof padded struct",
        "struct Pair { char c; int i; short s; }; int main() { return sizeof(struct Pair); }",
        12
    );
    target_value(
        "sizeof union", "union Choice { char c; int* p; }; int main() { return sizeof(union Choice); }", 8
    );
    target_value(
        "sizeof nested struct direct initializer",
        "union Choice { char c; int i; }; struct Box { char tag; union Choice choice; int* p; }; "
        "int main() { int n = sizeof(struct Box); return n; }",
        16
    );
    target_value(
        "sizeof recursive pointer struct",
        "struct Node { struct Node* next; int value; }; int main() { return sizeof(struct Node); }",
        16
    );
    target_value(
        "sizeof aggregate pointer",
        "struct Pair { char c; int i; }; int main() { return sizeof(struct Pair*); }",
        8
    );
    rejected(
        "array fields remain unsupported in experimental VM64",
        "struct S { int a[2]; }; int main() { return sizeof(S); }",
        Stage::Unsupported
    );
    rejected(
        "aggregate local still unsupported",
        "struct Pair { char c; int i; }; int main() { struct Pair p; return 0; }",
        Stage::Unsupported
    );
    rejected(
        "sizeof aggregate arithmetic still unsupported",
        "struct Pair { char c; int i; }; int main() { return sizeof(struct Pair) + 1; }",
        Stage::Unsupported
    );
    rejected(
        "enum member remains unsupported",
        "enum Flag { First = 1 }; struct Box { enum Flag f; }; int main() { return sizeof(struct Box); }",
        Stage::Unsupported
    );
    rejected(
        "recursive aggregate by value is diagnosed",
        "struct Cycle { struct Cycle next; }; int main() { return sizeof(struct Cycle); }",
        Stage::Semantic
    );
    rejected(
        "unused invalid aggregate is not silently accepted",
        "struct Empty { }; int main() { return 0; }",
        Stage::Semantic
    );
#if defined(_MSC_VER) && defined(_M_X64)
    target_value(
        "sizeof parsed struct vs MSVC",
        "struct Pair { char c; int i; short s; }; int main() { return sizeof(struct Pair); }",
        sizeof(NativePair)
    );
    target_value(
        "sizeof parsed nested aggregate vs MSVC",
        "union Choice { char c; int i; }; struct Box { char tag; union Choice choice; int* p; }; "
        "int main() { return sizeof(struct Box); }",
        sizeof(NativeBox)
    );
#endif
    // Exponential by-value type sizes exercise the int boundary without
    // allocating the corresponding guest memory or relying on a huge source.
    std::string large_types = "struct S0 { int value; }; ";
    for (int i = 1; i <= 29; ++i) {
        const std::string previous = "struct S" + std::to_string(i - 1);
        large_types += "struct S" + std::to_string(i) + " { " + previous + " a; " + previous + " b; }; ";
    }
    target_value(
        "sizeof aggregate below signed-int limit",
        large_types + "int main() { return sizeof(struct S28); }",
        uint64_t{ 1 } << 30
    );
    rejected(
        "sizeof aggregate above signed-int limit",
        large_types + "int main() { return sizeof(struct S29); }",
        Stage::Unsupported
    );
    value("signed char local", "int main() { char x = 255; return x; }", UINT64_MAX);
    value("narrow assignment expression", "int main() { char x = 0; return (x = 255); }", UINT64_MAX);
    value("signed short local", "int main() { short x = 65535; return x; }", UINT64_MAX);
    value(
        "signed narrow parameters",
        "int sum(char a, short b, int c) { return a + b + c; } int main() { return sum(255, 65534, 45); }",
        42
    );
    value("long is 32-bit", "int main() { long x = 42; return x; }", 42);
    value("char literal", "int main() { return 'A'; }", 65);
    value("narrow update", "int main() { char x = 127; x++; return x; }", static_cast<Value>(-128));
    value("direct call", "int add(int a, int b) { return a + b; } int main() { return add(19, 23); }", 42);
    target_value(
        "local function pointer",
        "int add(int x) { return x + 1; } int main() { int (*fn)(int) = add; return fn(41); }",
        42
    );
    target_value(
        "function pointer reassignment",
        "int a(int x) { return x + 1; } int b(int x) { return x + 2; } int main() { int (*fn)(int) = a; fn = "
        "b; return fn(40); }",
        42
    );
    target_value(
        "global function pointer",
        "int add(int x) { return x + 1; } int (*fn)(int) = add; int main() { return fn(41); }",
        42
    );
    target_value(
        "function pointer typedef",
        "typedef int (*Fn)(int); int add(int x) { return x + 1; } int main() { Fn f = add; return f(41); }",
        42
    );
    target_value(
        "function pointer multiple arguments",
        "int add(int x, int y) { return x + y; } int main() { int (*fn)(int, int) = add; return fn(20, 22); "
        "}",
        42
    );
    target_value(
        "function pointer parameter conversion",
        "int f(char c, float x) { return c + x; } int main() { int (*fn)(char, float) = f; return fn(255, "
        "43); }",
        42
    );
    value(
        "parenthesized function pointer call",
        "int f(int x) { return x + 1; } int main() { int (*fn)(int) = f; return (fn)(41); }",
        42
    );
    target_value(
        "zero argument function pointer",
        "int f() { return 42; } int main() { int (*fn)() = f; return fn(); }",
        42
    );
    target_value(
        "global function pointer assigned at runtime",
        "int f(int x) { return x + 1; } int (*fn)(int); int main() { fn = f; return fn(41); }",
        42
    );
    target_value(
        "function pointer parameter",
        "typedef int (*Fn)(int); int apply(Fn f, int x) { return f(x); } int add(int x) { return x + 1; } "
        "int main() { return apply(add, 41); }",
        42
    );
    target_value(
        "scalar array typedef uses the same VM64 lowering as a direct array",
        "typedef int Row[3]; int main(void) { Row a; a[1] = 42; return a[1]; }",
        42
    );
    rejected(
        "initialized incomplete array typedef remains outside VM64 subset",
        "typedef int A[]; int main(void) { A a={10,20,12}; return a[0]+a[1]+a[2]; }",
        Stage::Unsupported
    );
    rejected(
        "array of pointers to arrays remains outside VM64 subset",
        "int main(void) { int a[3]; int (*p[2])[3]; p[0]=&a; return 0; }",
        Stage::Unsupported
    );
    rejected(
        "multidimensional array typedef remains outside VM64 subset",
        "typedef int Matrix[2][3]; int main(void) { Matrix a; return a[0][0]; }",
        Stage::Unsupported
    );
    rejected(
        "callback array typedef remains outside VM64 subset",
        "typedef int (*Callbacks[2])(int); int main(void) { Callbacks a; return 0; }",
        Stage::Unsupported
    );
    rejected(
        "function returning pointer to array remains outside VM64 subset",
        "int a[3]; int (*factory(void))[3] { return &a; } int main(void) { return 0; }",
        Stage::Unsupported
    );
    rejected(
        "function returning function pointer remains outside VM64 subset",
        "int f(int x) { return x; } int (*factory(void))(int) { return f; } int main(void) { return 0; }",
        Stage::Unsupported
    );
    rejected(
        "named nested pointer to array remains outside VM64 subset",
        "int main(void) { int a[3]; int (*r)[3] = &a; int (**p)[3] = &r; return 0; }",
        Stage::Unsupported
    );
    rejected(
        "function pointer array remains outside VM64 subset",
        "int f(int x) { return x + 1; } int main() { int (*a[1])(int) = {f}; return a[0](41); }",
        Stage::Unsupported
    );
    target_value(
        "direct callback parameter declarator",
        "int apply(int (*fn)(int), int x) { return fn(x); } int add(int x) { return x + 1; } "
        "int main() { return apply(add, 41); }",
        42
    );
    target_value(
        "adjusted function parameter declarator",
        "int apply(int fn(int), int x) { return fn(x); } int add(int x) { return x + 1; } "
        "int main() { return apply(add, 41); }",
        42
    );
    rejected(
        "nested callback signature remains outside VM64 subset",
        "int invoke(int (*fn)(int), int x) { return fn(x); } "
        "int apply(int (*fn)(int (*)(int), int), int (*f)(int)) { return fn(f, 1); } "
        "int add(int x) { return x + 1; } int main() { return apply(invoke, add); }",
        Stage::Unsupported
    );
    target_value(
        "function pointer null comparison",
        "int main() { int (*fn)(int) = nullptr; return fn == nullptr; }",
        1
    );
    target_value(
        "function pointer size",
        "int f(int x) { return x; } int main() { int (*fn)(int) = f; return sizeof(fn); }",
        8
    );
    rejected(
        "null function pointer call", "int main() { int (*fn)(int) = nullptr; return fn(42); }", Stage::VM
    );
    rejected(
        "incompatible function pointer signature",
        "int add(int x, int y) { return x + y; } int main() { int (*fn)(int) = add; return 0; }",
        Stage::Semantic
    );
    value("null pointer comparison", "int main() { int* p = nullptr; return p == nullptr; }", 1);
    value("pointer condition", "int main() { int x = 42; int* p = &x; if (p) return *p; return 0; }", 42);
    value(
        "assign null pointer", "int main() { int x = 1; int* p = &x; p = nullptr; return p == nullptr; }", 1
    );
    rejected("null dereference fails in VM64", "int main() { int* p = nullptr; return *p; }", Stage::VM);
    value("local pointer", "int main() { int x = 42; int* p = &x; return *p; }", 42);
    target_value(
        "char pointer load and store",
        "int main() { char x = 1; char* p = &x; *p = 255; return *p; }",
        UINT64_MAX
    );
    target_value(
        "short pointer load and store",
        "int main() { short x = 1; short* p = &x; *p = 65535; return *p; }",
        UINT64_MAX
    );
    target_value(
        "long pointer parameter",
        "int read(long* p) { return *p; } int main() { long x = 42; return read(&x); }",
        42
    );
    target_value(
        "float pointer load and store",
        "int main() { float x = 1.0f; float* p = &x; *p = 42.0f; return *p; }",
        42
    );
    target_value(
        "char array indexing and pointer step",
        "int main() { char a[3]; a[0] = 3; a[1] = 42; char* p = a; return *(p + 1); }",
        42
    );
    target_value(
        "short array indexing and pointer step",
        "int main() { short a[3]; a[0] = 3; a[1] = 42; short* p = a; return *(1 + p); }",
        42
    );
    target_value(
        "float array indexing", "int main() { float a[3]; a[1] = 42.0f; float* p = a; return p[1]; }", 42
    );
    target_value("sizeof char array", "int main() { char a[3]; return sizeof(a); }", 3);
    target_value("sizeof short array", "int main() { short a[3]; return sizeof(a); }", 6);
    target_value("sizeof float array", "int main() { float a[3]; return sizeof(a); }", 12);
    target_value("string literal local", "int main() { char* text = \"abc\"; return text[1]; }", 98);
    target_value(
        "string literal parameter",
        "int read(char* s) { return s[0]; } int main() { return read(\"A\"); }",
        65
    );
    value("digraph blocks and arrays", "int main(void) <% int a<:2:>; a<:0:>=40; a<:1:>=2; return a<:0:>+a<:1:>; %>", 42);
    target_value("C11 u8 string literal", "int main() { char *p=u8\"hello\"; return p[1]; }", 101);
    target_value("string literal global", "char* text = \"hi\"; int main() { return text[1]; }", 105);
    target_value("string literal terminator", "int main() { char* text = \"a\"; return text[1]; }", 0);
    target_value(
        "string literal embedded null", "int main() { char* text = \"a\\0b\"; return text[2]; }", 98
    );
    target_value("empty string", "int main() { char* text = \"\"; return text[0]; }", 0);
    target_value(
        "global and local strings do not overlap",
        "char* text = \"A\"; int main() { char* other = \"B\"; return text[0] + other[0]; }",
        131
    );
    rejected(
        "string literal data budget",
        "int main() { char* s = \"" + std::string(262144, 'a') + "\"; return 0; }",
        Stage::Unsupported
    );
    rejected(
        "sizeof string expression remains unsupported",
        "int main() { return sizeof(\"abc\"); }",
        Stage::Unsupported
    );
    const std::string pointer_call =
        "int read(int* p) { return *p; } int main() { int x = 42; int* p = &x; return read(p); }";
    value("pointer parameter", pointer_call, 42);
    value(
        "recursive calls",
        "int fact(int n) { if (n < 2) return 1; return n * fact(n - 1); } int main() { return fact(10); }",
        3628800
    );
    value(
        "mixed 8-byte argument slots",
        "int f(char a, int* p, short b, float c) { return a + *p + b + c; } int main() { int x = 40; return "
        "f(255, &x, 65535, 4.5f); }",
        42
    );
    value(
        "float to char assignment expression", "int main() { char x = 0; return (x = 255.0f); }", UINT64_MAX
    );
    value("nested scope", "int main() { int x = 42; { int x = 9; } return x; }", 42);
    value("integer comparison", "int main() { return -1 < 0; }", 1);
    value("equal signed values", "int main() { return -1 == -1; }", 1);
    value("entry not first", "int helper() { return 42; } int main() { return helper(); }", 42);
    value("negative value remains sign extended", "int main() { return -1; }", UINT64_MAX);
    rejected(
        "bitwise complement unsupported in experimental VM64", "int main() { return ~1; }", Stage::Unsupported
    );
    rejected(
        "unsigned 64 literal unsupported in experimental VM64",
        "int main() { return 0xffffffffffffffffULL; }",
        Stage::Unsupported
    );
    value("comma expression sequencing", "int main() { int x = 0; return (x = 40, x + 2); }", 42);
    rejected("flexible array unsupported in experimental VM64",
        "struct S { int n; int a[]; }; int main() { return sizeof(struct S); }", Stage::Unsupported);
    rejected("goto unsupported in experimental VM64", "int main() { goto done; done: return 42; }", Stage::Unsupported);
    rejected("sizeof compound literal unsupported in experimental VM64", "int main() { return sizeof (int){42}; }", Stage::Unsupported);
    rejected("compound literal unsupported in experimental VM64", "int main() { return (int){42}; }", Stage::Unsupported);
    rejected("switch unsupported in experimental VM64", "int main() { switch (1) { case 1: return 42; } return 0; }", Stage::Unsupported);
    rejected("alignof unsupported in experimental VM64", "int main() { return alignof(int); }", Stage::Unsupported);
    rejected("unknown token", "int main() { return @1; }", Stage::Lexer);
    rejected("parser error", "int main() { return 1 + ; }", Stage::Parser);
    rejected("semantic error", "int main() { return missing; }", Stage::Semantic);
    rejected("missing main", "int helper() { return 1; }", Stage::Unsupported);
    std::fill(memory.begin(), memory.end(), uint8_t{ 0xcd });
    value("literal global", "int x = 42; int main() { return x; }", 42);
    std::fill(memory.begin(), memory.end(), uint8_t{ 0xcd });
    value("zero initialized global", "int x; int main() { return x; }", 0);
    value("merged global declarations", "extern int x; int x; int x=42; int main() { return x; }", 42);
    value("extern function definition", "extern int main(void) { return 42; }", 42);
    value(
        "local assignment shadows global",
        "int x = 10; int f() { int x = 1; x = 2; return x; } int main() { return f() * 10 + x; }",
        30
    );
    value(
        "local assignment expression shadows global",
        "int x = 10; int f() { int x = 1; return (x = 2); } int main() { return f() * 10 + x; }",
        30
    );
    value("modify global", "int x = 1; int main() { x = 42; return x; }", 42);
    value("narrow global", "char x = 255; int main() { return x; }", UINT64_MAX);
    // Current OSVM v2 stores globals outside guest linear memory, so it
    // cannot yet implement this address; verify only the VM64 result.
    target_value(
        "global address passed to function",
        "int x = 42; int f(int* p) { return *p; } int main() { return f(&x); }",
        42
    );
    target_value(
        "write through global address", "int x = 1; int main() { int* p = &x; *p = 42; return x; }", 42
    );
    target_value(
        "global pointer stores global address",
        "int x = 1; int* p; int main() { p = &x; *p = 42; return x; }",
        42
    );
    value("global pointer", "int* p = nullptr; int main() { return p == nullptr; }", 1);
    value("global float", "float x = 42.5f; int main() { return x; }", 42);
    value("negative global int literal", "int x = -42; int main() { return x; }", static_cast<Value>(-42));
    value("negative narrow global literal", "char x = -129; int main() { return x; }", 127);
    rejected(
        "minimum int spelled as out-of-range positive literal",
        "int x = -2147483648; int main() { return x; }",
        Stage::Unsupported
    );
    value(
        "negative global float literal", "float x = -42.5f; int main() { return x; }", static_cast<Value>(-42)
    );
    value("negative zero global literal", "float z = -0.0f; int main() { return 1.0f / z < 0.0f; }", 1);
    rejected(
        "global nested negation not implemented",
        "int x = -(-42); int main() { return x; }",
        Stage::Unsupported
    );
    rejected(
        "global arrays are not implemented in experimental VM64",
        "int a[4]; int main() { return a[0]; }",
        Stage::Unsupported
    );
    rejected("nonliteral global initializer", "int x = 1 + 2; int main() { return x; }", Stage::Unsupported);
    rejected(
        "address global initializer not implemented",
        "int x = 1; int* p = &x; int main() { return *p; }",
        Stage::Unsupported
    );
    value(
        "float addition and return conversion",
        "int main() { float x = 1.5f; float y = 2.25f; return x + y; }",
        3
    );
    value("float and integer arithmetic", "int main() { float x = 1.5f; int y = 3; return x * y; }", 4);
    value("float comparison", "int main() { float x = 1.5f; if (x < 2) return 42; return 0; }", 42);
    value("float assignment conversion", "int main() { float x = 1.0f; int y = 3; x = y; return x; }", 3);
    value("float to short parameter", "int f(short x) { return x; } int main() { return f(42.9f); }", 42);
    value("int to float parameter", "int f(float x) { return x * 2.0f; } int main() { return f(21); }", 42);
    value("float increment", "int main() { float x = 1.5f; x++; return x; }", 2);
    value("float zero condition", "int main() { float x = 0.0f; if (x) return 1; return 42; }", 42);
    value(
        "negative float zero is false",
        "int main() { float z = 0.0f; float x = z / (z - 1.0f); if (x) return 0; return !x; }",
        1
    );
    value(
        "mixed float comparison", "int main() { float x = 3.5f; return (x > 3) + (x <= 4) + (x >= 3.5f); }", 3
    );
    target_value(
        "NaN less-than is false", "int main() { float z = 0.0f; float x = z / z; return x < 1.0f; }", 0
    );
    target_value(
        "NaN greater-or-equal is false",
        "int main() { float z = 0.0f; float x = z / z; return x >= 1.0f; }",
        0
    );
    target_value(
        "NaN inequality is true", "int main() { float z = 0.0f; float x = z / z; return x != x; }", 1
    );
    rejected("infinite float to int rejected", "int main() { float z = 0.0f; return 1.0f / z; }", Stage::VM);
    value("float logical not", "int main() { float x = 0.0f; return !x; }", 1);
    value("float unary minus", "int main() { float x = -1.5f; return x; }", UINT64_MAX);
    value("float double negation", "int main() { float x = 42.5f; return -(-x); }", 42);
    value(
        "float negation preserves negative zero", "int main() { float z = 0.0f; return 1.0f / -z < 0.0f; }", 1
    );
    value(
        "float negation reverses negative zero",
        "int main() { float z = 0.0f; return 1.0f / -(-z) > 0.0f; }",
        1
    );
    target_value(
        "negated NaN remains unordered",
        "int main() { float z = 0.0f; float x = -(z / z); return x != x; }",
        1
    );
    value("assignment expression", "int main() { int x = 1; return (x = 42); }", 42);
    value("store through pointer", "int main() { int x = 1; int* p = &x; *p = 42; return x; }", 42);
    value("if else", "int main() { int x = 1; if (x < 2) x = 42; else x = 3; return x; }", 42);
    value("while loop", "int main() { int x = 0; while (x < 42) { x = x + 1; } return x; }", 42);
    value(
        "break and continue",
        "int main() { int x = 0; int sum = 0; while (x < 20) { x = x + 1; if (x < 4) continue; if (x > 7) "
        "break; sum = sum + x; } return sum; }",
        22
    );
    value(
        "nested loops",
        "int main() { int a = 0; int count = 0; while (a < 3) { int b = 0; while (b < 4) { b = b + 1; if (b "
        "== 3) break; count = count + 1; } a = a + 1; } return count; }",
        6
    );
    value("short circuit and", "int main() { int x = 0; if (0 && (x = 7)) x = 10; return x; }", 0);
    value("short circuit or", "int main() { int x = 0; if (1 || (x = 7)) x = x + 1; return x; }", 1);
    value("boolean normalization", "int main() { return (7 && 9) + (0 || 8) + !0; }", 3);
    value(
        "integer relational operators", "int main() { return (2 > 1) + (2 >= 2) + (2 <= 2) + (1 != 2); }", 4
    );
    value(
        "for initializer shadows outer local",
        "int main() { int x = 42; for (int x = 0; x < 3; x++) { } return x; }",
        42
    );
    rejected(
        "for initializer not visible afterward",
        "int main() { for (int x = 0; x < 1; x++) { } return x; }",
        Stage::Semantic
    );
    value(
        "for loop",
        "int main() { int total = 0; for (int x = 0; x < 5; x++) { total = total + x; } return total; }",
        10
    );
    value(
        "for continue executes update",
        "int main() { int n = 0; for (int x = 0; x < 5; x++) { if (x < 3) continue; n = n + 1; } return n; }",
        2
    );
    value(
        "do while continue evaluates condition",
        "int main() { int x = 0; do { x++; continue; } while (x < 5); return x; }",
        5
    );
    value("postfix returns old value", "int main() { int x = 41; int y = x++; return x + y; }", 83);
    value("prefix returns new value", "int main() { int x = 41; int y = ++x; return x + y; }", 84);
    value("prefix and postfix decrement", "int main() { int x = 43; --x; return x--; }", 42);
    value("compound assignment evaluates index once",
          "int main() { int a[2]; a[0] = 40; int i = 0; a[i++] += 2; return a[0] + i - 1; }", 42);
    rejected("pointer compound assignment remains outside experimental subset",
             "int main() { int a[2]; int* p = a; p += 1; return 0; }", Stage::Unsupported);
    value("update through pointer", "int main() { int x = 1; int* p = &x; --*p; return x; }", 0);
    value(
        "pointer arithmetic round trip", "int main() { int x = 42; int* p = &x; return *((p + 1) - 1); }", 42
    );
    value(
        "array read and write", "int main() { int a[3]; a[0] = 10; a[1] = 20; a[2] = 42; return a[2]; }", 42
    );
    value(
        "array decays in call",
        "int get(int* p) { return p[1]; } int main() { int a[2]; a[0] = 3; a[1] = 42; return get(a); }",
        42
    );
    value(
        "index address and pointer equality",
        "int main() { int a[2]; int* p = &a[1]; a[1] = 42; if (p == a + 1) return *p; return 0; }",
        42
    );
    value(
        "negative pointer index",
        "int main() { int a[2]; a[0] = 42; a[1] = 1; int* p = &a[1]; return p[-1]; }",
        42
    );
    value("integer plus pointer", "int main() { int a[2]; a[1] = 42; int* p = 1 + a; return *p; }", 42);
    value(
        "array sum in loop",
        "int main() { int a[5]; int sum = 0; for (int i = 0; i < 5; i++) { a[i] = i + 1; sum = sum + a[i]; } "
        "return sum; }",
        15
    );
    target_value("char array basic", "int main() { char a[2]; a[0] = 1; return a[0]; }", 1);
    rejected("implicit return not implemented", "int main() { int x = 1; }", Stage::Unsupported);
    rejected("unsigned not implemented", "int main() { unsigned int x = 1; return x; }", Stage::Unsupported);
    rejected("VM division by zero", "int main() { return 1 / 0; }", Stage::VM);

    // Rejection must not leak a partial program to callers; a subsequent
    // successful lowering replaces it and clears the previous diagnostic.
    const auto analyzed_program = [](const std::string& source,
                                     bool analyze = true) -> std::unique_ptr<oscc::frontend::Program> {
        Lexer lexer(source, "<vm64-transaction-test>");
        std::vector<Token> tokens;
        for (;;) {
            Token token = lexer.get_next_token();
            if (token.type == TokenType::ERROR_TOKEN) {
                return nullptr;
            }
            const bool end = token.type == TokenType::END_OF_FILE;
            tokens.push_back(std::move(token));
            if (end) {
                break;
            }
        }
        Parser parser(std::move(tokens));
        auto ast = parser.parse_program();
        if (!ast || parser.has_errors()) {
            return nullptr;
        }
        oscc::semantic::SemanticAnalyzer analyzer;
        if (analyze && !analyzer.analyze(*ast, "<vm64-transaction-test>")) {
            return nullptr;
        }
        return ast;
    };
    auto unsupported_ast = analyzed_program("int main() { unsigned int x = 1; return x; }");
    auto supported_ast = analyzed_program("int main() { return 42; }");
    oscc::experiment::Vm64Subset transaction;
    transaction.program.required_heap_end = 77;
    transaction.program.constants = { 123 };
    transaction.program.entry_function = 17;
    std::string transaction_error;
    const bool failed_untouched =
        unsupported_ast &&
        !oscc::experiment::lower_vm64_subset(*unsupported_ast, transaction, transaction_error) &&
        !transaction_error.empty() && transaction.program.required_heap_end == 77 &&
        transaction.program.constants == std::vector<Value>{ 123 } &&
        transaction.program.entry_function == 17;
    const bool success_replaces =
        supported_ast &&
        oscc::experiment::lower_vm64_subset(*supported_ast, transaction, transaction_error) &&
        transaction_error.empty() && transaction.program.required_heap_end == 8 &&
        transaction.program.constants.empty() && transaction.program.entry_function == 0 &&
        transaction.program.functions.size() == 1;
    if (failed_untouched && success_replaces) {
        ++passed;
    }
    else {
        std::cerr << "FAIL transactional VM64 lowering\n";
        ++failed;
    }

    // Resolve layouts from actual parsed/analyzed frontend declarations, not
    // by feeding host sizeof values to the experimental target model.
    const auto aggregate_ast = analyzed_program(
        "struct Pair { char c; int i; short s; }; "
        "union Choice { char c; int i; }; "
        "struct Box { char tag; union Choice choice; int* p; }; "
        "struct Node { struct Node* next; int value; }; "
        "struct Two { struct Pair first; struct Pair second; }; "
        "int main() { return 0; }"
    );
    oscc::target::AggregateLayout aggregate;
    std::string aggregate_error;
    const auto check_aggregate = [&](const char* name,
                                     TypeKind kind,
                                     uint64_t size,
                                     uint64_t alignment,
                                     const std::vector<uint64_t>& offsets) {
        const bool ok = aggregate_ast &&
                        oscc::experiment::resolve_aggregate_layout(
                            *aggregate_ast, kind, name, aggregate, aggregate_error
                        ) &&
                        aggregate_error.empty() && aggregate.size == size &&
                        aggregate.alignment == alignment && aggregate.offsets == offsets;
        if (ok) {
            ++passed;
        }
        else {
            std::cerr << "FAIL AST aggregate layout " << name << ": " << aggregate_error << '\n';
            ++failed;
        }
    };
    check_aggregate("Pair", TypeKind::STRUCT, 12, 4, { 0, 4, 8 });
    check_aggregate("Choice", TypeKind::UNION, 4, 4, { 0, 0 });
    check_aggregate("Box", TypeKind::STRUCT, 16, 8, { 0, 4, 8 });
    check_aggregate("Node", TypeKind::STRUCT, 16, 8, { 0, 8 });
    check_aggregate("Two", TypeKind::STRUCT, 24, 4, { 0, 12 });

#if defined(_MSC_VER) && defined(_M_X64)
    check_aggregate(
        "Pair",
        TypeKind::STRUCT,
        sizeof(NativePair),
        alignof(NativePair),
        { offsetof(NativePair, c), offsetof(NativePair, i), offsetof(NativePair, s) }
    );
    check_aggregate(
        "Choice",
        TypeKind::UNION,
        sizeof(NativeChoice),
        alignof(NativeChoice),
        { offsetof(NativeChoice, c), offsetof(NativeChoice, i) }
    );
    check_aggregate(
        "Box",
        TypeKind::STRUCT,
        sizeof(NativeBox),
        alignof(NativeBox),
        { offsetof(NativeBox, tag), offsetof(NativeBox, choice), offsetof(NativeBox, p) }
    );
    check_aggregate(
        "Node",
        TypeKind::STRUCT,
        sizeof(NativeNode),
        alignof(NativeNode),
        { offsetof(NativeNode, next), offsetof(NativeNode, value) }
    );
    check_aggregate(
        "Two",
        TypeKind::STRUCT,
        sizeof(NativeTwo),
        alignof(NativeTwo),
        { offsetof(NativeTwo, first), offsetof(NativeTwo, second) }
    );
    std::cout << "MSVC x64 AST aggregate layout oracle executed\n";
#else
    std::cout << "SKIP MSVC x64 AST aggregate layout oracle (requires MSVC x64)\n";
#endif

    const auto incomplete_pointer_ast = analyzed_program(
        "struct PointerOnly { struct Missing* p; int value; }; int main() { return 0; }", false
    );
    oscc::target::AggregateLayout incomplete_pointer_layout;
    std::string incomplete_pointer_error;
    const bool incomplete_pointer_ok = incomplete_pointer_ast &&
                                       oscc::experiment::resolve_aggregate_layout(
                                           *incomplete_pointer_ast,
                                           TypeKind::STRUCT,
                                           "PointerOnly",
                                           incomplete_pointer_layout,
                                           incomplete_pointer_error
                                       ) &&
                                       incomplete_pointer_layout.size == 16 &&
                                       incomplete_pointer_layout.alignment == 8 &&
                                       incomplete_pointer_layout.offsets == std::vector<uint64_t>{ 0, 8 };
    if (incomplete_pointer_ok) {
        ++passed;
    }
    else {
        std::cerr << "FAIL pointer member does not expand incomplete type\n";
        ++failed;
    }

    const auto cycle_ast =
        analyzed_program("struct Cycle { struct Cycle next; }; int main() { return 0; }", false);
    const auto mutual_cycle_ast =
        analyzed_program("struct A { union B b; }; union B { struct A a; }; int main() { return 0; }", false);
    const auto missing_ast =
        analyzed_program("struct Holder { struct Missing value; }; int main() { return 0; }", false);
    const auto duplicate_ast =
        analyzed_program("struct Dup { int a; }; struct Dup { int b; }; int main() { return 0; }", false);
    const auto enum_ast = analyzed_program(
        "enum Flag { First = 1 }; struct EnumBox { enum Flag e; }; int main() { return 0; }", false
    );
    const auto empty_ast = analyzed_program("struct Empty { }; int main() { return 0; }", false);
    auto rejected_aggregate = [&](const char* label,
                                  const oscc::frontend::Program* ast,
                                  TypeKind kind,
                                  const char* name,
                                  const char* expected_diagnostic) {
        oscc::target::AggregateLayout preserved{ 77, 2, { 13 } };
        std::string diagnostic;
        const bool ok =
            ast && !oscc::experiment::resolve_aggregate_layout(*ast, kind, name, preserved, diagnostic) &&
            diagnostic.find(expected_diagnostic) != std::string::npos && preserved.size == 77 &&
            preserved.alignment == 2 && preserved.offsets == std::vector<uint64_t>{ 13 };
        if (ok) {
            ++passed;
        }
        else {
            std::cerr << "FAIL AST aggregate rejection " << label << '\n';
            ++failed;
        }
    };
    rejected_aggregate(
        "recursive by value", cycle_ast.get(), TypeKind::STRUCT, "Cycle", "recursive aggregate"
    );
    rejected_aggregate(
        "mutual struct union cycle", mutual_cycle_ast.get(), TypeKind::STRUCT, "A", "recursive aggregate"
    );
    rejected_aggregate("unknown member", missing_ast.get(), TypeKind::STRUCT, "Holder", "unknown aggregate");
    rejected_aggregate("duplicate type", duplicate_ast.get(), TypeKind::STRUCT, "Dup", "duplicate");
    rejected_aggregate(
        "enum base type not modeled", enum_ast.get(), TypeKind::STRUCT, "EnumBox", "unsupported enum"
    );
    rejected_aggregate(
        "empty aggregate", empty_ast.get(), TypeKind::STRUCT, "Empty", "invalid or overflowing"
    );
    rejected_aggregate("unknown root", aggregate_ast.get(), TypeKind::STRUCT, "Absent", "unknown aggregate");
    rejected_aggregate("non aggregate root", aggregate_ast.get(), TypeKind::INT, "Pair", "not an aggregate");

    oscc::frontend::Program deep_program;
    for (int i = 0; i < 129; ++i) {
        auto definition = std::make_unique<oscc::frontend::StructDef>();
        definition->name = "Deep" + std::to_string(i);
        Type field_type{ i == 128 ? TypeKind::INT : TypeKind::STRUCT, 0 };
        if (i != 128) {
            field_type.struct_name = "Deep" + std::to_string(i + 1);
        }
        definition->fields.push_back({ field_type, "value" });
        deep_program.structs.push_back(std::move(definition));
    }
    rejected_aggregate("nesting limit", &deep_program, TypeKind::STRUCT, "Deep0", "nesting limit");

    // The same subtree is reached first through a short path and then a long
    // one. A cache hit must still account for the subtree's remaining depth.
    const auto shared_tree = [](int chain_length, bool short_path_first) {
        oscc::frontend::Program program;
        const auto field = [](const std::string& name) {
            Type type{ TypeKind::STRUCT, 0 };
            type.struct_name = name;
            return type;
        };
        auto root = std::make_unique<StructDef>();
        root->name = "Root";
        if (short_path_first) {
            root->fields.push_back({ field("Shared"), "short_path" });
        }
        root->fields.push_back({ field("Link1"), "long_path" });
        if (!short_path_first) {
            root->fields.push_back({ field("Shared"), "short_path" });
        }
        program.structs.push_back(std::move(root));
        for (int i = 1; i <= chain_length; ++i) {
            auto link = std::make_unique<StructDef>();
            link->name = "Link" + std::to_string(i);
            link->fields.push_back(
                { field(i == chain_length ? "Shared" : "Link" + std::to_string(i + 1)), "next" }
            );
            program.structs.push_back(std::move(link));
        }
        auto shared = std::make_unique<StructDef>();
        shared->name = "Shared";
        shared->fields.push_back({ field("Leaf"), "value" });
        program.structs.push_back(std::move(shared));
        auto leaf = std::make_unique<StructDef>();
        leaf->name = "Leaf";
        leaf->fields.push_back({ Type{ TypeKind::INT, 0 }, "value" });
        program.structs.push_back(std::move(leaf));
        return program;
    };
    auto depth_at_limit = shared_tree(125, true);
    oscc::target::AggregateLayout depth_layout;
    std::string depth_error;
    const bool at_limit_ok = oscc::experiment::resolve_aggregate_layout(
                                 depth_at_limit, TypeKind::STRUCT, "Root", depth_layout, depth_error
                             ) &&
                             depth_layout.size == 8 && depth_layout.offsets == std::vector<uint64_t>{ 0, 4 };
    if (at_limit_ok) {
        ++passed;
    }
    else {
        std::cerr << "FAIL shared aggregate at nesting limit: " << depth_error << '\n';
        ++failed;
    }
    auto depth_over_cached = shared_tree(126, true);
    auto depth_over_uncached = shared_tree(126, false);
    rejected_aggregate(
        "cached shared subtree exceeds nesting limit",
        &depth_over_cached,
        TypeKind::STRUCT,
        "Root",
        "nesting limit"
    );
    rejected_aggregate(
        "uncached shared subtree exceeds nesting limit",
        &depth_over_uncached,
        TypeKind::STRUCT,
        "Root",
        "nesting limit"
    );

    std::string validation_error = "stale error";
    const bool validation_success =
        aggregate_ast && oscc::experiment::validate_aggregate_layouts(*aggregate_ast, validation_error) &&
        validation_error.empty();
    if (validation_success) {
        ++passed;
    }
    else {
        std::cerr << "FAIL validate all aggregate definitions: " << validation_error << '\n';
        ++failed;
    }
    const bool validation_failure =
        !oscc::experiment::validate_aggregate_layouts(depth_over_cached, validation_error) &&
        validation_error.find("nesting limit") != std::string::npos;
    if (validation_failure) {
        ++passed;
    }
    else {
        std::cerr << "FAIL validate all preserves depth checks: " << validation_error << '\n';
        ++failed;
    }
    auto cross_root = shared_tree(126, true);
    std::rotate(cross_root.structs.begin(), cross_root.structs.begin() + 1, cross_root.structs.end());
    const bool validation_cross_root =
        !oscc::experiment::validate_aggregate_layouts(cross_root, validation_error) &&
        validation_error.find("nesting limit") != std::string::npos;
    if (validation_cross_root) {
        ++passed;
    }
    else {
        std::cerr << "FAIL validate all checks cached layouts across roots: " << validation_error << '\n';
        ++failed;
    }
    const bool validation_duplicate =
        duplicate_ast && !oscc::experiment::validate_aggregate_layouts(*duplicate_ast, validation_error) &&
        validation_error.find("duplicate") != std::string::npos;
    if (validation_duplicate) {
        ++passed;
    }
    else {
        std::cerr << "FAIL validate all rejects duplicates: " << validation_error << '\n';
        ++failed;
    }
    oscc::frontend::Program null_definition;
    null_definition.structs.push_back(nullptr);
    const bool validation_null =
        !oscc::experiment::validate_aggregate_layouts(null_definition, validation_error) &&
        validation_error.find("invalid") != std::string::npos;
    if (validation_null) {
        ++passed;
    }
    else {
        std::cerr << "FAIL validate all rejects null definitions: " << validation_error << '\n';
        ++failed;
    }

    FixtureDirectory fixture;
    const auto header = fixture.path() / "answer.hp";
    const auto file = fixture.path() / "main.cp";
    bool files_ok = write(header, "#define ANSWER 42\n") &&
                    write(file, "#include \"answer.hp\"\nint main() { return ANSWER; }\n");
    Outcome file_result =
        files_ok ? run_file(file, memory) : Outcome{ Stage::Preprocess, 0, "fixture write failed" };
    if (file_result.stage == Stage::Success && file_result.value == 42) {
        ++passed;
    }
    else {
        std::cerr << "FAIL include and macro through VM64 pipeline: " << file_result.message << '\n';
        ++failed;
    }
    files_ok = write(header, "#unknown invalid\n");
    file_result = files_ok ? run_file(file, memory) : Outcome{ Stage::Success, 0, "fixture write failed" };
    if (file_result.stage == Stage::Preprocess) {
        ++passed;
    }
    else {
        std::cerr << "FAIL include preprocessing error\n";
        ++failed;
    }

    // Deterministic generated programs stay within signed int bounds. Each
    // executes through both pipelines; disagreement is a test failure.
    bool generated_ok = true;
    uint32_t random = 0x35a1d49b;
    for (int i = 0; i < 256 && generated_ok; ++i) {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        const int x = static_cast<int>(random % 1000);
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        const int y = static_cast<int>(random % 1000);
        const std::string source = "int f(int* p, int y) { return *p * 3 - y; } "
                                   "int main() { int x = " +
                                   std::to_string(x) + "; return f(&x, " + std::to_string(y) + "); }";
        const Outcome result = run(source, memory);
        const Value expected = static_cast<Value>(static_cast<int64_t>(x * 3 - y));
        generated_ok = result.stage == Stage::Success && result.value == expected;
    }
    if (generated_ok) {
        ++passed;
    }
    else {
        std::cerr << "FAIL 256 generated cross-backend programs\n";
        ++failed;
    }

    bool arrays_ok = true;
    for (int n = 1; n <= 8 && arrays_ok; ++n) {
        for (int factor = -3; factor <= 3 && arrays_ok; ++factor) {
            const std::string source = "int main() { int a[8]; int sum = 0; for (int i = 0; i < " +
                                       std::to_string(n) + "; i++) { a[i] = i * (" + std::to_string(factor) +
                                       "); sum = sum + a[i]; } return sum; }";
            const int expected = factor * n * (n - 1) / 2;
            const Outcome result = run(source, memory);
            arrays_ok = result.stage == Stage::Success &&
                        result.value == static_cast<Value>(static_cast<int64_t>(expected));
        }
    }
    if (arrays_ok) {
        ++passed;
    }
    else {
        std::cerr << "FAIL 56 generated array and loop programs\n";
        ++failed;
    }

    // A second oracle independent of OSVM v2: compare native C++ behavior
    // with equivalent programs through the VM64 pipeline. Out-of-range
    // narrowing is implementation-defined; the subsequent arithmetic stays
    // in range. MSVC x64 is the target oracle; compatible hosts provide
    // additional comparisons, not evidence of Windows behavior.
    if (sizeof(char) == 1 && std::numeric_limits<unsigned char>::digits == 8 &&
        std::numeric_limits<char>::is_signed && sizeof(short) == 2 && sizeof(int) == 4 &&
        sizeof(float) == 4 && std::numeric_limits<float>::is_iec559) {
        bool native_oracle_ok = true;
        const std::array<int, 10> oracle_inputs = { -32769, -32768, -129, -128, -1, 0, 127, 128, 255, 32768 };
        for (int input : oracle_inputs) {
            const auto char_value = static_cast<char>(input);
            const auto short_value = static_cast<short>(input);
            const int expected = static_cast<int>(char_value) * 3 + static_cast<int>(short_value);
            const std::string source = "int f(char a, short b) { return a * 3 + b; } "
                                       "int main() { return f(" +
                                       std::to_string(input) + ", " + std::to_string(input) + "); }";
            const Outcome result = run(source, memory, false);
            if (result.stage != Stage::Success ||
                result.value != static_cast<Value>(static_cast<int64_t>(expected))) {
                std::cerr << "FAIL native narrowing oracle input=" << input << " native=" << expected
                          << " stage=" << static_cast<int>(result.stage) << " vm=" << result.value << '\n';
                native_oracle_ok = false;
            }
        }
        for (int input = -25; input <= 25; ++input) {
            const float native = static_cast<float>(input) * 1.5f + 0.25f;
            const int expected = static_cast<int>(native);
            const std::string source = "int f(int x) { float y = x * 1.5f + 0.25f; return y; } "
                                       "int main() { return f(" +
                                       std::to_string(input) + "); }";
            const Outcome result = run(source, memory, false);
            if (result.stage != Stage::Success ||
                result.value != static_cast<Value>(static_cast<int64_t>(expected))) {
                std::cerr << "FAIL native float oracle input=" << input << " native=" << expected
                          << " stage=" << static_cast<int>(result.stage) << " vm=" << result.value << '\n';
                native_oracle_ok = false;
            }
        }
        if (native_oracle_ok) {
            ++passed;
        }
        else {
            ++failed;
        }
#if defined(_MSC_VER) && defined(_M_X64)
        std::cout << "MSVC x64 native scalar oracle: 61 cases\n";
#else
        std::cout << "Host native scalar oracle: 61 cases (not MSVC x64)\n";
#endif
    }
    else {
        std::cout << "SKIP: native scalar oracle requires signed 8-bit char, 16-bit short, 32-bit int and "
                     "IEEE float\n";
    }

    // The very same compiled C+ pointer program runs with its stack above 4 GiB.
    constexpr uint64_t high = 0x100000000ULL;
    const size_t length = static_cast<size_t>(high + 65536);
    uint8_t* region = nullptr;
#if defined(_WIN32)
    region = static_cast<uint8_t*>(VirtualAlloc(nullptr, length, MEM_RESERVE, PAGE_NOACCESS));
    if (region && (!VirtualAlloc(region, 65536, MEM_COMMIT, PAGE_READWRITE) ||
                   !VirtualAlloc(region + high, 65536, MEM_COMMIT, PAGE_READWRITE))) {
        VirtualFree(region, 0, MEM_RELEASE);
        region = nullptr;
    }
#elif defined(__linux__)
    void* mapping = mmap(nullptr, length, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapping != MAP_FAILED) {
        region = static_cast<uint8_t*>(mapping);
        if (mprotect(region, 65536, PROT_READ | PROT_WRITE) != 0 ||
            mprotect(region + high, 65536, PROT_READ | PROT_WRITE) != 0) {
            munmap(region, length);
            region = nullptr;
        }
    }
#endif
    if (region) {
        const Outcome result = run(pointer_call, { region, length });
        if (result.stage == Stage::Success && result.value == 42) {
            ++passed;
        }
        else {
            std::cerr << "FAIL compiled pointer above 4 GiB: stage=" << static_cast<int>(result.stage)
                      << " detail=" << result.message << '\n';
            ++failed;
        }
        const Outcome array_result =
            run("int get(int* p) { return p[-1]; } int main() { int a[2]; a[0] = 42; a[1] = 1; return "
                "get(&a[1]); }",
                { region, length });
        if (array_result.stage == Stage::Success && array_result.value == 42) {
            ++passed;
        }
        else {
            std::cerr << "FAIL compiled array above 4 GiB: stage=" << static_cast<int>(array_result.stage)
                      << " detail=" << array_result.message << '\n';
            ++failed;
        }
        // A low-address global pointer must retain all 64 bits of a local
        // address in the high frame, including when passed to another function.
        const Outcome global_pointer_result =
            run("int* saved; int get(int* p) { return *p; } int main() { int x = 42; saved = &x; return "
                "get(saved); }",
                { region, length },
                false);
        if (global_pointer_result.stage == Stage::Success && global_pointer_result.value == 42) {
            ++passed;
        }
        else {
            std::cerr << "FAIL global pointer to local above 4 GiB: stage="
                      << static_cast<int>(global_pointer_result.stage)
                      << " detail=" << global_pointer_result.message << '\n';
            ++failed;
        }
        const Outcome narrow_pointer_result =
            run("char* saved; int get(char* p) { return p[1]; } "
                "int main() { char a[2]; a[0] = 1; a[1] = 42; saved = a; return get(saved); }",
                { region, length },
                false);
        if (narrow_pointer_result.stage == Stage::Success && narrow_pointer_result.value == 42) {
            ++passed;
        }
        else {
            std::cerr << "FAIL char pointer above 4 GiB: stage="
                      << static_cast<int>(narrow_pointer_result.stage)
                      << " detail=" << narrow_pointer_result.message << '\n';
            ++failed;
        }
        const Outcome short_pointer_result =
            run("int main() { short a[2]; a[0] = 1; a[1] = 42; short* p = a; return *(p + 1); }",
                { region, length },
                false);
        if (short_pointer_result.stage == Stage::Success && short_pointer_result.value == 42) {
            ++passed;
        }
        else {
            std::cerr << "FAIL short pointer above 4 GiB: stage="
                      << static_cast<int>(short_pointer_result.stage)
                      << " detail=" << short_pointer_result.message << '\n';
            ++failed;
        }
#if defined(_WIN32)
        VirtualFree(region, 0, MEM_RELEASE);
#elif defined(__linux__)
        munmap(region, length);
#endif
    }
    else {
        std::cout << "SKIP: could not reserve sparse address space above 4 GiB\n";
    }

    std::cout << passed << " passed, " << failed << " failed\n";
    return failed ? 1 : 0;
}
