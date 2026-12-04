#include "test_helpers.h"

using namespace test;

int run_global_tests() {
    std::cout << "\n=== Global Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    check(
        "local assignment does not modify shadowed global",
        compile_and_run(
            "int x = 10; int f() { int x = 1; x = 2; return x; } int main() { return f() * 10 + x; }"
        ) == 30
    );
    check(
        "local assignment expression does not modify shadowed global",
        compile_and_run(
            "int x = 10; int f() { int x = 1; return (x = 2); } int main() { return f() * 10 + x; }"
        ) == 30
    );
    check(
        "narrow local shadows global on assignment",
        compile_and_run(
            "int x = 10; int f() { char x = 1; x = 255; return x; } int main() { return f() + x; }"
        ) == 9
    );

    check("static shadow restores global in following functions", compile_and_run(R"(
        int x = 40; int f() { static int x = 2; return x; } int main() { return f() + x; }
    )") == 42);
    check("nested static shadow restores outer local", compile_and_run(R"(
        int main() { int x = 40; { static int x = 2; x++; } return x + 2; }
    )") == 42);
    check("static shadow has distinct block scopes", compile_and_run(R"(
        int main() { int result = 0; { static int x = 40; result = x; } { static int x = 2; result = result + x; } return result; }
    )") == 42);

    check("file-scope compound literal has static storage", compile_and_run(R"(
        int *p = (int[]){10, 20, 12};
        int sum() { return p[0] + p[1] + p[2]; }
        int main() { return sum(); }
    )") == 42);
    check("file-scope compound literal keeps modifications", compile_and_run(R"(
        struct P { int a; int b; }; struct P *p = &(struct P){1, 20};
        void change() { p->a = 22; }
        int main() { change(); return p->a + p->b; }
    )") == 42);

    // ---- Globals ----
    std::cout << "\n-- Globals --\n";

    check("global read", compile_and_run(R"(
            int g = 42;
            int main() { return g; }
        )") == 42);

    check("global write", compile_and_run(R"(
            int g = 1;
            int main() {
                g = 7;
                return g;
            }
        )") == 7);

    check("global across functions", compile_and_run(R"(
            int counter = 0;

            int inc() {
                counter = counter + 1;
                return counter;
            }

            int main() {
                inc();
                inc();
                return counter;
            }
        )") == 2);

    check("global default zero", compile_and_run(R"(
            int g;
            int main() { return g; }
        )") == 0);

    // ---- Static ----
    std::cout << "\n-- Static --\n";

    check("static local basic", compile_and_run(R"(
            int counter() {
                static int x = 0;
                x = x + 1;
                return x;
            }

            int main() {
                counter();
                counter();
                return counter();
            }
        )") == 3);

    check("static local persists", compile_and_run(R"(
            int add_ten() {
                static int total = 0;
                total = total + 10;
                return total;
            }

            int main() {
                add_ten();
                add_ten();
                add_ten();
                return add_ten();
            }
        )") == 40);

    check("static local independent", compile_and_run(R"(
            int foo() {
                static int x = 0;
                x = x + 1;
                return x;
            }

            int bar() {
                static int x = 0;
                x = x + 10;
                return x;
            }

            int main() {
                foo();
                foo();
                bar();
                return foo() + bar();
            }
        )") == 23);

    check("static with no init", compile_and_run(R"(
            int next() {
                static int x;
                x = x + 1;
                return x;
            }

            int main() {
                next();
                next();
                return next();
            }
        )") == 3);

    check("static const rejected", [&]() {
        auto code = compile_and_run(R"(
                int main() {
                    static const int x = 42;
                    x = 10;
                    return x;
                }
            )");
        return code.status == RunStatus::SemanticError;
    }());

    // ---- Increment / Decrement ----
    std::cout << "\n-- Increment / Decrement --\n";

    check("prefix increment", compile_and_run(R"(
            int main() {
                int a = 1;
                return ++a;
            }
        )") == 2);

    check("postfix increment returns old value", compile_and_run(R"(
            int main() {
                int a = 1;
                return a++;
            }
        )") == 1);

    check("postfix increment updates variable", compile_and_run(R"(
            int main() {
                int a = 1;
                int b = a++;
                return a + b;
            }
        )") == 3);

    check("prefix decrement", compile_and_run(R"(
            int main() {
                int a = 3;
                return --a;
            }
        )") == 2);

    check("postfix decrement returns old value", compile_and_run(R"(
            int main() {
                int a = 3;
                return a--;
            }
        )") == 3);

    check("mixed update expressions", compile_and_run(R"(
            int main() {
                int a = 5;
                int b = ++a;
                int c = a--;
                return a + b + c;
            }
        )") == 17);

    check("update global", compile_and_run(R"(
            int g = 1;
            int main() {
                g++;
                ++g;
                return g;
            }
        )") == 3);

    check("update in while", compile_and_run(R"(
            int main() {
                int i = 0;
                while (i++ < 5) {
                }
                return i;
            }
        )") == 6);

    check(
        "invalid prefix target",
        compile_and_run(R"(
            int main() {
                ++1;
                return 0;
            }
        )")
                .status == RunStatus::SemanticError
    );

    check(
        "invalid postfix target",
        compile_and_run(R"(
            int value() {
                return 1;
            }

            int main() {
                value()++;
                return 0;
            }
        )")
                .status == RunStatus::SemanticError
    );

    cleanup_test_dir();

    return 0;
}