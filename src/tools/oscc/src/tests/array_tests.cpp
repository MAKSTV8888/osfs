#include "test_helpers.h"

using namespace test;

int run_array_tests() {
    std::cout << "\n=== Array Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // ---- Arrays ----
    std::cout << "\n-- Arrays --\n";

    check("array write and read",
        compile_and_run(R"(
            int main() {
                int arr[4];
                arr[0] = 10;
                arr[1] = 20;
                arr[2] = 30;
                arr[3] = 40;
                return arr[2];
            }
        )") == 30);

    check("array sum",
        compile_and_run(R"(
            int main() {
                int arr[5];
                int i = 0;
                int sum = 0;

                while (i < 5) {
                    arr[i] = i + 1;
                    i = i + 1;
                }

                i = 0;

                while (i < 5) {
                    sum = sum + arr[i];
                    i = i + 1;
                }

                return sum;
            }
        )") == 15);

    check("char array",
        compile_and_run(R"(
            int main() {
                char arr[3];
                arr[0] = 'A';
                arr[1] = 'B';
                arr[2] = 'C';
                return arr[1];
            }
        )") == 66);

    check("array overwrite",
        compile_and_run(R"(
            int main() {
                int arr[2];
                arr[0] = 1;
                arr[0] = 7;
                return arr[0];
            }
        )") == 7);

    check("array expression index",
        compile_and_run(R"(
            int main() {
                int arr[4];
                int i = 1;
                arr[i + 1] = 99;
                return arr[2];
            }
        )") == 99);

    check("array pass to function",
        compile_and_run(R"(
            int sum(int* arr, int len) {
                int total = 0;
                int i = 0;
                while (i < len) {
                    total = total + arr[i];
                    i = i + 1;
                }
                return total;
            }

            int main() {
                int arr[3];
                arr[0] = 10;
                arr[1] = 20;
                arr[2] = 30;
                return sum(arr, 3);
            }
        )") == 60);

    check("array modify via pointer",
        compile_and_run(R"(
            void fill(int* arr, int len, int val) {
                int i = 0;
                while (i < len) {
                    arr[i] = val;
                    i = i + 1;
                }
            }

            int main() {
                int arr[3];
                fill(arr, 3, 7);
                return arr[0] + arr[1] + arr[2];
            }
        )") == 21);

    check("string and array together",
        [&]() {
            auto code = compile_and_run(R"(
                int main() {
                    int arr[4];
                    arr[0] = 10;
                    arr[1] = 20;
                    __syscall(1, "hello");
                    return arr[0] + arr[1];
                }
            )");
            return code == 30 && get_output() == "hello";
        }());

    // ---- Mixed stress ----
    std::cout << "\n-- Mixed stress --\n";

    check("array in loop with string",
        [&]() {
            auto code = compile_and_run(R"(
                int main() {
                    int arr[5];
                    int i = 0;
                    while (i < 5) {
                        arr[i] = i * 10;
                        i++;
                    }
                    __syscall(1, "done");
                    return arr[3] + arr[4];
                }
            )");
            return code == 70 && get_output() == "done";
        }());

    check("nested function with array and string",
        [&]() {
            auto code = compile_and_run(R"(
                int sum(int* a, int n) {
                    int total = 0;
                    int i = 0;
                    while (i < n) {
                        total += a[i];
                        i++;
                    }
                    return total;
                }

                int main() {
                    int arr[4];
                    arr[0] = 1;
                    arr[1] = 2;
                    arr[2] = 3;
                    arr[3] = 4;
                    int s = sum(arr, 4);
                    __syscall(1, "total");
                    return s;
                }
            )");
            return code == 10 && get_output() == "total";
        }());

    check("char array manual string",
        compile_and_run(R"(
            int main() {
                char buf[4];
                buf[0] = 'X';
                buf[1] = 'Y';
                buf[2] = 'Z';
                buf[3] = 0;
                return buf[0] + buf[1] + buf[2];
            }
        )") == 'X' + 'Y' + 'Z');

    check("compound assign in array",
        compile_and_run(R"(
            int main() {
                int arr[3];
                arr[0] = 10;
                arr[1] = 20;
                arr[2] = 30;
                arr[0] += arr[1];
                arr[2] -= 5;
                return arr[0] + arr[2];
            }
        )") == 55);

    check("increment in array index",
        compile_and_run(R"(
            int main() {
                int arr[4];
                arr[0] = 100;
                arr[1] = 200;
                arr[2] = 300;
                arr[3] = 400;
                int i = 1;
                return arr[i++] + arr[i];
            }
        )") == 500);

    check("do while with array",
        compile_and_run(R"(
            int main() {
                int arr[5];
                int i = 0;
                do {
                    arr[i] = i * i;
                    i++;
                } while (i < 5);
                return arr[4];
            }
        )") == 16);

    cleanup_test_dir();

    return 0;
}