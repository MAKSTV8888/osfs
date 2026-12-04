#include "test_helpers.h"

using namespace test;

int run_function_pointer_tests() {
    std::cout << "\n=== Function Pointer Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    check("named function pointer parameter is callable", compile_and_run(R"(
        int add(int x) { return x + 1; }
        int apply(int (*fn)(int), int x) { return fn(x); }
        int main(void) { return apply(add, 41); }
    )") == 42);
    check("function parameter declarator adjusts to pointer", compile_and_run(R"(
        int add(int x) { return x + 2; }
        int apply(int fn(int), int x) { return fn(x); }
        int main(void) { return apply(add, 40); }
    )") == 42);
    check("unnamed callback prototype matches named definition", compile_and_run(R"(
        int apply(int (*)(int), int);
        int add(int x) { return x + 1; }
        int apply(int (*fn)(int), int x) { return fn(x); }
        int main(void) { return apply(add, 41); }
    )") == 42);
    check("function declarator prototype matches pointer definition", compile_and_run(R"(
        int apply(int (int), int);
        int add(int x) { return x + 1; }
        int apply(int (*fn)(int), int x) { return fn(x); }
        int main(void) { return apply(add, 41); }
    )") == 42);
    check("nested callback signature passes functions", compile_and_run(R"(
        int add(int x) { return x + 1; }
        int invoke(int (*fn)(int), int x) { return fn(x); }
        int apply(int (*higher)(int (*)(int), int), int (*fn)(int), int x) { return higher(fn, x); }
        int main(void) { return apply(invoke, add, 41); }
    )") == 42);
    check("void callback and unnamed prototype", compile_and_run(R"(
        void apply(void (*)(int), int); int result;
        void set(int x) { result = x; }
        void apply(void (*fn)(int), int x) { fn(x); }
        int main(void) { apply(set, 42); return result; }
    )") == 42);
    check("void function parameter adjusts to pointer", compile_and_run(R"(
        int result; void set(int x) { result = x; }
        void apply(void fn(int)) { fn(42); }
        int main(void) { apply(set); return result; }
    )") == 42);
    check("callback with variadic signature can be called", compile_and_run(R"(
        int sum(int count, ...) { return count; }
        int apply(int (*fn)(int, ...)) { return fn(42, 7); }
        int main(void) { return apply(sum); }
    )") == 42);
    check("callback returning pointer retains return type", compile_and_run(R"(
        int value = 42; int *get(void) { return &value; }
        int apply(int *(*fn)(void)) { return *fn(); }
        int main(void) { return apply(get); }
    )") == 42);
    check("const callback parameter is not assignable", compile_and_run(R"(
        int f(int x) { return x; }
        int apply(int (*const fn)(int)) { fn = f; return 0; }
        int main(void) { return apply(f); }
    )").status == RunStatus::SemanticError);
    check("qualified callback prototype matches unqualified definition", compile_and_run(R"(
        int apply(int (*const fn)(int)); int add(int x) { return x + 1; }
        int apply(int (*fn)(int)) { return fn(41); }
        int main(void) { return apply(add); }
    )") == 42);
    check("callback signature rejects nested incompatible function", compile_and_run(R"(
        int invoke(int (*fn)(long), int x) { return fn(x); }
        int apply(int (*fn)(int (*)(int), int)) { return 0; }
        int main(void) { return apply(invoke); }
    )").status == RunStatus::SemanticError);
    check("callback signature rejects variadic mismatch", compile_and_run(R"(
        int f(int x, ...) { return x; }
        int apply(int (*fn)(int)) { return fn(42); }
        int main(void) { return apply(f); }
    )").status == RunStatus::SemanticError);
    check("pointer to const array parameter preserves qualifiers", compile_and_run(R"(
        int apply(int (*const p)[2]) { return (*p)[0] + (*p)[1]; }
        int main(void) { int a[2] = {20, 22}; return apply(&a); }
    )") == 42);
    check("const array pointer parameter cannot be reassigned", compile_and_run(R"(
        int apply(int (*const p)[2]) { p = 0; return 0; }
        int main(void) { int a[2]; return apply(&a); }
    )").status == RunStatus::SemanticError);
    check("plain void parameter is still rejected", compile_and_run(R"(
        int apply(void x) { return 0; } int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("callback parameter rejects incompatible function", compile_and_run(R"(
        int apply(int (*fn)(int)) { return fn(1); }
        int *bad(int x) { return 0; }
        int main(void) { return apply(bad); }
    )").status == RunStatus::SemanticError);
    check("callback pointer and function forms must have matching signatures", compile_and_run(R"(
        int apply(int (*fn)(int)); int apply(int fn(long x)) { return fn(1); }
        int main(void) { return 0; }
    )").status == RunStatus::ParseError);

    // ---- Function Pointer ----
    std::cout << "\n-- Function Pointer --\n";

    check("global function pointer initializer and call", compile_and_run(R"(
            int helper() {
                return 7;
            }

            int add_one(int x) {
                return x + 1;
            }

            int (*fn)(int) = add_one;

            int main() {
                return fn(41);
            }
        )") == 42);

    check("global function pointer assignment and call", compile_and_run(R"(
            int add_one(int x) {
                return x + 1;
            }

            int (*fn)(int);

            int main() {
                fn = add_one;
                return fn(41);
            }
        )") == 42);

    check("local function pointer initializer and call", compile_and_run(R"(
            int add_one(int x) {
                return x + 1;
            }

            int main() {
                int (*fn)(int) = add_one;
                return fn(41);
            }
        )") == 42);

    check("local function pointer assignment and call", compile_and_run(R"(
            int add_one(int x) {
                return x + 1;
            }

            int main() {
                int (*fn)(int);
                fn = add_one;
                return fn(41);
            }
        )") == 42);

    check("function pointer reassignment", compile_and_run(R"(
            int add_one(int x) {
                return x + 1;
            }

            int add_two(int x) {
                return x + 2;
            }

            int main() {
                int (*fn)(int) = add_one;
                fn = add_two;
                return fn(40);
            }
        )") == 42);

    check("function pointer with multiple arguments", compile_and_run(R"(
            int add(int a, int b) {
                return a + b;
            }

            int main() {
                int (*fn)(int, int) = add;
                return fn(20, 22);
            }
        )") == 42);

    check("void function pointer call", compile_and_run(R"(
            int value = 0;

            void set_value(int x) {
                value = x;
            }

            int main() {
                void (*fn)(int) = set_value;
                fn(42);
                return value;
            }
        )") == 42);

    check("first function address is distinct from null", compile_and_run(R"(
        int first(int x) { return x + 1; }
        int main() { int (*fn)(int) = first; if (!fn || fn == nullptr) return 0; return fn(41); }
    )") == 42);
    check(
        "null function pointer tests false",
        compile_and_run("int main() { int (*fn)(int) = nullptr; return !fn && fn == nullptr; }") == 1
    );
    check(
        "calling null function pointer fails",
        compile_and_run("int main() { int (*fn)(int) = nullptr; return fn(1); }").status == RunStatus::VmError
    );
    check("function pointer initialized with nullptr then reassigned", compile_and_run(R"(
            int add_one(int x) {
                return x + 1;
            }

            int main() {
                int (*fn)(int) = nullptr;
                fn = add_one;
                return fn(41);
            }
        )") == 42);

    check("typedef function pointer local init and call", compile_and_run(R"(
            typedef int (*UnaryFn)(int);

            int add_one(int x) {
                return x + 1;
            }

            int main() {
                UnaryFn fn = add_one;
                return fn(41);
            }
        )") == 42);

    check("typedef function pointer global init and call", compile_and_run(R"(
            typedef int (*UnaryFn)(int);

            int add_one(int x) {
                return x + 1;
            }

            UnaryFn fn = add_one;

            int main() {
                return fn(41);
            }
        )") == 42);

    check(
        "local function pointer shadows function name",
        compile_and_run(
            "int f(int x) { return x+1; } int g(int x) { return x+2; } "
            "int main() { int (*f)(int)=g; return f(40); }"
        ) == 42
    );
    check(
        "non-callable local shadows function name",
        compile_and_run("int f() { return 1; } int main() { int f=2; return f(); }").status ==
            RunStatus::SemanticError
    );
    check(
        "function pointer integer cast retains nonzero VM representation",
        compile_and_run("int f() { return 0; } int main() { int (*p)()=f; return (long long)p != 0; }") == 1
    );
    check(
        "address of function yields callable function pointer",
        compile_and_run("int f(int x) { return x+2; } int main() { int (*p)(int)=&f; return p(40); }") == 42
    );
    check(
        "address of function pointer variable still points to storage",
        compile_and_run(
            "int f(int x) { return x+2; } int main() { int (*p)(int)=f; return &p != nullptr; }"
        ) == 1
    );

    // ---- Function Pointer Errors ----
    std::cout << "\n-- Function Pointer Errors --\n";

    check("incompatible signature init rejected", [&]() {
        auto code = compile_and_run(R"(
                int add(int a, int b) {
                    return a + b;
                }

                int main() {
                    int (*fn)(int) = add;
                    return 0;
                }
            )");
        return code.status == RunStatus::SemanticError;
    }());

    check("incompatible signature assignment rejected", [&]() {
        auto code = compile_and_run(R"(
                int add(int a, int b) {
                    return a + b;
                }

                int main() {
                    int (*fn)(int);
                    fn = add;
                    return 0;
                }
            )");
        return code.status == RunStatus::SemanticError;
    }());

    check("incompatible return type rejected", [&]() {
        auto code = compile_and_run(R"(
                float get_value() {
                    return 1.0;
                }

                int main() {
                    int (*fn)() = get_value;
                    return 0;
                }
            )");
        return code.status == RunStatus::SemanticError;
    }());

    check("wrong argument count rejected", [&]() {
        auto code = compile_and_run(R"(
                int add_one(int x) {
                    return x + 1;
                }

                int main() {
                    int (*fn)(int) = add_one;
                    return fn(1, 2);
                }
            )");
        return code.status == RunStatus::SemanticError;
    }());

    check("wrong argument type rejected", [&]() {
        auto code = compile_and_run(R"(
                struct Vec2 { int x; int y; };

                int process(int x) {
                    return x;
                }

                int main() {
                    int (*fn)(int) = process;
                    Vec2 v;
                    v.x = 1;
                    return fn(v);
                }
            )");
        return code.status == RunStatus::SemanticError;
    }());

    cleanup_test_dir();

    return 0;
}