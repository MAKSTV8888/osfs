#include "test_helpers.h"

using namespace test;

int run_comparisons_tests() {
    std::cout << "\n=== Comparisons Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // ---- Comparisons ----
    std::cout << "\n-- Comparisons --\n";

    check("eq true",
        compile_and_run("int main() { return 5 == 5; }") == 1);

    check("eq false",
        compile_and_run("int main() { return 5 == 3; }") == 0);

    check("neq true",
        compile_and_run("int main() { return 5 != 3; }") == 1);

    check("neq false",
        compile_and_run("int main() { return 5 != 5; }") == 0);

    check("lt true",
        compile_and_run("int main() { return 3 < 5; }") == 1);

    check("lt false",
        compile_and_run("int main() { return 5 < 3; }") == 0);

    check("gt true",
        compile_and_run("int main() { return 5 > 3; }") == 1);

    check("gt false",
        compile_and_run("int main() { return 3 > 5; }") == 0);

    check("lte true",
        compile_and_run("int main() { return 3 <= 3; }") == 1);

    check("gte true",
        compile_and_run("int main() { return 5 >= 5; }") == 1);

    // ---- Logic ----
    std::cout << "\n-- Logic --\n";

    check("and true",
        compile_and_run("int main() { return 1 && 1; }") == 1);

    check("and false",
        compile_and_run("int main() { return 1 && 0; }") == 0);

    check("or true",
        compile_and_run("int main() { return 0 || 1; }") == 1);

    check("or false",
        compile_and_run("int main() { return 0 || 0; }") == 0);

    check("not true",
        compile_and_run("int main() { return !0; }") == 1);

    check("not false",
        compile_and_run("int main() { return !1; }") == 0);

    cleanup_test_dir();

    return 0;
}