#include "test_helpers.h"

using namespace test;

int run_control_tests() {
    std::cout << "\n=== Control Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // ---- Switch ----
    std::cout << "\n-- Switch --\n";

    check("switch basic",
        compile_and_run(R"(
            int main() {
                int x = 2;
                switch (x) {
                    case 1:
                        return 10;
                    case 2:
                        return 20;
                    case 3:
                        return 30;
                }
                return 0;
            }
        )") == 20);

    check("switch default",
        compile_and_run(R"(
            int main() {
                int x = 99;
                switch (x) {
                    case 1:
                        return 10;
                    default:
                        return 42;
                }
                return 0;
            }
        )") == 42);

    check("switch break",
        compile_and_run(R"(
            int main() {
                int x = 1;
                int result = 0;
                switch (x) {
                    case 1:
                        result = 10;
                        break;
                    case 2:
                        result = 20;
                        break;
                }
                return result;
            }
        )") == 10);

    check("switch no match no default",
        compile_and_run(R"(
            int main() {
                int x = 99;
                switch (x) {
                    case 1:
                        return 10;
                    case 2:
                        return 20;
                }
                return 0;
            }
        )") == 0);

    check("switch with enum",
        compile_and_run(R"(
            enum Color {
                RED,
                GREEN,
                BLUE
            };

            int main() {
                Color c = GREEN;
                switch (c) {
                    case RED:
                        return 1;
                    case GREEN:
                        return 2;
                    case BLUE:
                        return 3;
                }
                return 0;
            }
        )") == 2);

    check("switch with enum class",
        compile_and_run(R"(
            enum class Dir {
                UP,
                DOWN,
                LEFT,
                RIGHT
            };

            int main() {
                Dir d = Dir::LEFT;
                switch (d) {
                    case Dir::UP:
                        return 1;
                    case Dir::DOWN:
                        return 2;
                    case Dir::LEFT:
                        return 3;
                    case Dir::RIGHT:
                        return 4;
                }
                return 0;
            }
        )") == 3);

    check("switch multiple statements in case",
        compile_and_run(R"(
            int main() {
                int x = 2;
                int a = 0;
                int b = 0;
                switch (x) {
                    case 2:
                        a = 10;
                        b = 20;
                        break;
                }
                return a + b;
            }
        )") == 30);

    // ---- Ternary ----
    std::cout << "\n-- Ternary --\n";

    check("ternary true",
        compile_and_run(R"(
            int main() {
                int x = 1;
                int y = x > 0 ? 10 : 20;
                return y;
            }
        )") == 10);

    check("ternary false",
        compile_and_run(R"(
            int main() {
                int x = -1;
                int y = x > 0 ? 10 : 20;
                return y;
            }
        )") == 20);

    check("ternary in expression",
        compile_and_run(R"(
            int main() {
                int a = 5;
                int b = 3;
                return (a > b ? a : b) + 1;
            }
        )") == 6);

    check("ternary nested",
        compile_and_run(R"(
            int main() {
                int x = 2;
                int y = x == 1 ? 10 : x == 2 ? 20 : 30;
                return y;
            }
        )") == 20);

    check("ternary with function call",
        compile_and_run(R"(
            int double_it(int x) {
                return x * 2;
            }

            int main() {
                int x = 5;
                return x > 3 ? double_it(x) : 0;
            }
        )") == 10);

    check("ternary as return",
        compile_and_run(R"(
            int abs(int x) {
                return x >= 0 ? x : -x;
            }

            int main() {
                return abs(-7);
            }
        )") == 7);

    cleanup_test_dir();

    return 0;
}