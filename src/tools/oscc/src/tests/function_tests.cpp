#include "test_helpers.h"

using namespace test;

int run_function_tests() {
    std::cout << "\n=== Function Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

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

    cleanup_test_dir();

    return 0;
}