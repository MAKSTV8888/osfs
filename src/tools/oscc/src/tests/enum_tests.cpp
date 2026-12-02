#include "test_helpers.h"

using namespace test;

int run_enum_tests() {
    std::cout << "\n=== Enum Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // ---- Enum ----
    std::cout << "\n-- Enum --\n";

    check("enum basic",
        compile_and_run(R"(
            enum Color {
                RED,
                GREEN,
                BLUE
            };

            int main() {
                return GREEN;
            }
        )") == 1);

    check("enum explicit values",
        compile_and_run(R"(
            enum Status {
                OK = 0,
                ERR = -1,
                PENDING = 10
            };

            int main() {
                return PENDING;
            }
        )") == 10);

    check("enum auto increment",
        compile_and_run(R"(
            enum Fruit {
                APPLE = 5,
                BANANA,
                CHERRY
            };

            int main() {
                return CHERRY;
            }
        )") == 7);

    check("enum variable",
        compile_and_run(R"(
            enum Color {
                RED,
                GREEN,
                BLUE
            };

            int main() {
                Color c = GREEN;
                return c;
            }
        )") == 1);

    check("enum to int",
        compile_and_run(R"(
            enum Color {
                RED,
                GREEN,
                BLUE
            };

            int main() {
                int x = BLUE;
                return x;
            }
        )") == 2);

    check("enum in expression",
        compile_and_run(R"(
            enum Offset {
                A = 10,
                B = 20
            };

            int main() {
                return A + B;
            }
        )") == 30);

    check("enum comparison",
        compile_and_run(R"(
            enum Color {
                RED,
                GREEN,
                BLUE
            };

            int main() {
                Color c = GREEN;
                if (c == GREEN) {
                    return 1;
                }
                return 0;
            }
        )") == 1);

    check("enum scoped access plain",
        compile_and_run(R"(
            enum Color {
                RED,
                GREEN,
                BLUE
            };

            int main() {
                return Color::BLUE;
            }
        )") == 2);

    // ---- Enum Class ----
    std::cout << "\n-- Enum Class --\n";

    check("enum class basic",
        compile_and_run(R"(
            enum class Direction {
                UP,
                DOWN,
                LEFT,
                RIGHT
            };

            int main() {
                Direction d = Direction::UP;
                return 0;
            }
        )") == 0);

    check("enum class comparison",
        compile_and_run(R"(
            enum class Direction {
                UP,
                DOWN,
                LEFT,
                RIGHT
            };

            int main() {
                Direction d = Direction::LEFT;
                if (d == Direction::LEFT) {
                    return 1;
                }
                return 0;
            }
        )") == 1);

    check("enum class explicit values",
        compile_and_run(R"(
            enum class ErrorCode {
                NONE = 0,
                NOT_FOUND = 404,
                INTERNAL = 500
            };

            int main() {
                ErrorCode e = ErrorCode::NOT_FOUND;
                if (e == ErrorCode::NOT_FOUND) {
                    return 404;
                }
                return 0;
            }
        )") == 404);

    check("enum class sizeof",
        compile_and_run(R"(
            enum class Foo {
                A, B, C
            };

            int main() {
                return sizeof(Foo);
            }
        )") == 4);

    cleanup_test_dir();

    return 0;
}