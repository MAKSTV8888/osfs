#include "test_helpers.h"
#include <cstdlib>

using namespace test;

int run_preprocessor_tests() {
    std::cout << "\n=== Preprocessor Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // ---- Preprocessor ----
    std::cout << "\n-- Preprocessor --\n";

    write_test_file("comment.cp", "/* comment\n#unknown ignored\n*/\n"
        "/* prefix */ #define ANSWER 40 /* comment */\n"
        "int main() { return ANSWER/**/+2; }\n");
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

    check("local include",
        compile_file_and_run("main.cp") == 5);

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

    check("pragma once duplicate include",
        compile_file_and_run("main.cp") == 12);

    // define basic
    write_test_file("main.cp", R"(
        #define X 42

        int main() {
            return X;
        }
    )");

    check("define basic",
        compile_file_and_run("main.cp") == 42);

    // define chained
    write_test_file("main.cp", R"(
        #define A 10
        #define B A

        int main() {
            return B;
        }
    )");

    check("define chained",
        compile_file_and_run("main.cp") == 10);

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

    check("define in header",
        compile_file_and_run("main.cp") == 123);

    // define in expression
    write_test_file("main.cp", R"(
        #define N 4

        int main() {
            return N + 3;
        }
    )");

    check("define in expression",
        compile_file_and_run("main.cp") == 7);

    // parse error reports included file
    write_test_file("bad.hp", "int x =\n");

    write_test_file("main.cp", R"(
        #include "bad.hp"

        int main() {
            return 0;
        }
    )");

    check("parse error in included file",
        parse_fails_in_file("main.cp", "bad.hp"));

    // cyclic include
    write_test_file("a.hp", "#include \"b.hp\"\n");
    write_test_file("b.hp", "#include \"a.hp\"\n");

    write_test_file("main.cp", R"(
        #include "a.hp"

        int main() {
            return 0;
        }
    )");

    check("cyclic include detected",
        preprocess_fails("main.cp", "cyclic"));

    // cannot compile header directly
    write_test_file("direct.hp", "int x = 1;\n");

    check("cannot compile header directly",
        preprocess_fails("direct.hp", "cannot compile header"));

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

    check("system include",
        compile_file_and_run("main.cp") == 7);

    // ---- Preprocessor Multi-Error ----
    std::cout << "\n-- Preprocessor Multi-Error --\n";

    write_test_file("multi_directive.cp", R"(
        #bad
        #pragma test

        int main() {
            return 0;
        }
    )");

    check("preprocessor collects multiple directive errors",
        preprocess_error_count("multi_directive.cp", 2));

    write_test_file("multi_token.cp", R"(
        int x = @;
        int y = $;

        int main() {
            return 0;
        }
    )");

    check("preprocessor collects multiple token errors",
        preprocess_error_count("multi_token.cp", 2));

    write_test_file("multi_mixed.cp", R"(
        #bad
        int x = @;

        int main() {
            return 0;
        }
    )");

    check("preprocessor collects directive and token errors",
        preprocess_error_count("multi_mixed.cp", 2));

    std::string sysroot;
#ifdef _MSC_VER
    char* env_sysroot = nullptr;
    size_t env_size = 0;
    if (_dupenv_s(&env_sysroot, &env_size, "OSCC_TEST_SYSROOT") == 0 && env_sysroot) {
        sysroot = env_sysroot;
        std::free(env_sysroot);
    }
#else
    if (const char* env_sysroot = std::getenv("OSCC_TEST_SYSROOT")) sysroot = env_sysroot;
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
        check("actual sysroot typedefs and string functions execute", compile_file_and_run("real_sysroot.cp", sysroot) == 1);
    } else {
        std::cout << "  [SKIP] real sysroot execution (set OSCC_TEST_SYSROOT)\n";
    }

    cleanup_test_dir();

    return 0;
}