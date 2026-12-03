#include "test_helpers.h"

using namespace test;

int run_loop_tests() {
    std::cout << "\n=== Loop Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    check("for initializer shadows outer variable only inside the loop",
        compile_and_run(R"(
            int main() {
                int x = 42;
                for (int x = 0; x < 3; x++) { }
                return x;
            }
        )") == 42);

    check("for initializer is not visible after the loop",
        compile_and_run(R"(
            int main() {
                for (int x = 0; x < 3; x++) { }
                return x;
            }
        )").status == RunStatus::SemanticError);

    check("separate for loops can reuse the initializer name",
        compile_and_run(R"(
            int main() {
                int sum = 0;
                for (int x = 0; x < 2; x++) { sum = sum + x; }
                for (int x = 0; x < 3; x++) { sum = sum + x; }
                return sum;
            }
        )") == 4);

    // ---- While ----
    std::cout << "\n-- While --\n";

    check("while countdown",
        compile_and_run(R"(
            int main() {
                int x = 5;
                while (x > 0) { x = x - 1; }
                return x;
            }
        )") == 0);

    check("while sum",
        compile_and_run(R"(
            int main() {
                int i = 0;
                int sum = 0;
                while (i < 10) {
                    sum = sum + i;
                    i = i + 1;
                }
                return sum;
            }
        )") == 45);

    // ---- Do While ----
    std::cout << "\n-- Do While --\n";

    check("do while basic",
        compile_and_run(R"(
            int main() {
                int x = 0;
                do {
                    x = x + 1;
                } while (x < 5);
                return x;
            }
        )") == 5);

    check("do while runs at least once",
        compile_and_run(R"(
            int main() {
                int x = 100;
                do {
                    x = x + 1;
                } while (x < 5);
                return x;
            }
        )") == 101);

    check("do while with break",
        compile_and_run(R"(
            int main() {
                int x = 0;
                do {
                    if (x == 3) {
                        break;
                    }
                    x = x + 1;
                } while (x < 10);
                return x;
            }
        )") == 3);

    check("do while with continue",
        compile_and_run(R"(
            int main() {
                int x = 0;
                int sum = 0;
                do {
                    x = x + 1;
                    if (x == 3) {
                        continue;
                    }
                    sum = sum + x;
                } while (x < 5);
                return sum;
            }
        )") == 12);

    check("do while nested",
        compile_and_run(R"(
            int main() {
                int i = 0;
                int count = 0;
                do {
                    int j = 0;
                    do {
                        count = count + 1;
                        j = j + 1;
                    } while (j < 3);
                    i = i + 1;
                } while (i < 3);
                return count;
            }
        )") == 9);

    // ---- For ----
    std::cout << "\n-- For --\n";

    check("for basic",
        compile_and_run(R"(
        int main() {
            int sum = 0;
            int i;
            for (i = 0; i < 5; i = i + 1) {
                sum = sum + i;
            }
            return sum;
        }
    )") == 10);

    check("for with break",
        compile_and_run(R"(
        int main() {
            int i;
            for (i = 0; i < 100; i = i + 1) {
                if (i == 5) {
                    break;
                }
            }
            return i;
        }
    )") == 5);

    check("for with continue",
        compile_and_run(R"(
        int main() {
            int sum = 0;
            int i;
            for (i = 0; i < 5; i = i + 1) {
                if (i == 2) {
                    continue;
                }
                sum = sum + i;
            }
            return sum;
        }
    )") == 8);

    check("for no init",
        compile_and_run(R"(
        int main() {
            int i = 0;
            int sum = 0;
            for (; i < 3; i = i + 1) {
                sum = sum + i;
            }
            return sum;
        }
    )") == 3);

    check("for no update",
        compile_and_run(R"(
        int main() {
            int i;
            for (i = 0; i < 10;) {
                i = i + 3;
            }
            return i;
        }
    )") == 12);

    check("nested for",
        compile_and_run(R"(
        int main() {
            int sum = 0;
            int i;
            int j;
            for (i = 0; i < 3; i = i + 1) {
                for (j = 0; j < 3; j = j + 1) {
                    sum = sum + 1;
                }
            }
            return sum;
        }
    )") == 9);

    // ---- Break / Continue ----
    std::cout << "\n-- Break / Continue --\n";

    check("break in while",
        compile_and_run(R"(
            int main() {
                int x = 0;
                while (1) {
                    x = 7;
                    break;
                }
                return x;
            }
        )") == 7);

    check("continue in while",
        compile_and_run(R"(
            int main() {
                int x = 0;
                int sum = 0;
                while (x < 5) {
                    x = x + 1;
                    if (x == 3) {
                        continue;
                    }
                    sum = sum + x;
                }
                return sum;
            }
        )") == 12);

    cleanup_test_dir();

    return 0;
}