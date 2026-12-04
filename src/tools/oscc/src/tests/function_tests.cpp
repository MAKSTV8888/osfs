#include "test_helpers.h"

using namespace test;

int run_function_tests() {
    std::cout << "\n=== Function Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    check("parenthesized function parameter adjusts to callback", compile_and_run(R"(
        int apply(int (f)(int), int x) { return f(x); } int add(int x) { return x+1; }
        int main(void) { return apply(add,41); }
    )") == 42);
    check("parenthesized function name", compile_and_run(R"(
        int (f)(int x) { return x+1; } int main(void) { return f(41); }
    )") == 42);
    check("function returns pointer to array of pointers to arrays", compile_and_run(R"(
        int a[3]={10,20,12}; int (*rows[2])[3]={0,&a};
        int (*(*factory(void))[2])[3] { return &rows; }
        int main(void) { return (*(*factory())[1])[0]+(*(*factory())[1])[1]+(*(*factory())[1])[2]; }
    )") == 42);
    check("recursive function result matches typedef prototype", compile_and_run(R"(
        typedef int (*Row)[3]; typedef Row Grid[2]; Grid *factory(void);
        int a[3]={10,20,12}; Grid rows={0,&a}; int (*(*factory(void))[2])[3] { return &rows; }
        int main(void) { return (*(*factory())[1])[0]+(*(*factory())[1])[1]+(*(*factory())[1])[2]; }
    )") == 42);
    check("function returns callback returning another callback", compile_and_run(R"(
        int add(int x) { return x+1; } int (*choose(int x))(int) { return add; }
        int (*(*factory(void))(int))(int) { return choose; }
        int main(void) { return factory()(0)(41); }
    )") == 42);
    check("function returns pointer to callback array", compile_and_run(R"(
        int f(int x) { return x+1; } int (*fn[2])(int)={0,f};
        int (*(*factory(void))[2])(int) { return &fn; }
        int main(void) { return (*factory())[1](41); }
    )") == 42);
    check("grouped function returns pointer to array with parameters", compile_and_run(R"(
        int a[2][3] = {{1,2,3},{10,20,12}};
        int (((*factory(int n))))[3] { return &a[n]; }
        int main(void) { return (*factory(1))[0] + (*factory(1))[1] + (*factory(1))[2]; }
    )") == 42);
    check("function returns a callback argument unchanged", compile_and_run(R"(
        int add(int n) { return n + 1; }
        int (*factory(int (*cb)(int)))(int) { return cb; }
        int main(void) { return factory(add)(41); }
    )") == 42);
    check("function returns void callback", compile_and_run(R"(
        int result; void set(int n) { result = n; } void (*factory(void))(int) { return set; }
        int main(void) { factory()(42); return result; }
    )") == 42);
    check("function returning pointer to array rejects incompatible return", compile_and_run(R"(
        int a[2]; int (*factory(void))[3] { return &a; } int main(void) { return 0; }
    )").status == RunStatus::SemanticError);
    check("function returns pointer to array", compile_and_run(R"(
        int a[3] = {10,20,12}; int (*factory(void))[3] { return &a; }
        int main(void) { return (*factory())[0] + (*factory())[1] + (*factory())[2]; }
    )") == 42);
    check("function returning pointer to array matches typedef prototype", compile_and_run(R"(
        typedef int (*Row)[3]; Row factory(void); int a[3] = {10,20,12};
        int (*factory(void))[3] { return &a; }
        int main(void) { Row r = factory(); return (*r)[0] + (*r)[1] + (*r)[2]; }
    )") == 42);
    check("function returns pointer to function", compile_and_run(R"(
        int f(int n) { return n + 1; } int (*factory(void))(int) { return f; }
        int main(void) { return factory()(41); }
    )") == 42);
    check("function returning function pointer prototype matches typedef", compile_and_run(R"(
        typedef int (*Fn)(int); Fn factory(void); int f(int n) { return n + 1; }
        int (*factory(void))(int) { return f; } int main(void) { return factory()(41); }
    )") == 42);
    check("function returns pointer to pointer to array", compile_and_run(R"(
        int a[3] = {10,20,12}; int (*row)[3] = &a; int (**factory(void))[3] { return &row; }
        int main(void) { return (**factory())[0] + (**factory())[1] + (**factory())[2]; }
    )") == 42);
    check("function pointer return preserves incompatible prototype diagnostic", compile_and_run(R"(
        int (*factory(void))[2]; int (*factory(void))[3]; int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    // ---- Functions ----
    std::cout << "\n-- Functions --\n";

    check("simple call",
        compile_and_run(R"(
            int f() { return 7; }
            int main() { return f(); }
        )") == 7);

    check("call with args",
        compile_and_run(R"(
            int add(int a, int b) { return a + b; }
            int main() { return add(20, 22); }
        )") == 42);

    check("mixed narrow parameters use separate argument slots",
        compile_and_run(R"(
            int sum(char a, short b, int c) { return a + b + c; }
            int main() { return sum(1, 2, 39); }
        )") == 42);

    check("signed narrow parameters retain their values",
        compile_and_run(R"(
            int sum(char a, short b, int c) { return a + b + c; }
            int main() { return sum(-1, -2, 45); }
        )") == 42);

    check("nested calls",
        compile_and_run(R"(
            int square(int x) { return x * x; }
            int sum_sq(int a, int b) { return square(a) + square(b); }
            int main() { return sum_sq(3, 4); }
        )") == 25);

    check("recursive factorial",
        compile_and_run(R"(
            int fact(int n) {
                if (n <= 1) { return 1; }
                return n * fact(n - 1);
            }
            int main() { return fact(5); }
        )") == 120);

    // Internal ABI fixtures use a char cursor directly; no stdarg header is
    // provided until the library milestone.
    check("variadic arguments use eight byte slots",
        compile_and_run(R"(
            void __builtin_va_start(char *p, ...);
            int sum(int n, ...) {
                char *p = nullptr;
                __builtin_va_start(p, n);
                int a = *(int*)p;
                p = p + 8;
                int b = *(int*)p;
                p = p + 8;
                int c = *(int*)p;
                return a + b + c;
            }
            int main() { return sum(3, 1, 2, 39); }
        )") == 42);

    check("variadic float and narrow integer promotions",
        compile_and_run(R"(
            void __builtin_va_start(char *p, ...);
            int check(int n, ...) {
                char *p = nullptr;
                __builtin_va_start(p, n);
                double a = *(double*)p;
                p = p + 8;
                int b = *(int*)p;
                return (int)a + b;
            }
            int main() { float f = 2.5f; unsigned char c = 40; return check(2, f, c); }
        )") == 42);

    check("copied variadic cursors advance independently",
        compile_and_run(R"(
            void __builtin_va_start(char *p, ...);
            int check(int n, ...) {
                char *p = nullptr;
                __builtin_va_start(p, n);
                char *q = p;
                p = p + 8;
                return *(int*)p + *(int*)q;
            }
            int main() { return check(2, 20, 22); }
        )") == 42);

    check("variadic indirect call",
        compile_and_run(R"(
            void __builtin_va_start(char *p, ...);
            int read(int n, ...) {
                char *p = nullptr;
                __builtin_va_start(p, n);
                return *(int*)p;
            }
            int main() { int (*f)(int, ...) = read; return f(1, 42); }
        )") == 42);

    check("variadic aggregate values and snapshots",
        compile_and_run(R"(
            void __builtin_va_start(char *p, ...);
            struct Small { short a; short b; };
            struct Big { int a; int b; int c; };
            int read(int n, ...) {
                char *p = nullptr;
                __builtin_va_start(p, n);
                struct Small *small = (struct Small*)p;
                p = p + 8;
                struct Big *big = *(struct Big**)p;
                int value = small->a + small->b + big->a + big->b + big->c;
                big->a = 100;
                return value;
            }
            int main() {
                struct Small s = { 1, 2 };
                struct Big b = { 3, 4, 32 };
                return read(2, s, b) + b.a - 3;
            }
        )") == 42);

    check("variadic nested and recursive calls retain their lists",
        compile_and_run(R"(
            void __builtin_va_start(char *p, ...);
            int read(int n, ...) {
                char *p = nullptr;
                __builtin_va_start(p, n);
                int value = *(int*)p;
                if (n == 0) return value;
                return value + read(n - 1, 1);
            }
            int main() { return read(2, read(0, 40)); }
        )") == 42);

    check("variadic empty list",
        compile_and_run(R"(
            void __builtin_va_start(char *p, ...);
            int read(int n, ...) { char *p = nullptr; __builtin_va_start(p, n); return n; }
            int main() { return read(42); }
        )") == 42);

    check("variadic builtin requires a declaration",
        compile_and_run(R"(
            int f(int n, ...) { char *p = nullptr; __builtin_va_start(p, n); return 0; }
            int main() { return f(1); }
        )").status == RunStatus::SemanticError);

    check("variadic builtin rejects incompatible declaration",
        compile_and_run(R"(
            int __builtin_va_start(int x);
            int main() { return 0; }
        )").status == RunStatus::SemanticError);

    check("variadic function pointer types include ellipsis",
        compile_and_run(R"(
            int f(int n, ...) { return n; }
            int main() { int (*p)(int) = f; return p(1); }
        )").status == RunStatus::SemanticError);

    check("variadic builtin rejects shadowed final parameter",
        compile_and_run(R"(
            void __builtin_va_start(char *p, ...);
            int f(int n, ...) { char *p = nullptr; { int n = 1; __builtin_va_start(p, n); } return 0; }
            int main() { return f(1); }
        )").status == RunStatus::SemanticError);

    check("variadic builtin rejected in fixed function",
        compile_and_run(R"(
            void __builtin_va_start(char *p, ...);
            int f(int n) { char *p = nullptr; __builtin_va_start(p, n); return 0; }
            int main() { return f(1); }
        )").status == RunStatus::SemanticError);

    check("variadic builtin rejects wrong final parameter",
        compile_and_run(R"(
            void __builtin_va_start(char *p, ...);
            int f(int a, int b, ...) { char *p = nullptr; __builtin_va_start(p, a); return 0; }
            int main() { return f(1, 2); }
        )").status == RunStatus::SemanticError);

    check("variadic call rejects too few fixed arguments",
        compile_and_run(R"(
            void __builtin_va_start(char *p, ...);
            int f(int a, int b, ...) { return 0; }
            int main() { return f(1); }
        )").status == RunStatus::SemanticError);

    check("variadic extra expressions are analyzed",
        compile_and_run(R"(
            int f(int n, ...) { return n; }
            int main() { return f(1, missing); }
        )").status == RunStatus::SemanticError);

    check("ellipsis requires an ordinary parameter",
        compile_and_run(R"(
            int f(...) { return 0; }
            int main() { return f(); }
        )").status == RunStatus::ParseError);

    check("ellipsis must be the final parameter",
        compile_and_run(R"(
            int f(int a, ..., int b) { return 0; }
            int main() { return 0; }
        )").status == RunStatus::ParseError);

    check("variadic callee may return an aggregate",
        compile_and_run(R"(
            void __builtin_va_start(char *p, ...);
            struct S { int a; int b; };
            struct S f(int n, ...) {
                char *p = nullptr;
                __builtin_va_start(p, n);
                struct S result = { *(int*)p, n };
                return result;
            }
            int main() { struct S s = f(2, 40); return s.a + s.b; }
        )") == 42);

    check("variadic and fixed prototypes conflict",
        compile_and_run(R"(
            void __builtin_va_start(char *p, ...);
            int f(int, ...);
            int f(int x) { return x; }
            int main() { return f(1); }
        )").status == RunStatus::ParseError);

    cleanup_test_dir();

    return 0;
}