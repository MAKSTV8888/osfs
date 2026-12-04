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

    check("inferred outer array bound with flat scalar initializers", compile_and_run(R"(
        int main() { int a[][2] = {10, 20, 12};
            return (sizeof(a) == 16) + a[0][0] + a[0][1] + a[1][0] - 1; }
    )") == 42);
    check("inferred outer array bound with flat designator", compile_and_run(R"(
        int main() { int a[][2] = {[2] = 20, 22};
            return (sizeof(a) == 24) + a[2][0] + a[2][1] - 1; }
    )") == 42);
    check("inferred multidimensional size follows nested designator", compile_and_run(R"(
        int main() { int a[][2] = { [1][1] = 20, 22 };
            return (sizeof(a) == 24) + a[1][1] + a[2][0] - 1; }
    )") == 42);
    check("inferred three-dimensional size follows nested continuation", compile_and_run(R"(
        int main() { int a[][2][2] = { [0][1][1] = 20, 22 };
            return (sizeof(a) == 32) + a[0][1][1] + a[1][0][0] - 1; }
    )") == 42);
    check("inferred array of character pointers has one element", compile_and_run(R"(
        int main() { char* a[] = { "text" }; return sizeof(a) == 8 && a[0][0] == 't' ? 42 : 0; }
    )") == 42);
    check("inferred array of strings counts outer elements", compile_and_run(R"(
        int main() { char a[][4] = { "hi" }; return sizeof(a) == 4 && a[0][1] == 'i' ? 42 : 0; }
    )") == 42);
    check("inferred multidimensional array mixes flat and inner braces", compile_and_run(R"(
        int main() { int a[][2][2] = { 10, 20, {12, 0}, 1 };
            return sizeof(a) == 32 ? a[0][0][0] + a[0][0][1] + a[0][1][0] : 0; }
    )") == 42);
    check("inferred array of nested strings counts inner arrays", compile_and_run(R"(
        int main() { char a[][2][4] = { "a", "b", "c" };
            return sizeof(a) == 16 && a[0][1][0] == 'b' && a[1][0][0] == 'c' ? 42 : 0; }
    )") == 42);
    check("inferred multidimensional pointer array treats string as pointer", compile_and_run(R"(
        int main() { char *a[][2] = { "a", "b", "c" };
            return sizeof(a) == 32 && a[0][1][0] == 'b' && a[1][0][0] == 'c' ? 42 : 0; }
    )") == 42);
    check("inferred multidimensional array with nested designated string", compile_and_run(R"(
        int main() { char a[][2][4] = { [0][1] = "x", "y" };
            return sizeof(a) == 16 && a[0][1][0] == 'x' && a[1][0][0] == 'y' ? 42 : 0; }
    )") == 42);
    check("inferred aggregate array supports explicit element braces", compile_and_run(R"(
        struct P { int x; int y; }; int main() { struct P a[] = {{10, 20}, {12, 0}};
            return sizeof(a) == 16 ? a[0].x + a[0].y + a[1].x : 0; }
    )") == 42);
    check("inferred simple struct array supports brace elision", compile_and_run(R"(
        struct P { int x; int y; }; int main() { struct P a[] = {10, 20, 12, 0};
            return sizeof(a) == 16 ? a[0].x + a[0].y + a[1].x : 0; }
    )") == 42);
    check("inferred simple struct array follows field designator", compile_and_run(R"(
        struct P { int x; int y; }; int main() { struct P a[] = {[0].x = 10, 20, 12, 0};
            return sizeof(a) == 16 ? a[0].x + a[0].y + a[1].x : 0; }
    )") == 42);
    check("inferred struct continuation crosses every field boundary", [] {
        for (int index = 0; index < 3; ++index) {
            for (int member = 0; member < 3; ++member) {
                const int first = index * 3 + member;
                const int length = (first + 3 + 2) / 3;
                std::string code = "struct P { int a; int b; int c; }; int main() { struct P v[] = {[" +
                    std::to_string(index) + "]." + std::string(1, "abc"[member]) + " = 10, 12, 20}; return sizeof(v) == " +
                    std::to_string(length * 12);
                for (int j = 0; j < 3; ++j) {
                    code += " && v[" + std::to_string((first + j) / 3) + "]." +
                        std::string(1, "abc"[(first + j) % 3]) + " == " + std::to_string(j == 0 ? 10 : j == 1 ? 12 : 20);
                }
                code += " ? 42 : 0; }";
                if (compile_and_run(code) != 42) return false;
            }
        }
        return true;
    }());
    check("inferred simple struct array preserves high watermark", compile_and_run(R"(
        struct P { int x; int y; }; int main() { struct P a[] = {[2].y = 1, [0].x = 20, 22};
            return sizeof(a) == 24 && a[2].y == 1 ? a[0].x + a[0].y : 0; }
    )") == 42);
    check("inferred simple struct array accepts aggregate expression", compile_and_run(R"(
        struct P { int x; int y; }; int main() { struct P p = {20, 22}; struct P a[] = {p};
            return sizeof(a) == 8 ? a[0].x + a[0].y : 0; }
    )") == 42);
    check("inferred union array follows alternate member designator", compile_and_run(R"(
        union U { int x; int y; }; int main() { union U a[] = {[1].y = 20, 22};
            return sizeof(a) == 12 ? a[1].y + a[2].x : 0; }
    )") == 42);
    check("inferred struct array with strings and scalar braces", compile_and_run(R"(
        struct P { char *s; int n; }; int main() { struct P a[] = { "a", {20}, "b", 22 };
            static_assert(sizeof(a) == 32);
            return a[0].s[0] == 'a' && a[1].s[0] == 'b' ? a[0].n + a[1].n : 0; }
    )") == 42);
    check("inferred struct array skips unnamed bit fields", compile_and_run(R"(
        struct P { unsigned int x:4; unsigned int :3; unsigned int y:4; };
        int main() { struct P a[] = {[0].y = 8, 4, 5};
            return sizeof(a) == 8 ? a[0].y + a[1].x + a[1].y + 25 : 0; }
    )") == 42);
    check("inferred struct array preserves initializer effects", compile_and_run(R"(
        struct P { int x; int y; }; int n; int next() { n = n + 1; return n; }
        int main() { struct P a[] = {{next(), next()}, {next(), next()}};
            return sizeof(a) == 16 && n == 4 && a[0].x == 1 && a[1].y == 4 ? 42 : 0; }
    )") == 42);
    check("inferred struct array supports scalar function calls", compile_and_run(R"(
        struct P { int x; int y; }; int f() { return 20; }
        int main() { struct P a[] = {f(), 22}; return sizeof(a) == 8 ? a[0].x + a[0].y : 0; }
    )") == 42);
    check("inferred struct array supports function pointer calls", compile_and_run(R"(
        struct P { int x; int y; }; int f() { return 20; }
        int main() { int (*p)() = f; struct P a[] = {p(), 22};
            return sizeof(a) == 8 ? a[0].x + a[0].y : 0; }
    )") == 42);
    check("inferred struct array supports aggregate function results", compile_and_run(R"(
        struct P { int x; int y; }; struct P make() { struct P p = {20, 22}; return p; }
        int main() { struct P a[] = {make()}; return sizeof(a) == 8 ? a[0].x + a[0].y : 0; }
    )") == 42);
    check("inferred struct array rejects unresolved expression type", compile_and_run(R"(
        struct P { int x; int y; }; int main() { struct P a[] = {missing(), 2}; return sizeof(a); }
    )").status == RunStatus::ParseError);
    check("inferred struct with array field supports brace elision", compile_and_run(R"(
        struct P { int x[2]; int y; }; int main() { struct P a[] = {10, 20, 12};
            return sizeof(a) == 12 ? a[0].x[0] + a[0].x[1] + a[0].y : 0; }
    )") == 42);
    check("inferred aggregate field continuations cover each scalar position", [] {
        for (int outer = 0; outer < 3; ++outer) {
            for (int field = 0; field < 3; ++field) {
                const int start = outer * 3 + field;
                const int length = (start + 5) / 3;
                const std::string target = field < 2 ? "x[" + std::to_string(field) + "]" : "y";
                std::string code = "struct P { int x[2]; int y; }; int main() { struct P a[] = {[" +
                    std::to_string(outer) + "]." + target + " = 10, 12, 20}; return sizeof(a) == " +
                    std::to_string(length * 12);
                for (int i = 0; i < 3; ++i) {
                    const int position = start + i;
                    code += " && a[" + std::to_string(position / 3) + "]." +
                        (position % 3 == 2 ? "y" : "x[" + std::to_string(position % 3) + "]") +
                        " == " + std::to_string(i == 0 ? 10 : i == 1 ? 12 : 20);
                }
                code += " ? 42 : 0; }";
                if (compile_and_run(code) != 42) return false;
            }
        }
        return true;
    }());
    check("inferred nested struct continues through field and outer boundaries", compile_and_run(R"(
        struct Q { int x; int y; }; struct P { int a; struct Q q; int z; };
        int main() { struct P p[] = {[0].q.y = 10, 20, 12};
            return sizeof(p) == 32 ? p[0].q.y + p[0].z + p[1].a : 0; }
    )") == 42);
    check("inferred struct field array nested index continues into next field", compile_and_run(R"(
        struct P { int x[2]; int y; }; int main() { struct P a[] = {[0].x[1] = 20, 22, 1};
            return sizeof(a) == 24 ? a[0].x[1] + a[0].y : 0; }
    )") == 42);
    check("inferred struct bounds preserve earlier high nested designator", compile_and_run(R"(
        struct P { int x[2]; int y; }; int main() { struct P a[] = {[3].x[1] = 1, [0].y = 20, 22};
            return sizeof(a) == 48 && a[3].x[1] == 1 ? a[0].y + a[1].x[0] : 0; }
    )") == 42);
    check("inferred struct array mixes flat and braced member arrays", compile_and_run(R"(
        struct P { int a; int x[2]; int y; }; int main() { struct P a[] = {10, {20, 12}, 0, 1};
            return sizeof(a) == 32 ? a[0].a + a[0].x[0] + a[0].x[1] : 0; }
    )") == 42);
    check("inferred struct array accepts strings for character fields", compile_and_run(R"(
        struct P { char text[4]; int x; }; int main() { struct P a[] = {"hi", 20, "ok", 22};
            return sizeof(a) == 16 && a[0].text[1] == 'i' && a[1].text[1] == 'k' ? a[0].x + a[1].x : 0; }
    )") == 42);
    check("inferred struct field designated string continues", compile_and_run(R"(
        struct P { char text[4]; int x; }; int main() { struct P a[] = {[0].text = "hi", 20, "ok", 22};
            return sizeof(a) == 16 && a[1].text[1] == 'k' ? a[0].x + a[1].x : 0; }
    )") == 42);
    check("inferred array of nested aggregates accepts whole member expression", compile_and_run(R"(
        struct Q { int x; int y; }; struct P { int a; struct Q q; int z; };
        int main() { struct Q q = {20, 12}; struct P p[] = {10, q, 0};
            return sizeof(p) == 16 ? p[0].a + p[0].q.x + p[0].q.y : 0; }
    )") == 42);
    check("inferred nested arrays consume aggregate expressions by object", compile_and_run(R"(
        struct Q { int x; int y; }; struct P { struct Q q[2]; int z; };
        int main() { struct Q q = {10, 20}; struct P p[] = {q, {12, 0}, 0};
            return sizeof(p) == 20 ? p[0].q[0].x + p[0].q[0].y + p[0].q[1].x : 0; }
    )") == 42);
    check("inferred struct with scalar union supports alternate designator", compile_and_run(R"(
        union U { int a; int b; }; struct P { union U u; int x[2]; };
        int main() { struct P p[] = {[0].u.b = 20, 22, 0};
            return sizeof(p) == 12 ? p[0].u.b + p[0].x[0] : 0; }
    )") == 42);
    check("nested braced designator advances past selected member", compile_and_run(R"(
        struct Q { int x; int y; }; struct P { int a; struct Q q; int z; };
        int main() { struct P p[] = {[0].q = {20, 12}, 10, 1};
            return sizeof(p) == 32 ? p[0].q.x + p[0].q.y + p[0].z : 0; }
    )") == 42);
    check("inferred multidimensional aggregate array follows nested designator", compile_and_run(R"(
        struct P { int x[2]; int y; }; int main() { struct P a[][2] = {[0][1].x[1] = 20, 22, 1};
            return sizeof(a) == 48 ? a[0][1].x[1] + a[0][1].y : 0; }
    )") == 42);
    check("compound array of nested structs infers boundary", compile_and_run(R"(
        struct P { int x[2]; int y; }; int main() { struct P *p = (struct P[]){[0].x[1] = 20, 22};
            return p[0].x[1] + p[0].y; }
    )") == 42);
    check("invalid nested aggregate designator is rejected", compile_and_run(R"(
        struct P { int x[2]; int y; }; int main() { struct P a[] = {[0].x[2] = 1}; return 0; }
    )").status == RunStatus::ParseError);
    check("aggregate union with nested alternatives is diagnosed", compile_and_run(R"(
        struct P { int x[2]; }; union U { struct P p; int v; };
        int main() { union U a[] = {[0].p.x[1] = 1, 2}; return sizeof(a); }
    )").status == RunStatus::ParseError);
    check("nested designator continuation fills the current row", compile_and_run(R"(
        int main() { int a[2][2] = { [0][0] = 20, 22 }; return a[0][0] + a[0][1]; }
    )") == 42);
    check("nested designator positions produce expected scalar sequence", [] {
        for (int start = 0; start <= 6; ++start) {
            int expected[9]{};
            expected[start] = 10; expected[start + 1] = 12; expected[start + 2] = 20;
            std::string code = "int main() { int a[3][3] = { [" + std::to_string(start / 3) + "][" +
                std::to_string(start % 3) + "] = 10, 12, 20 }; return (";
            for (int i = 0; i < 9; ++i) {
                if (i) code += " && ";
                code += "a[" + std::to_string(i / 3) + "][" + std::to_string(i % 3) + "] == " +
                    std::to_string(expected[i]);
            }
            code += ") ? 42 : 0; }";
            if (!(compile_and_run(code) == 42)) return false;
        }
        return true;
    }());
    check("inferred array retains highest nested designated element", compile_and_run(R"(
        int main() { int a[][2] = { [2][1] = 1, [0][0] = 20, 22 };
            return sizeof(a) == 24 && a[2][1] == 1 ? a[0][0] + a[0][1] : 0; }
    )") == 42);
    check("repeated nested designators preserve other elements", compile_and_run(R"(
        int main() { int a[2][2] = { [0][0] = 20, [0][1] = 22 };
            return a[0][0] + a[0][1]; }
    )") == 42);
    check("later nested designator overrides earlier element", compile_and_run(R"(
        int main() { int a[2][2] = { [0][0] = 1, [0][1] = 20, [0][0] = 22 };
            return a[0][0] + a[0][1]; }
    )") == 42);
    check("later braced aggregate initializer clears omitted elements", compile_and_run(R"(
        int main() { int a[2][2] = { [0] = {1, 20}, [0] = {42} };
            return a[0][0] + a[0][1]; }
    )") == 42);
    check("nested braced replacement leaves unrelated siblings intact", compile_and_run(R"(
        int main() { int a[2][2][2] = { [0][1][1] = 1, [0][0][0] = 10, [0][1] = {32} };
            return a[0][0][0] + a[0][1][0] + a[0][1][1]; }
    )") == 42);
    check("replacing a string initializer clears old suffix", compile_and_run(R"(
        int main() { char a[1][5] = { [0] = "long", [0] = "x" };
            return a[0][0] == 'x' && a[0][1] == 0 && a[0][3] == 0 ? 42 : 0; }
    )") == 42);
    check("global braced replacement clears omitted elements", compile_and_run(R"(
        int a[2][2] = { [0] = {1, 20}, [0] = {42} };
        int main() { return a[0][0] + a[0][1]; }
    )") == 42);
    check("nested array continuation crosses inner boundaries", compile_and_run(R"(
        int main() { int a[2][2][2] = { [0][0][1] = 10, 11, 21 };
            return a[0][0][1] + a[0][1][0] + a[0][1][1]; }
    )") == 42);
    check("nested array continuation crosses outer boundaries", compile_and_run(R"(
        int main() { int a[2][2] = { [0][1] = 20, 22 }; return a[0][1] + a[1][0]; }
    )") == 42);
    check("nested designator followed by another designator resets cursor", compile_and_run(R"(
        int main() { int a[2][2] = { [0][0] = 1, 20, [1][0] = 22 };
            return a[0][1] + a[1][0]; }
    )") == 42);
    check("invalid nested designator still reports an error", compile_and_run(R"(
        int main() { int a[2][2] = { [0][2] = 20, 22 }; return 0; }
    )").status == RunStatus::SemanticError);
    check("excess elements in scalar braces are rejected", compile_and_run(R"(
        int main() { int a[][2] = { 1, {2, 3} }; return sizeof(a); }
    )").status == RunStatus::SemanticError);

    check("compound array literal supports inferred bounds", compile_and_run(R"(
        int main() { int *p = (int[]){10, 20, 12}; return p[0] + p[1] + p[2]; }
    )") == 42);
    check("compound array literal supports indexing and multidimensional bounds", compile_and_run(R"(
        int main() { return (int[2][2]){{1, 20}, {22, 0}}[0][1] +
            (int[2][2]){{1, 20}, {22, 0}}[1][0]; }
    )") == 42);
    check("sizeof compound literal remains unevaluated", compile_and_run(R"(
        int main() { int x = 0; int size = sizeof (int[]){++x, ++x, ++x};
            return size == 12 && x == 0 && sizeof (int){++x} == 4 && x == 0 ? 42 : 0; }
    )") == 42);
    check("compound literal is reinitialized at same block occurrence", compile_and_run(R"(
        int main() { int *p = nullptr; int *q = nullptr; int n = 0;
            again: q = (int[]){++n}; if (n == 1) { p = q; goto again; }
            return p == q && *p == 2 ? 42 : 0; }
    )") == 42);
    check("compound literal storage is distinct across recursion", compile_and_run(R"(
        int f(int n, int *p) { int *q = (int[]){n}; if (n) return f(n - 1, q) + *q;
            return *p; }
        int main() { return f(2, nullptr) == 4 ? 42 : 0; }
    )") == 42);
    check("compound character array supports string initialization", compile_and_run(R"(
        int main() { char *s = (char[]){"hello"}; return s[0] == 'h' && s[4] == 'o' && !s[5] ? 42 : 0; }
    )") == 42);
    check("compound array of strings and inferred multidimensional size", compile_and_run(R"(
        int main() { char (*p)[4] = (char[][4]){"hi", "ok"};
            return p[0][1] == 'i' && p[1][1] == 'k' &&
                sizeof (char[][4]){"hi", "ok"} == 8 ? 42 : 0; }
    )") == 42);
    check("compound literal address-of preserves array pointer stride", compile_and_run(R"(
        int main() { int (*p)[3] = &(int[3]){10, 20, 12};
            return (*p)[0] + (*p)[1] + (*p)[2]; }
    )") == 42);
    check("array compound literal honors sparse and repeated designators", compile_and_run(R"(
        int main() { int *a = (int[]){[2] = 20, [0] = 1, [0] = 22};
            return a[0] + a[1] + a[2]; }
    )") == 42);
    check("compound literal evaluates initializer once", compile_and_run(R"(
        int main() { int n = 0; int v = (int[]){++n, ++n}[1]; return n == 2 && v == 2 ? 42 : 0; }
    )") == 42);
    check("compound literal array of pointers", compile_and_run(R"(
        int main() { int x = 20; int y = 22; int **p = (int*[]){&x, &y};
            return *p[0] + *p[1]; }
    )") == 42);
    check("compound array is not assignable", compile_and_run(R"(
        int main() { (int[2]){1, 2} = (int[2]){3, 4}; return 0; }
    )").status == RunStatus::SemanticError);
    check("compound array rejects out-of-range designator", compile_and_run(R"(
        int main() { return (int[2]){[2] = 42}[0]; }
    )").status == RunStatus::SemanticError);
    check("compound literal rejects excessive array size", compile_and_run(R"(
        int main() { (int[2147483647]){1}; return 0; }
    )").status == RunStatus::SemanticError);
    check("compound literal rejects zero array bound", compile_and_run(R"(
        int main() { (int[0]){1}; return 0; }
    )").status == RunStatus::ParseError);
    check("incomplete compound array requires an inferable bound", compile_and_run(R"(
        int main() { (int[]){}; return 0; }
    )").status == RunStatus::ParseError);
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