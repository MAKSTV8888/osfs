#include "test_helpers.h"

using namespace test;

int run_array_tests() {
    std::cout << "\n=== Array Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // ---- Arrays ----
    std::cout << "\n-- Arrays --\n";

    check("multidimensional indexing and sizeof", compile_and_run(R"(
        int main(void) {
            int matrix[2][3];
            matrix[1][2] = 42;
            return matrix[1][2] + (sizeof(matrix) == 24) + (sizeof(matrix[0]) == 12);
        }
    )") == 44);

    check("pointer to array stride and indexing", compile_and_run(R"(
        int main(void) {
            int matrix[2][3];
            int (*row)[3] = &matrix[0];
            row[1][2] = 42;
            return matrix[1][2] + ((row + 1) - row);
        }
    )") == 43);

    check("multidimensional parameter adjustment", compile_and_run(R"(
        int value(int a[][3]) { return a[1][2]; }
        int main(void) { int a[2][3]; a[1][2] = 42; return value(a); }
    )") == 42);

    check("inferred bounds, string and zero-filled arrays", compile_and_run(R"(
        int main(void) {
            int numbers[] = {10, 20, 30};
            char name[8] = "OSFS";
            int holes[5] = {[3] = 42};
            return (sizeof(numbers) == 12) + (numbers[2] == 30) +
                   (name[3] == 'S') + (name[7] == 0) + holes[3] + holes[0];
        }
    )") == 46);

    check("nested multidimensional initialization", compile_and_run(R"(
        int main(void) {
            int a[2][3] = {{1, 2}, {3, 4, 5}};
            return a[0][0] + a[0][1] + a[0][2] + a[1][0] + a[1][1] + a[1][2];
        }
    )") == 15);

    check(
        "array initializer overflow rejected",
        compile_and_run(R"(
        int main(void) { int a[2] = {[2] = 1}; return 0; }
    )")
                .status == RunStatus::SemanticError
    );

    check(
        "zero array bound rejected",
        compile_and_run(R"(
        int main(void) { int a[0]; return 0; }
    )")
                .status == RunStatus::ParseError
    );

    check("array type size and element pointer arithmetic", compile_and_run(R"(
        int main(void) {
            int a[2][3];
            int (*p)[3] = &a[1];
            (*p)[2] = 42;
            return a[1][2] + (sizeof(int[2][3]) == 24);
        }
    )") == 43);

    check("inferred designated size and character string braces", compile_and_run(R"(
        int main(void) {
            int a[] = {[3] = 40, 2};
            char s[] = {"OK"};
            return a[3] + a[4] + (sizeof(a) == 20) + (sizeof(s) == 3);
        }
    )") == 44);

    check(
        "incompatible array pointer bound rejected",
        compile_and_run(R"(
        int main(void) { int a[2][3]; int (*p)[2] = &a[0]; return 0; }
    )")
                .status == RunStatus::SemanticError
    );

    check(
        "string exceeding array size rejected",
        compile_and_run(R"(
        int main(void) { char s[2] = "abc"; return 0; }
    )")
                .status == RunStatus::SemanticError
    );

    check("array write and read", compile_and_run(R"(
            int main() {
                int arr[4];
                arr[0] = 10;
                arr[1] = 20;
                arr[2] = 30;
                arr[3] = 40;
                return arr[2];
            }
        )") == 30);

    check("array sum", compile_and_run(R"(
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

    check("char array", compile_and_run(R"(
            int main() {
                char arr[3];
                arr[0] = 'A';
                arr[1] = 'B';
                arr[2] = 'C';
                return arr[1];
            }
        )") == 66);

    check("array overwrite", compile_and_run(R"(
            int main() {
                int arr[2];
                arr[0] = 1;
                arr[0] = 7;
                return arr[0];
            }
        )") == 7);

    check("array expression index", compile_and_run(R"(
            int main() {
                int arr[4];
                int i = 1;
                arr[i + 1] = 99;
                return arr[2];
            }
        )") == 99);

    check("array pass to function", compile_and_run(R"(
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

    check("array modify via pointer", compile_and_run(R"(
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

    check("string and array together", [&]() {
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

    check("array in loop with string", [&]() {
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

    check("nested function with array and string", [&]() {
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

    check("char array manual string", compile_and_run(R"(
            int main() {
                char buf[4];
                buf[0] = 'X';
                buf[1] = 'Y';
                buf[2] = 'Z';
                buf[3] = 0;
                return buf[0] + buf[1] + buf[2];
            }
        )") == 'X' + 'Y' + 'Z');

    check("compound assign in array", compile_and_run(R"(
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

    check("increment in array index", compile_and_run(R"(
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

    check("do while with array", compile_and_run(R"(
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