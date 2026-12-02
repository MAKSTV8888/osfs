#include "test_helpers.h"

using namespace test;

int run_long_tests() {
    std::cout << "\n=== Long Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    std::cout << "-- Long --\n";

    check("long basic",
        compile_and_run(R"(
            int main() {
                long x = 42;
                return x;
            }
        )") == 42);

    check("long int syntax",
        compile_and_run(R"(
            int main() {
                long int x = 42;
                return x;
            }
        )") == 42);

    check("signed long",
        compile_and_run(R"(
            int main() {
                signed long x = -5;
                return x + 10;
            }
        )") == 5);

    check("unsigned long",
        compile_and_run(R"(
            int main() {
                unsigned long x = 42;
                return x;
            }
        )") == 42);

    check("long arithmetic",
        compile_and_run(R"(
            int main() {
                long a = 20;
                long b = 22;
                return a + b;
            }
        )") == 42);

    check("long assign from int",
        compile_and_run(R"(
            int main() {
                int a = 10;
                long b = a;
                return b;
            }
        )") == 10);

    check("int assign from long",
        compile_and_run(R"(
            int main() {
                long a = 42;
                int b = a;
                return b;
            }
        )") == 42);

    check("long in function parameter",
        compile_and_run(R"(
            long add(long a, long b) {
                return a + b;
            }

            int main() {
                return add(20, 22);
            }
        )") == 42);

    check("long sizeof",
        compile_and_run(R"(
            int main() {
                return sizeof(long);
            }
        )") == 4);

    check("long comparison",
        compile_and_run(R"(
            int main() {
                long a = 10;
                long b = 20;
                if (a < b) {
                    return 1;
                }
                return 0;
            }
        )") == 1);

    check("long global",
        compile_and_run(R"(
            long value = 42;

            int main() {
                return value;
            }
        )") == 42);

    check("long array",
        compile_and_run(R"(
            int main() {
                long arr[3];
                arr[0] = 10;
                arr[1] = 20;
                arr[2] = 30;
                return arr[0] + arr[1] + arr[2];
            }
        )") == 60);

    cleanup_test_dir();

    return 0;
}