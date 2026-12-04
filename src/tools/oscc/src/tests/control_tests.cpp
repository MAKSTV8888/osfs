#include "test_helpers.h"

using namespace test;

int run_control_tests() {
    std::cout << "\n=== Control Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    check("comma sequences expressions without consuming argument separators", compile_and_run(R"(
        int add(int a, int b) { return a + b; }
        int main() { int x = 0; int y = (x = 1, x + 1); return add(y, 40); }
    )") == 42);
    check("comma expression works in for update", compile_and_run(R"(
        int main() { int i = 0; int x = 0; for (; i < 3; i++, x += 14) { } return x; }
    )") == 42);

    check("switch falls through and default retains source order", compile_and_run(R"(
        int main() { int x = 0; switch (1) {
            case 1: x += 10;
            default: x += 20;
            case 2: x += 12; break;
        } return x; }
    )") == 42);
    check("switch default can fall through to following cases", compile_and_run(R"(
        int main() { int x = 0; switch (9) { case 1: x = 1; break;
            default: x = 20; case 2: x += 22; break; } return x; }
    )") == 42);
    check("switch dispatch uses 64-bit value", compile_and_run(R"(
        int main() { long long x = 4294967296; switch (x) {
            case 0: return 1; case 4294967296: return 42; default: return 2; } }
    )") == 42);
    check("continue in switch targets enclosing loop", compile_and_run(R"(
        int main() { int x = 0; for (int i = 0; i < 3; i++) {
            switch (i) { case 1: continue; default: x += 21; } } return x; }
    )") == 42);
    check("continue in switch without loop is rejected", compile_and_run(R"(
        int main() { switch (1) { case 1: continue; } return 0; }
    )").status == RunStatus::SemanticError);
    check("switch rejects duplicate constant cases", compile_and_run(R"(
        int main() { switch (1) { case 1 + 1: break; case 2: break; } return 0; }
    )").status == RunStatus::SemanticError);
    check("switch evaluates condition once", compile_and_run(R"(
        int main() { int x = 0; switch (++x) { case 1: x += 41; break; } return x; }
    )") == 42);
    check("switch cases share block scope but do not escape", compile_and_run(R"(
        int main() { int x = 42; switch (1) { case 1: int x = 1; x++; break;
            default: x = 2; } return x; }
    )") == 42);
    check("switch duplicate cases after condition conversion rejected", compile_and_run(R"(
        int main() { int x = 0; switch (x) { case 0: break; case 4294967296: break; } return 0; }
    )").status == RunStatus::SemanticError);
    check("switch rejects nonconstant case", compile_and_run(R"(
        int main() { int x = 1; switch (x) { case x: break; } return 0; }
    )").status == RunStatus::ParseError);

    check("switch dispatches into nested blocks", compile_and_run(R"(
        int main() { int x = 0; switch (2) { x = 1; { case 2: x += 40; } x += 2; } return x; }
    )") == 42);
    check("switch dispatch skips branch condition before nested case", compile_and_run(R"(
        int main() { int x = 0; switch (1) { if (++x) { case 1: x += 10; } x += 32; } return x; }
    )") == 42);
    check("switch dispatch into loop then evaluates loop condition", compile_and_run(R"(
        int main() { int x = 0; switch (1) { while (x < 20) { case 1: x += 14; } x += 14; } return x; }
    )") == 42);
    check("switch break in nested loop targets the loop", compile_and_run(R"(
        int main() { int x = 0; switch (1) { while (1) { case 1: x = 20; break; } x += 22; } return x; }
    )") == 42);
    check("nested switch owns its own cases", compile_and_run(R"(
        int main() { int x = 0; switch (1) { case 1: switch (2) { case 2: x = 20; break;
            default: x = 1; } x += 22; break; case 2: x = 2; } return x; }
    )") == 42);
    check("nested default dispatches into else branch", compile_and_run(R"(
        int main() { int x = 0; switch (9) { if (1) x = 1; else { default: x = 42; } } return x; }
    )") == 42);
    check("switch body need not be a block", compile_and_run(R"(
        int main() { int x = 0; switch (1) case 1: x = 42; return x; }
    )") == 42);
    check("stacked case labels dispatch to same statement", compile_and_run(R"(
        int main() { switch (2) { case 1: case 2: return 42; } return 0; }
    )") == 42);
    check("duplicate cases across nested blocks are rejected", compile_and_run(R"(
        int main() { switch (1) { case 1: ; { case 1: ; } } return 0; }
    )").status == RunStatus::SemanticError);
    check("duplicate defaults across nested blocks are rejected", compile_and_run(R"(
        int main() { switch (1) { default: ; if (1) { default: ; } } return 0; }
    )").status == RunStatus::SemanticError);
    check("case outside switch is rejected", compile_and_run(R"(
        int main() { case 1: return 42; }
    )").status == RunStatus::SemanticError);
    check("default outside switch is rejected", compile_and_run(R"(
        int main() { default: return 42; }
    )").status == RunStatus::SemanticError);
    check("case labels inside ordinary labels remain dispatchable", compile_and_run(R"(
        int main() { int x = 0; switch (1) { marker: case 1: x = 42; } return x; }
    )") == 42);

    check("compound scalar literal value address and assignment", compile_and_run(R"(
        int main() { int *p = &(int){20}; (int){1} = 2; return *p + (int){22}; }
    )") == 42);
    check("sizeof scalar compound literal in constant expressions", compile_and_run(R"(
        static_assert(sizeof (int){3} == 4); static_assert(sizeof (long long){3} == 8);
        static_assert(sizeof &(int){3} == 8);
        int main() { static_assert(sizeof (int){1 / 0} == 4);
            int a[sizeof (short){2}]; return sizeof(a) == 8 ? 42 : 0; }
    )") == 42);
    check("file-scope compound initializer in ICE requires a constant", compile_and_run(R"(
        static_assert(sizeof (int){1 / 0} == 4); int main() { return 0; }
    )").status == RunStatus::ParseError);
    check("sizeof ICE rejects invalid compound scalar initializer", compile_and_run(R"(
        static_assert(sizeof (int){"text"} == 4); int main() { return 0; }
    )").status == RunStatus::ParseError);
    check("compound scalar literal permits compound update", compile_and_run(R"(
        int main() { return ((int){2} += 40); }
    )") == 42);
    check("void compound literal is rejected", compile_and_run(R"(
        int main() { (void){0}; return 0; }
    )").status == RunStatus::SemanticError);
    check("const scalar compound literal is not assignable", compile_and_run(R"(
        int main() { (const int){1} = 2; return 0; }
    )").status == RunStatus::SemanticError);
    check("compound scalar rejects excess initializer entries", compile_and_run(R"(
        int main() { return (int){1, 2}; }
    )").status == RunStatus::SemanticError);
    check("compound literal pointer qualifier is preserved", compile_and_run(R"(
        int main() { const int *p = &(const int){42}; return *p; }
    )") == 42);
    check("sizeof compound literal is unevaluated in static initializer", compile_and_run(R"(
        int main() { int x = 0; static int n = sizeof (int){++x};
            return x == 0 && n == 4 ? 42 : 0; }
    )") == 42);
    check("compound literal in static local initializer rejected", compile_and_run(R"(
        int main() { static int *p = (int[]){42}; return *p; }
    )").status == RunStatus::SemanticError);
    check("goto supports forward backward and block exits", compile_and_run(R"(
        int main() { int x = 0; goto check; repeat: x += 7; check:
            if (x < 42) goto repeat; { goto done; } done: return x; }
    )") == 42);
    check("unknown goto label is rejected", compile_and_run(R"(
        int main() { goto missing; return 0; }
    )").status == RunStatus::SemanticError);
    check("duplicate labels are rejected", compile_and_run(R"(
        int main() { again: ; again: return 0; }
    )").status == RunStatus::SemanticError);
    check("labels are local to functions", compile_and_run(R"(
        int f() { done: return 20; } int main() { done: return f() + 22; }
    )") == 42);

    check("C11 keyword aliases use existing bool and constant rules", compile_and_run(R"(
        _Static_assert(_Alignof(int) == 4, "int alignment");
        _Static_assert(sizeof(_Bool) == 1, "boolean size");
        struct P { _Static_assert(_Alignof(char) == 1, "char alignment"); _Bool value; };
        int main(void) { _Bool x = 42; struct P p = { 3 }; _Static_assert(sizeof(x) == 1, "size");
            return x == 1 && p.value == 1 ? 42 : 0; }
    )") == 42);
    check("C11 static assertion rejects false condition", compile_and_run(R"(
        _Static_assert(_Alignof(int) == 3, "wrong alignment"); int main() { return 0; }
    )").status == RunStatus::ParseError);
    check("alignof uses LLP64 scalar alignment", compile_and_run(R"(
        int main() { return alignof(char) + alignof(short) + alignof(long) +
            alignof(long long) + alignof(int*) + alignof(double) + 11; }
    )") == 42);
    check("alignof uses aggregate layout", compile_and_run(R"(
        struct S { char c; long long n; };
        int main() { return alignof(struct S) + 34; }
    )") == 42);
    check("alignof void is rejected", compile_and_run(R"(
        int main() { return alignof(void); }
    )").status == RunStatus::SemanticError);
    check("alignof incomplete aggregate is rejected", compile_and_run(R"(
        int main() { return alignof(struct Missing); }
    )").status == RunStatus::SemanticError);

    check("typed constant expressions in arrays enum designators and static assertions", compile_and_run(R"(
        enum E { A = 1 << 2, B = A + 1 };
        static_assert((1u < -1), "unsigned conversion");
        static_assert(sizeof(long) == 4 && alignof(long long) == 8);
        struct S { int a[B - 2]; };
        int main() { int a[2 + B] = { [A + 1] = 42 }; static_assert(B == 5);
            return a[5] + sizeof(struct S) - 12; }
    )") == 42);
    check("sizeof accepts unparenthesized unary expressions", compile_and_run(R"(
        int main() { int a[3]; int x = 0; int *p = &x;
            return sizeof a == 12 && sizeof *p == 4 && sizeof x++ == 4 && x == 0 &&
                sizeof sizeof x == 8 && sizeof x + 2 == 6 ? 42 : 0; }
    )") == 42);
    check("sizeof unary expressions work in constant contexts", compile_and_run(R"(
        int a[3]; static_assert(sizeof a == 12); static_assert(sizeof *(&a[0]) == 4);
        static_assert(sizeof *(&a) == 12); static_assert(sizeof &a == 8);
        int main() { return 42; }
    )") == 42);
    check("sizeof ICE rejects address of a non-lvalue", compile_and_run(R"(
        static_assert(sizeof &(1 + 2) == 8); int main() { return 42; }
    )").status == RunStatus::ParseError);
    check("sizeof expression in integer constant contexts", compile_and_run(R"(
        int global[3];
        static_assert(sizeof(global) == 12);
        static_assert(sizeof(1 / 0) == 4);
        static_assert(sizeof("hello") == 6);
        int f(int parameter) { int values[3]; static_assert(sizeof(parameter) == 4);
            static_assert(sizeof(values) == 12 && sizeof(values[0]) == 4);
            static_assert(sizeof((0, values)) == sizeof(int*));
            int result[sizeof(values[0]) / 2]; result[1] = 42; return result[1]; }
        int main() { return f(1); }
    )") == 42);
    check("sizeof ICE checks unknown nested operands", compile_and_run(R"(
        static_assert(sizeof(sizeof(missing)) == 8); int main() { return 0; }
    )").status == RunStatus::ParseError);
    check("sizeof ICE respects shadowed object types", compile_and_run(R"(
        int n; int main() { static_assert(sizeof(n) == 4); { long long n;
            static_assert(sizeof(n) == 8); } static_assert(sizeof(n) == 4); return 42; }
    )") == 42);
    check("constant expression short circuit and conditional types", compile_and_run(R"(
        static_assert((1 || (1 / 0)) && (0 ? (1 / 0) : 1));
        static_assert((1 ? -1 : 1u) > 0);
        static_assert((unsigned char)257 == 1);
        static_assert(0xffffffffu + 1u == 0);
        int main() { return 42; }
    )") == 42);
    check("signed integer constant overflow rejected", compile_and_run(R"(
        static_assert(2147483647 + 1); int main() { return 0; }
    )").status == RunStatus::ParseError);
    check("invalid constant shift rejected", compile_and_run(R"(
        int main() { int a[1 << 32]; return 0; }
    )").status == RunStatus::ParseError);
    check("constant division by zero rejected", compile_and_run(R"(
        static_assert(1 / 0); int main() { return 0; }
    )").status == RunStatus::ParseError);
    check("static assertions in aggregate declarations", compile_and_run(R"(
        struct S { static_assert(sizeof(int) == 4); int n; };
        union U { static_assert(alignof(long long) == 8); int n; };
        int main() { return sizeof(struct S) + sizeof(union U) + 34; }
    )") == 42);
    check("false aggregate static assertion rejected", compile_and_run(R"(
        struct S { static_assert(0, "false"); int n; }; int main() { return 0; }
    )").status == RunStatus::ParseError);
    check("failed static assertion rejected", compile_and_run(R"(
        static_assert(0, "failure"); int main() { return 0; }
    )").status == RunStatus::ParseError);
    check("shadowed enum is not a constant expression", compile_and_run(R"(
        enum E { N = 2 }; int main() { int N = 3; int a[N]; return 0; }
    )").status == RunStatus::ParseError);
    check("parameter shadowing enum is not a constant expression", compile_and_run(R"(
        enum E { N = 2 }; int f(int N) { int a[N]; return 0; }
        int main() { return f(2); }
    )").status == RunStatus::ParseError);
    check("typedef shadowing enum is not a constant expression", compile_and_run(R"(
        enum E { N = 2 }; int main() { typedef int N; static_assert(N); return 0; }
    )").status == RunStatus::ParseError);
    check("enum constant visible again after shadowing scope", compile_and_run(R"(
        enum E { N = 2 }; int main() { { int N = 3; } static_assert(N == 2); return 42; }
    )") == 42);
    check("switch unsigned 64-bit case", compile_and_run(R"(
        int main() { unsigned long long n = 0xffffffffffffffffULL;
            switch (n) { case 0xffffffffffffffffULL: return 42; default: return 0; } }
    )") == 42);
    check("switch signed case sign extends for wide condition", compile_and_run(R"(
        int main() { long long n = -1; switch (n) { case -1: return 42; default: return 0; } }
    )") == 42);

    check("block typedefs shadow and restore outer aliases", compile_and_run(R"(
        typedef int T; int main() { T x = 40; { typedef char T; T y = 2; x += y; }
            { int T = 1; T = T + 1; x += T; } T y = -2; return x + y; }
    )") == 42);
    check("block typedef does not escape", compile_and_run(R"(
        int main() { { typedef int T; T x = 1; } T y = 2; return 0; }
    )").status == RunStatus::ParseError);
    check("typedef and variable conflict in same scope", compile_and_run(R"(
        int main() { typedef int T; int T = 1; return 0; }
    )").status == RunStatus::ParseError);
    check("forward aggregate declarations and pointers", compile_and_run(R"(
        struct Node; union Choice; struct Node { struct Node* next; int value; };
        union Choice { struct Node* ptr; int n; };
        int main() { struct Node n; union Choice c; n.value = 42; c.ptr = &n; return c.ptr->value; }
    )") == 42);
    check("pointer to never-completed aggregate is allowed", compile_and_run(R"(
        struct Opaque; int f(struct Opaque* p) { return p == 0; }
        int main() { return f(0) + 41; }
    )") == 42);
    check("object of never-completed aggregate is rejected", compile_and_run(R"(
        struct Opaque; int main() { struct Opaque value; return 0; }
    )").status == RunStatus::SemanticError);

    check("goto may reach function end after an earlier return", compile_and_run(R"(
        void f() { goto end; return; end: ; } int main() { f(); return 42; }
    )") == 42);
    check("unmatched switch may reach function end after a return", compile_and_run(R"(
        void f(int x) { switch (x) { case 1: return; } } int main() { f(2); return 42; }
    )") == 42);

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