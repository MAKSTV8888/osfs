#include "test_helpers.h"

using namespace test;

int run_string_tests() {
    std::cout << "\n=== String Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    check("sizeof string literal counts UTF-8 bytes and terminator", compile_and_run(
        "int main() { return sizeof(\"" "\xd0\x9f\xd1\x80" "\") == 5 ? 42 : 0; }") == 42);
    check("UTF-8 bytes survive string literals and output", [&]() {
        const std::string text = "\xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82";
        const auto result = compile_and_run("int main() { __syscall(1, \"" + text + "\"); return 42; }");
        return result == 42 && get_output() == text;
    }());

    check("universal character names encode target UTF-8", [&]() {
        auto result = compile_and_run(R"(
            int main(void) { __syscall(1, "\u041f\u0440\u0438\u0432\u0435\u0442"); return 42; }
        )");
        return result == 42 && get_output() == "\xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82";
    }());
    check("C11 u8 string literals use UTF-8 bytes", compile_and_run(R"(
        int main(void) { char a[]=u8"\u041f\U0001f600";
            static_assert(sizeof(u8"\u041f\U0001f600")==7);
            return sizeof(a)==7 && (unsigned char)a[0]==0xd0 && (unsigned char)a[1]==0x9f &&
                (unsigned char)a[2]==0xf0 && (unsigned char)a[5]==0x80 ? 42 : 0; }
    )") == 42);
    check("u8 and ordinary adjacent literals concatenate", compile_and_run(R"(
        int main(void) { char a[]="A" u8"\u00e9" "B"; return sizeof(a)==5 && a[0]=='A' &&
            (unsigned char)a[1]==0xc3 && (unsigned char)a[2]==0xa9 && a[3]=='B' ? 42 : 0; }
    )") == 42);
    check("u8 numeric and embedded null escapes", compile_and_run(R"(
        int main(void) { char a[]=u8"\377\x80\0x"; return sizeof(a)==5 &&
            (unsigned char)a[0]==255 && (unsigned char)a[1]==128 && a[2]==0 && a[3]=='x' ? 42 : 0; }
    )") == 42);
    check("u8 invalid UCN rejected", compile_and_run(R"(
        int main(void) { char *s=u8"\ud800"; return 0; }
    )").status == RunStatus::ParseError);
    check("u8 character literal remains unsupported in C11", compile_and_run(R"(
        int main(void) { return u8'x'; }
    )").status == RunStatus::ParseError);
    check("universal character names support scalar boundaries and concatenation", compile_and_run(R"(
        int main(void) { char a[] = "\u00a0\u07ff" "\u0800\uffff\U00010000\U0010ffff";
            return sizeof(a) == 19 && (unsigned char)a[0] == 0xc2 && (unsigned char)a[2] == 0xdf &&
                (unsigned char)a[4] == 0xe0 && (unsigned char)a[7] == 0xef &&
                (unsigned char)a[10] == 0xf0 && (unsigned char)a[14] == 0xf4 ? 42 : 0; }
    )") == 42);
    check("universal names allow three C basic characters", compile_and_run(R"(
        int main(void) { return '\u0024' == '$' && "\u0040\u0060"[0] == '@' ? 42 : 0; }
    )") == 42);
    check("invalid universal character names are rejected", [] {
        for (const auto& escape : {"\\u0041", "\\u0000", "\\ud800", "\\udfff", "\\U00110000", "\\u12", "\\UFFFFFFFF", "\\uXX00"}) {
            if (compile_and_run("int main(void) { char *p = \"" + std::string(escape) + "\"; return 0; }").status != RunStatus::ParseError) return false;
        }
        return true;
    }());
    check("multibyte character literal is rejected explicitly", compile_and_run(R"(
        int main(void) { return '\u041f'; }
    )").status == RunStatus::ParseError);
    // ---- Strings ----
    std::cout << "\n-- Strings --\n";

    check("print string",
        [&]() {
            auto code = compile_and_run(R"(
                int main() {
                    __syscall(1, "Hello");
                    return 0;
                }
            )");
            return code == 0 && get_output() == "Hello";
        }());

    check("print two strings",
        [&]() {
            auto code = compile_and_run(R"(
                int main() {
                    __syscall(1, "Hello ");
                    __syscall(1, "World");
                    return 0;
                }
            )");
            return code == 0 && get_output() == "Hello World";
        }());

    check("print string and int",
        [&]() {
            auto code = compile_and_run(R"(
                int main() {
                    __syscall(1, "x=");
                    __syscall(1, "42");
                    return 0;
                }
            )");
            return code == 0 && get_output() == "x=42";
        }());

    check("print string with newline",
        [&]() {
            auto code = compile_and_run(R"(
                int main() {
                    __syscall(1, "line1\nline2");
                    return 0;
                }
            )");
            return code == 0 && get_output() == "line1\nline2";
        }());

    check("multiple unique strings",
        [&]() {
            auto code = compile_and_run(R"(
                int main() {
                    __syscall(1, "aaa");
                    __syscall(1, "bbb");
                    __syscall(1, "ccc");
                    return 0;
                }
            )");
            return code == 0 && get_output() == "aaabbbccc";
        }());

    check("first string literal is not nullptr", compile_and_run("int main() { char* p = \"abc\"; return p != nullptr && p[0] == 'a'; }") == 1);
    check("empty string literal is not nullptr", compile_and_run("int main() { char* p = \"\"; return p != nullptr && p[0] == 0; }") == 1);
    check("strings and addressable globals do not overlap", compile_and_run("int x = 42; int main() { char* s = \"abc\"; int* p = &x; return s[1] == 'b' && *p == 42; }") == 1);

    // ---- Strings as char* ----
    std::cout << "\n-- Strings as char* --\n";

    check("string literal in syscall",
        [&]() {
            auto code = compile_and_run(R"(
                int main() {
                    __syscall(1, "Hello");
                    return 0;
                }
            )");
            return code == 0 && get_output() == "Hello";
        }());

    check("multiple strings",
        [&]() {
            auto code = compile_and_run(R"(
                int main() {
                    __syscall(1, "abc");
                    __syscall(1, "def");
                    return 0;
                }
            )");
            return code == 0 && get_output() == "abcdef";
        }());

    check("string with int output",
        [&]() {
            auto code = compile_and_run(R"(
                int main() {
                    __syscall(1, "val=");
                    __syscall(1, "99");
                    return 0;
                }
            )");
            return code == 0 && get_output() == "val=99";
        }());

    check("string after array ops",
        [&]() {
            auto code = compile_and_run(R"(
                int main() {
                    int arr[3];
                    arr[0] = 1;
                    arr[1] = 2;
                    arr[2] = 3;
                    __syscall(1, "sum");
                    return arr[0] + arr[1] + arr[2];
                }
            )");
            return code == 6 && get_output() == "sum";
        }());

    check("string in function",
        [&]() {
            auto code = compile_and_run(R"(
                void greet() {
                    __syscall(1, "hi");
                }

                int main() {
                    greet();
                    greet();
                    return 0;
                }
            )");
            return code == 0 && get_output() == "hihi";
        }());

    check("string escape newline",
        [&]() {
            auto code = compile_and_run(R"(
                int main() {
                    __syscall(1, "a\nb");
                    return 0;
                }
            )");
            return code == 0 && get_output() == "a\nb";
        }());

    cleanup_test_dir();

    return 0;
}