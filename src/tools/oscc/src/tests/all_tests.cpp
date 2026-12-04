#include "test_helpers.h"

using namespace test;

extern int run_basic_tests();
extern int run_comparisons_tests();
extern int run_loop_tests();
extern int run_function_tests();
extern int run_global_tests();
extern int run_string_tests();
extern int run_array_tests();
extern int run_pointer_tests();
extern int run_type_tests();
extern int run_struct_tests();
extern int run_enum_tests();
extern int run_control_tests();
extern int run_preprocessor_tests();
extern int run_parser_tests();
extern int run_extern_tests();
extern int run_linker_tests();
extern int run_function_pointer_tests();
extern int run_long_tests();

extern int run_speed_tests();

int run_all_tests(bool run_benchmarks) {
    // Preserve the last test name in CI logs even if the process terminates.
    std::cout << std::unitbuf;
    run_basic_tests();
    run_comparisons_tests();
    run_loop_tests();
    run_function_tests();
    run_global_tests();
    run_string_tests();
    run_array_tests();
    run_pointer_tests();
    run_type_tests();
    run_struct_tests();
    run_enum_tests();
    run_control_tests();
    run_preprocessor_tests();
    run_parser_tests();
    run_extern_tests();
    run_linker_tests();
    run_function_pointer_tests();
    run_long_tests();

    if (run_benchmarks) {
        if (run_speed_tests() != 0) {
            ++failed();
        }
    }

    // ---- Summary ----
    std::cout << "\n=========================\n";
    std::cout << "  Passed: " << passed() << "\n";
    std::cout << "  Failed: " << failed() << "\n";
    std::cout << "=========================\n\n";

    return (failed() == 0) ? 0 : 1;
}