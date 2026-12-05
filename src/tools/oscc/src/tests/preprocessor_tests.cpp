#include "test_helpers.h"
#include <cstdlib>

using namespace test;

int run_preprocessor_tests() {
    std::cout << "\n=== Preprocessor Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    write_test_file("ucn-preprocessor.cp", R"(
        #define VALUE '\u0024'
        #define TEXT "\u041f\u0440"
        #if VALUE != 36
        #error invalid universal character in preprocessor expression
        #endif
        int main(void) { __syscall(1, TEXT); return 42; }
    )");
    check("preprocessor handles universal characters in macros and expressions", [&] {
        return compile_file_and_run("ucn-preprocessor.cp") == 42 && get_output() == "\xd0\x9f\xd1\x80";
    }());

    // ---- Preprocessor ----
    std::cout << "\n-- Preprocessor --\n";

    write_test_file(
        "comment.cp",
        "/* comment\n#unknown ignored\n*/\n"
        "/* prefix */ #define ANSWER 40 /* comment */\n"
        "int main() { return ANSWER/**/+2; }\n"
    );
    check("comments before directives and between tokens", compile_file_and_run("comment.cp") == 42);

    // local include
    write_test_file("math.hp", R"(
        int add(int a, int b) {
            return a + b;
        }
    )");

    write_test_file("main.cp", R"(
        #include "math.hp"

        int main() {
            return add(2, 3);
        }
    )");

    check("local include", compile_file_and_run("main.cp") == 5);

    // pragma once duplicate include
    write_test_file("once.hp", R"(
        #pragma once

        int mul(int a, int b) {
            return a * b;
        }
    )");

    write_test_file("main.cp", R"(
        #include "once.hp"
        #include "once.hp"

        int main() {
            return mul(3, 4);
        }
    )");

    check("pragma once duplicate include", compile_file_and_run("main.cp") == 12);

    // define basic
    write_test_file("main.cp", R"(
        #define X 42

        int main() {
            return X;
        }
    )");

    check("define basic", compile_file_and_run("main.cp") == 42);

    // define chained
    write_test_file("main.cp", R"(
        #define A 10
        #define B A

        int main() {
            return B;
        }
    )");

    check("define chained", compile_file_and_run("main.cp") == 10);

    // define in header
    write_test_file("config.hp", R"(
        #pragma once
        #define VALUE 123
    )");

    write_test_file("main.cp", R"(
        #include "config.hp"

        int main() {
            return VALUE;
        }
    )");

    check("define in header", compile_file_and_run("main.cp") == 123);

    // define in expression
    write_test_file("main.cp", R"(
        #define N 4

        int main() {
            return N + 3;
        }
    )");

    check("define in expression", compile_file_and_run("main.cp") == 7);

    // parse error reports included file
    write_test_file("bad.hp", "int x =\n");

    write_test_file("main.cp", R"(
        #include "bad.hp"

        int main() {
            return 0;
        }
    )");

    check("parse error in included file", parse_fails_in_file("main.cp", "bad.hp"));

    // cyclic include
    write_test_file("a.hp", "#include \"b.hp\"\n");
    write_test_file("b.hp", "#include \"a.hp\"\n");

    write_test_file("main.cp", R"(
        #include "a.hp"

        int main() {
            return 0;
        }
    )");

    check("cyclic include detected", preprocess_fails("main.cp", "cyclic"));

    // cannot compile header directly
    write_test_file("direct.hp", "int x = 1;\n");

    check("cannot compile header directly", preprocess_fails("direct.hp", "cannot compile header"));

    // system include
    write_test_file("sysroot/std/test.hp", R"(
        #pragma once

        int add2(int x) {
            return x + 2;
        }
    )");

    write_test_file("main.cp", R"(
        #include <std/test.hp>

        int main() {
            return add2(5);
        }
    )");

    check("system include", compile_file_and_run("main.cp") == 7);

    // ---- Preprocessor Multi-Error ----
    std::cout << "\n-- Preprocessor Multi-Error --\n";

    write_test_file("multi_directive.cp", R"(
        #bad
        #pragma test

        int main() {
            return 0;
        }
    )");

    check("preprocessor collects multiple directive errors", preprocess_error_count("multi_directive.cp", 2));

    write_test_file("multi_token.cp", R"(
        int x = @;
        int y = $;

        int main() {
            return 0;
        }
    )");

    check("preprocessor collects multiple token errors", preprocess_error_count("multi_token.cp", 2));

    write_test_file("multi_mixed.cp", R"(
        #bad
        int x = @;

        int main() {
            return 0;
        }
    )");

    check("preprocessor collects directive and token errors", preprocess_error_count("multi_mixed.cp", 2));

    // The same source runs on reference and production MASM runtimes in CI.
    write_test_file("guard.hp", R"(
        #ifndef TEST_GUARD_HP
        #define TEST_GUARD_HP
        #include "guard.hp"
        int guarded(int x) { return x + 1; }
        #endif
    )");
    write_test_file("macro96.cp", R"(
        #define HEADER "guard.hp"
        #define PROBE __has_include
        #define std nonexistent
        #if !PROBE(<std/test.hp>)
        #error system header was not found
        #endif
        #include HEADER
        #include "guard.hp"
        #define ADD(a, b) ((a) + (b))
        #define ID(x) x
        #define CAT_I(a, b) a ## b
        #define CAT(a, b) CAT_I(a, b)
        #define N 3
        #define SELECT(first, ...) ADD(first __VA_OPT__(,) __VA_ARGS__)
        #if defined(HEADER) && __has_include(HEADER) && !__has_include("missing.hp")
        #if (1 + 2 * 3 == 7) && (0 && 1 / 0 || 1)
        int value3 = 37;
        #endif
        #elifdef NEVER_DEFINED
        invalid syntax ignored
        #else
        #error wrong conditional branch
        #endif
        #undef HEADER
        #ifdef HEADER
        #error undef failed
        #endif
        int main() { return guarded(SELECT(CAT(value, N), ID(4))); }
    )");
    check(
        "conditional macros, include guard, paste and variadics execute",
        compile_file_and_run("macro96.cp") == 42
    );

    write_test_file("conditional96.cp", R"(
        #if 0
        #unknown ignored
        #elifdef NOPE
        #error ignored
        #elifndef OTHER
        #define VALUE 42
        #else
        #error ignored
        #endif
        #if !defined(VALUE) || (1 ? 0 : (1 / 0))
        #error incorrect conditional
        #endif
        int main() { return VALUE; }
    )");
    check("elifdef elifndef and short circuit", compile_file_and_run("conditional96.cp") == 42);

    write_test_file("stringify96.cp", R"(
#define STRING(x) #x
#define VALUE 123
#define STRING_EXPANDED(x) STRING(x)
int main() {
    char* raw = STRING(VALUE);
    char* expanded = STRING_EXPANDED(VALUE);
    char* file = __FILE__;
    return raw[0] == 'V' && raw[4] == 'E' && expanded[0] == '1' &&
           expanded[2] == '3' && file[0] != 0 && __LINE__ > 0;
}
    )");
    check(
        "stringification and predefined location macros execute", compile_file_and_run("stringify96.cp") == 1
    );

    write_test_file("bad_macro96.cp", "#define F(x) x\nint main() { return F(1, 2); }\n");
    check("macro argument count diagnosed", preprocess_fails("bad_macro96.cp", "wrong number of arguments"));
    write_test_file("bad_cond96.cp", "#if 1\n#else\n#else\n#endif\n");
    check("duplicate else diagnosed", preprocess_fails("bad_cond96.cp", "duplicate #else"));
    write_test_file("line_directive.cp", R"(
        #define LINE_VALUE 120
        #define FILE_VALUE "virtual.cp"
        #line LINE_VALUE FILE_VALUE
        int a=__LINE__;
        #line 7
        int b=__LINE__;
        #line 200 \
        "spliced.cp"
        int c=__LINE__;
        #if __LINE__ != 201
        #error bad line
        #endif
        #if 0
        #line 999 "ignored.cp"
        #endif
        int main(void) { return a==120 && b==7 && c==200 && __FILE__[0]=='s' ? 42 : 0; }
    )");
    check("#line macro expansion, splicing and inactive branch", compile_file_and_run("line_directive.cp") == 42);
    write_test_file("line_filename_escapes.cp", R"(
        #line 10 "a\nb\\c\"d"
        int main(void) { char *p=__FILE__; return p[0]=='a' && p[1]=='\n' && p[2]=='b' &&
            p[3]=='\\' && p[4]=='c' && p[5]=='"' && p[6]=='d' ? 42 : 0; }
    )");
    check("#line filename escapes survive __FILE__", compile_file_and_run("line_filename_escapes.cp") == 42);
    write_test_file("line_nested.hp", R"(
        #line 300 "nested.cp"
        #if __LINE__ != 300
        #error nested line mismatch
        #endif
        int nested=__LINE__;
    )");
    write_test_file("line_include.cp", R"(
        #line 50 "missing/virtual.cp"
        #include "line_nested.hp"
        int a=__LINE__;
        int main(void) { return a==51 && nested==303 && __FILE__[0]=='m' ? 42 : 0; }
    )");
    check("#line does not change include search and restores parent", compile_file_and_run("line_include.cp") == 42);
    write_test_file("line_has_include.cp", R"(
        #line 42 "missing/virtual.cp"
        #if __has_include("line_nested.hp")
        int main(void) { return 42; }
        #else
        #error has_include used virtual path
        #endif
    )");
    check("#line does not change has_include search", compile_file_and_run("line_has_include.cp") == 42);
    for (const auto& value : {"", "0", "-1", "0x10", "1u", "2147483648", "3 u8\"file\"", "3 \"file\" 2"}) {
        write_test_file("line_bad.cp", std::string("#line ") + value + "\nint main(void) { return 0; }\n");
        check((std::string("invalid #line rejected: ") + value).c_str(), preprocess_fails("line_bad.cp", "invalid #line directive"));
    }
    write_test_file("digraphs.cp", R"(
        %:define JOIN(a,b) a %:%: b
        %:define STR(a) %:a
        %:if 2 > 1
        int main(void) <% int v<:2:> = <%20,22%>; int joined=0;
            JOIN(join,ed) = v<:0:> + v<:1:>;
            char *s=STR(<:); char *u=JOIN(u8,"x");
            return joined == 42 && s<:0:>=='<' && s<:1:>==':' && s<:2:>==0 && u<:0:>=='x' ? 42 : 0;
        %>
        %:else
        int main(void) { return 0; }
        %:endif
    )");
    check("C digraph directives, stringify, paste and syntax", compile_file_and_run("digraphs.cp") == 42);
    write_test_file("digraph_header.h", "#define DIGRAPH_VALUE 42\n");
    write_test_file("digraph_include.cp", "%:include \"digraph_header.h\"\nint main(void) <% return DIGRAPH_VALUE; %>\n");
    check("digraph include directive", compile_file_and_run("digraph_include.cp") == 42);
    write_test_file("digraph_bad_paste.cp", "%:define BAD(x) %:%: x\n");
    check("digraph invalid paste diagnosed", preprocess_fails("digraph_bad_paste.cp", "## cannot appear"));
    write_test_file("utf8_string_prefix.cp", R"(
        #define u8 99
        #define STR(x) #x
        #define JOIN(a,b) a ## b
        int main(void) {
            char *a=u8"ok"; char *b=JOIN(u8,"hi"); char *s=STR(u8"z");
            return a[0]=='o' && b[0]=='h' && s[0]=='u' && s[1]=='8' &&
                   s[2]=='"' && s[3]=='z' && s[4]=='"' && s[5]==0 ? 42 : 0;
        }
    )");
    check("u8 strings are single preprocessing tokens", compile_file_and_run("utf8_string_prefix.cp") == 42);
    write_test_file("utf8_include_operand.cp", "#if __has_include(u8\"x\")\n#endif\n");
    check("u8 literal rejected as has_include operand", preprocess_fails("utf8_include_operand.cp", "invalid __has_include argument"));
    write_test_file("bad_paste96.cp", "#define CAT(a,b) a ## b\nint main() { return CAT(+, *); }\n");
    check("invalid paste diagnosed", preprocess_fails("bad_paste96.cp", "token paste"));

    std::string sysroot;
#ifdef _MSC_VER
    char* env_sysroot = nullptr;
    size_t env_size = 0;
    if (_dupenv_s(&env_sysroot, &env_size, "OSCC_TEST_SYSROOT") == 0 && env_sysroot) {
        sysroot = env_sysroot;
        std::free(env_sysroot);
    }
#else
    if (const char* env_sysroot = std::getenv("OSCC_TEST_SYSROOT")) {
        sysroot = env_sysroot;
    }
#endif
    if (!sysroot.empty()) {
        write_test_file("real_sysroot.cp", R"(
            #include <std/stdint.hp>
            #include <std/string.hp>
            int main() {
                char a[6]; char b[6];
                strcpy(a, "abcd"); memcpy(b, a, 5);
                memmove(b + 1, b, 4);
                size_t n = strlen(a); uintptr_t ptr = (uintptr_t)&a[0];
                int64_t wide = 4294967296; uint64_t result = wide + n;
                uint64_t max = -1; uint32_t umax = -1;
                return max > 0 && umax > 0 && sizeof(size_t) == 8 && sizeof(intptr_t) == 8 &&
                       (char*)ptr == &a[0] && result == 4294967300 &&
                       b[0] == 'a' && b[1] == 'a' && b[4] == 'd';
            }
        )");
        check(
            "actual sysroot typedefs and string functions execute",
            compile_file_and_run("real_sysroot.cp", sysroot) == 1
        );
    }
    else {
        std::cout << "  [SKIP] real sysroot execution (set OSCC_TEST_SYSROOT)\n";
    }

    cleanup_test_dir();

    return 0;
}