#include <oscc/frontend/preprocessor.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static bool write_file(const fs::path& path, const std::string& contents) {
    std::ofstream out(path, std::ios::binary);
    out << contents;
    return out.good();
}

int main(int argc, char* argv[]) {
    if (argc != 2) {
        return 1;
    }

    const fs::path input = fs::path(argv[1]) / "preprocessor_contract_fixture.cp";
    const fs::path header = fs::path(argv[1]) / "preprocessor_contract_fixture.hp";
    struct Cleanup {
        fs::path input;
        fs::path header;
        ~Cleanup() {
            std::error_code ignored;
            fs::remove(input, ignored);
            fs::remove(header, ignored);
        }
    } cleanup{ input, header };

    if (!write_file(input, "int main() { return @1; }\n")) {
        return 1;
    }
    oscc::frontend::Preprocessor preprocessor("");
    if (preprocessor.process(input.string()) || !preprocessor.has_errors()) {
        std::cerr << "invalid token must fail process()\n";
        return 1;
    }

    if (!write_file(input, "int main() { return 0; }\n")) {
        return 1;
    }
    if (!preprocessor.process(input.string()) || preprocessor.has_errors()) {
        std::cerr << "valid input must succeed after a failed run\n";
        return 1;
    }

    if (!write_file(header, "#unknown x\n") ||
        !write_file(input, "#include \"preprocessor_contract_fixture.hp\"\n")) {
        return 1;
    }
    if (preprocessor.process(input.string()) || !preprocessor.has_errors()) {
        std::cerr << "error in an include must fail process()\n";
        return 1;
    }

    if (!write_file(header, "#define VALUE 1\n") || !write_file(
                                                        input,
                                                        "#include \"preprocessor_contract_fixture.hp\"\n"
                                                        "int main() { return VALUE; }\n"
                                                    )) {
        return 1;
    }
    if (!preprocessor.process(input.string()) || preprocessor.has_errors()) {
        std::cerr << "valid include must succeed after an include error\n";
        return 1;
    }

    auto expect_tokens = [&](const std::string& source, const std::vector<std::string>& expected) {
        if (!write_file(input, source) || !preprocessor.process(input.string())) {
            for (const auto& error : preprocessor.get_errors()) {
                std::cerr << error.line << ": " << error.message << "\n";
            }
            return false;
        }
        std::vector<std::string> actual;
        for (const auto& token : preprocessor.get_tokens()) {
            if (token.type != oscc::frontend::TokenType::END_OF_FILE &&
                token.type != oscc::frontend::TokenType::FILE_END) {
                actual.push_back(token.value);
            }
        }
        if (actual != expected) {
            std::cerr << "unexpected preprocessor output:\n";
            for (const auto& value : actual) {
                std::cerr << "[" << value << "] ";
            }
            std::cerr << "\n";
            return false;
        }
        return true;
    };
    auto expect_error = [&](const std::string& source, const std::string& message) {
        if (!write_file(input, source) || preprocessor.process(input.string())) {
            std::cerr << "expected preprocessor error: " << message << "\n";
            return false;
        }
        for (const auto& error : preprocessor.get_errors()) {
            if (error.message.find(message) != std::string::npos) {
                return true;
            }
        }
        std::cerr << "missing diagnostic: " << message << "\n";
        return false;
    };

    // Concatenate host strings so the C++ compiler cannot replace trigraphs.
    if (!expect_tokens(
            "?" "?=define VALUE 40?" "?/\n+2\n"
            "?" "?=if VALUE == 42\n"
            "?" "?< int a?" "?(2?" "?) = ?" "?< 1, 2 ?" "?>; "
            "int x = 3 ?" "?' 2 ?" "?! 1; int y = ?" "?-0; ?" "?>\n"
            "\"a?" "?/nb\"\n"
            "?" "?=endif\n",
            { "{", "int", "a", "[", "2", "]", "=", "{", "1", ",", "2", "}", ";",
              "int", "x", "=", "3", "^", "2", "|", "1", ";", "int", "y", "=", "~", "0", ";", "}",
              "\"a\\nb\"" })) return 1;
    if (!expect_tokens(
            "// comment ?" "?/\nignored\n"
            "#define STR(x) #x\nSTR(?" "?<) \"???" "?=\"\n",
            { "\"{\"", "\"??#\"" })) return 1;
    if (!write_file(input, "int a?" "?(2?" "?); @\n") || preprocessor.process(input.string()) ||
        preprocessor.get_errors().empty() || preprocessor.get_errors().front().line != 1 ||
        preprocessor.get_errors().front().column != 15) {
        std::cerr << "trigraphs must preserve physical columns in diagnostics\n";
        return 1;
    }
    if (!write_file(input, "int a?" "?(2?" "?); ?" "?/\n @\n") || preprocessor.process(input.string()) ||
        preprocessor.get_errors().empty() || preprocessor.get_errors().front().line != 2 ||
        preprocessor.get_errors().front().column != 2) {
        std::cerr << "trigraph splices must preserve physical line and column\n";
        return 1;
    }

    if (!expect_tokens(
            R"(
#define STRING(x) #x
#define EXPAND_STRING(x) STRING(x)
#define X 42
#define JOIN(a,b) a ## b
#define EXPAND_JOIN(a,b) JOIN(a,b)
#define V(x, ...) x __VA_OPT__(,) __VA_ARGS__
#define EMPTY
STRING(X) EXPAND_STRING(X) STRING(a  + b) JOIN(x, X) EXPAND_JOIN(x, X)
V(1) V(1, 2, 3) V(1, EMPTY)
)",
            { "\"X\"", "\"42\"", "\"a + b\"", "xX", "x42", "1", "1", ",", "2", ",", "3", "1" }
        )) {
        return 1;
    }

    if (!expect_tokens(
            R"(
#define F(x) x
#define ALIAS F
#define A B
#define B A
ALIAS(17) F(F(9)) A
#define S(x) #x
#define ONE(x) x
S(ONE(1, 2))
)",
            { "17", "9", "A", "\"ONE(1, 2)\"" }
        )) {
        return 1;
    }

    if (!expect_tokens(
            "#define HERE __LINE__\nHERE\n#define TWO(a,b) a + \\\n b\nTWO(\\\n__LINE__, 2)\n",
            { "2", "6", "+", "2" }
        )) {
        return 1;
    }
    if (!expect_tokens(
            R"(
#define IGNORE(x) 1
#if IGNORE(__has_include(invalid header)) && IGNORE(defined(foo bad))
ignored_arguments
#endif
#if defined(__FILE__) && defined(__LINE__) && defined(__has_include)
#define IDENT(x) x
#if IDENT(defined(IDENT)) && 0xffffffffffffffffULL > 0 && (1 || 1 / 0) && '\xff' < 0
unsigned_and_defined
#endif
#if 0 || (3 * 4 + 1 == 13 && (0xffffffff > 0))
OK
#endif
#endif
#if 0
#unknown ignored
#elifdef OTHER
bad
#elifndef OTHER
good
#endif
)",
            { "ignored_arguments", "unsigned_and_defined", "OK", "good" }
        )) {
        return 1;
    }

    // ISO macro-rescan example: function-like expansion may combine with
    // following source tokens, whose hide set differs from the macro name.
    if (!expect_tokens(
            R"(
#define x() 4
#define f(a) a*g
#define g(a) f(a)
f(2)(9) g(2)(9) f(x)()
)",
            { "2", "*", "9", "*", "g", "2", "*", "g", "(", "9", ")", "x", "*", "*", "g" }
        )) {
        return 1;
    }

    if (!expect_tokens(
            R"(
#define hash_hash # ## #
#define mkstr(a) #a
#define between(a) mkstr(a)
#define M(a,b) between(a hash_hash b)
M(1,2)
)",
            { "\"1 ## 2\"" }
        )) {
        return 1;
    }

    if (!expect_tokens(
            R"(
#define N 2
#define V(...) #__VA_OPT__(N __VA_ARGS__)
#define W(...) #__VA_OPT__(x ## __VA_ARGS__)
V() V(N + 4) W() W(y)
)",
            { "\"\"", "\"N 2 + 4\"", "\"\"", "\"xy\"" }
        )) {
        return 1;
    }

    if (!write_file(
            header,
            "#ifndef CONTRACT_GUARD\n#define CONTRACT_GUARD\n"
            "#include \"preprocessor_contract_fixture.hp\"\nheader_token\n#endif\n"
        ) ||
        !expect_tokens(
            R"(
#define HEADER "preprocessor_contract_fixture.hp"
#if __has_include(HEADER) && !__has_include("missing-fixture.hp")
#include HEADER
#include HEADER
#endif
)",
            { "header_token" }
        )) {
        return 1;
    }

    if (!write_file(input, "__FILE__ __LINE__\n") || !preprocessor.process(input.string())) {
        return 1;
    }
    const auto& location = preprocessor.get_tokens();
    if (location.size() < 2 || location[0].type != oscc::frontend::TokenType::STRING_LITERAL ||
        location[0].value.find("preprocessor_contract_fixture.cp") == std::string::npos ||
        location[1].value != "1") {
        return 1;
    }

    if (!expect_error("#if 1\n", "unterminated conditional") || !expect_error("#endif\n", "without #if") ||
        !expect_error("#if 1 / 0\n#endif\n", "invalid division") ||
        !expect_error("#define F(x) x\nF(1,2)\n", "wrong number") ||
        !expect_error("#define P(a,b) a ## b\nP(+,*)\n", "token paste") ||
        !expect_error("#define N __VA_ARGS__\n", "requires a variadic") ||
        !expect_error("#define N(...) __VA_OPT__ x\n", "expected '(' after __VA_OPT__") ||
        !expect_error("#if 1\n#else\n#elifdef X\n#endif\n", "after #else") ||
        !expect_error("#define A 1\n#define A 2\n", "macro redefinition") ||
        !expect_error(
            "#if " + std::string(1000, '(') + "1" + std::string(1000, ')') + "\n#endif\n", "nesting limit"
        ) ||
        !expect_error("#if 9223372036854775807 + 1\n#endif\n", "signed overflow")) {
        return 1;
    }

    return 0;
}
