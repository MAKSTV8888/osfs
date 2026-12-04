#include "test_helpers.h"

using namespace test;

int run_pointer_tests() {
    std::cout << "\n=== Pointer Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    check("literal zero converts to object and function pointers", compile_and_run(R"(
        int f(int x) { return x + 1; }
        int main() {
            int *p = 0;
            int (*fp)(int) = 0;
            if (p != 0 || fp != 0) return 1;
            fp = f;
            return fp(41);
        }
    )") == 42);

    check("void pointer cast of zero remains a null pointer constant", compile_and_run(R"(
        int main() { int (*fp)(int) = (void*)0; return fp == 0 ? 42 : 1; }
    )") == 42);

    check("nonzero integer does not implicitly convert to pointer", compile_and_run(R"(
        int main() { int *p = 1; return 0; }
    )").status == RunStatus::SemanticError);

    check("nonconstant zero does not implicitly convert to pointer", compile_and_run(R"(
        int main() { int zero = 0; int *p = zero; return 0; }
    )").status == RunStatus::SemanticError);

    check("integer zero pointer comparisons and conditional branches", compile_and_run(R"(
        int main() { int x = 42; int *p = 0; p = 1 ? &x : 0; return p != 0 ? *p : 0; }
    )") == 42);

    check("object pointer of multiple levels round trips through void pointer", compile_and_run(R"(
        int main() { int x = 42; int *p = &x; int **pp = &p; void *v = pp; int **q = v; return **q; }
    )") == 42);

    check("void pointer conversion preserves pointee const", compile_and_run(R"(
        int main() { const int x = 1; const void *v = &x; int *p = v; return 0; }
    )").status == RunStatus::SemanticError);

    check("void object pointer is not implicitly a function pointer", compile_and_run(R"(
        int main() { void *v = nullptr; int (*f)(int) = v; return 0; }
    )").status == RunStatus::SemanticError);

    check("pointer converts to bool", compile_and_run(R"(
        int main() { int x = 41; int *p = &x; bool present = p; return x + present; }
    )") == 42);

    check("pointer compound assignments use element stride", compile_and_run(R"(
        int main() { int a[3] = { 10, 42, 3 }; int *p = a; p += 2; p -= 1; return *p; }
    )") == 42);

    check("pointer compound assignment evaluates lvalue once", compile_and_run(R"(
        int main() { int a[2] = { 1, 42 }; int *p[1] = { a }; int i = 0; p[i++] += 1; return *p[0] + i - 1; }
    )") == 42);

    check("pointer compound assignment rejects void and floating offsets", compile_and_run(R"(
        int main() { void *p = nullptr; p += 1; return 0; }
    )").status == RunStatus::SemanticError && compile_and_run(R"(
        int main() { int x; int *p = &x; p += 1.0; return 0; }
    )").status == RunStatus::SemanticError);

    check("updates work on indexed and indirect lvalues exactly once", compile_and_run(R"(
        int main() { int a[2] = { 20, 21 }; int *p = a; int i = 0; int x = a[i++]++; return x + *++p + i; }
    )") == 42);

    check("updates work on structure members", compile_and_run(R"(
        struct S { int x; }; int main() { struct S s = { 40 }; int old = s.x++; return old + ++s.x - 40; }
    )") == 42);

    check("assignment to a non-lvalue is rejected", compile_and_run(R"(
        int main() { int x = 1; (x + 1) = 4; return 0; }
    )").status == RunStatus::ParseError);

    check("update through a pointer to const is rejected", compile_and_run(R"(
        int main() { const int x = 1; const int *p = &x; (*p)++; return 0; }
    )").status == RunStatus::SemanticError);

    check("pointer comparison rejects unsafe nested qualification", compile_and_run(R"(
        int main() { int x = 1; int *p = &x; const int *q = &x; return &p == &q; }
    )").status == RunStatus::SemanticError);

    check("enum constants are not modifiable lvalues", compile_and_run(R"(
        enum E { VALUE = 1 }; int main() { VALUE = 2; return 0; }
    )").status == RunStatus::SemanticError);

    check("enum constants have no address", compile_and_run(R"(
        enum E { VALUE = 1 }; int main() { return &VALUE != nullptr; }
    )").status == RunStatus::SemanticError);

    check("void cast evaluates and discards an expression", compile_and_run(R"(
        int main() { int x = 41; (void)x++; return x; }
    )") == 42);

    check("integer constant expressions equal to zero are null pointer constants", compile_and_run(R"(
        enum E { ZERO = 0 }; int main() { int* p = 2 - 2; p = ZERO;
            if (p != (int)(sizeof(int) - 4)) return 0; return 42; }
    )") == 42);
    check("sizeof unevaluated object participates in null pointer ICE", compile_and_run(R"(
        int main() { int value = 1; int* p = sizeof(value) - sizeof(int); return p == 0 ? 42 : 0; }
    )") == 42);
    check("nonconstant zero expression is not a null pointer constant", compile_and_run(R"(
        int main() { int x = 0; int* p = x; return 0; }
    )").status == RunStatus::SemanticError);

    check("pointer to void array abstract declarator is rejected", compile_and_run(R"(
        int main(void) { return sizeof(void (*)[3]); }
    )").status == RunStatus::ParseError);
    check("array of void pointers is still valid", compile_and_run(R"(
        int main(void) { return sizeof(void *[3]) == 24 ? 42 : 0; }
    )") == 42);
    check("nested abstract pointers to arrays and functions have pointer size", compile_and_run(R"(
        static_assert(sizeof(int (**)[3]) == 8); static_assert(sizeof(int (**)(int)) == 8);
        int main(void) { return sizeof(int (*const *)[3]) == 8 ? 42 : 0; }
    )") == 42);
    check("abstract pointer to pointer-to-array cast preserves element stride", compile_and_run(R"(
        int main(void) { int a[2][3] = {{1, 2, 3}, {10, 20, 12}}; int (*p)[3] = a;
            return (*(int (**)[3])&p)[1][0] + (*(int (**)[3])&p)[1][1] + (*(int (**)[3])&p)[1][2]; }
    )") == 42);
    check("abstract pointer to function pointer cast can be dereferenced", compile_and_run(R"(
        int f(int n) { return n + 1; }
        int main(void) { int (*p)(int) = f; return (*(int (**)(int))&p)(41); }
    )") == 42);
    check("array of pointers to arrays direct declaration", compile_and_run(R"(
        int main(void) { int a[3]={10,20,12}, b[3]={1,2,3}; int (*p[2])[3] = {&b,&a};
            static_assert(sizeof(p)==16); static_assert(sizeof(p[0])==8);
            static_assert(sizeof(*p[0])==12);
            return (*p[1])[0]+(*p[1])[1]+(*p[1])[2]; }
    )") == 42);
    check("array of pointers to arrays pointer arithmetic", compile_and_run(R"(
        int main(void) { int a[3]={10,20,12}, b[3]={1,2,3}; int (*p[2])[3] = {&b,&a};
            return (p+1)-p == 1 && (*(p+1)+1)-*(p+1) == 1 ? (*p[1])[0]+(*p[1])[1]+(*p[1])[2] : 0; }
    )") == 42);
    check("multidimensional arrays of pointers to arrays", compile_and_run(R"(
        int main(void) { int a[3]={10,20,12}; int (*p[2][3])[3] = {{0,0,0},{0,0,&a}};
            return sizeof(p)==48 && sizeof(p[0])==24 && sizeof(p[1][2])==8 ?
                (*p[1][2])[0]+(*p[1][2])[1]+(*p[1][2])[2] : 0; }
    )") == 42);
    check("array of pointers to arrays typedef and inferred bound", compile_and_run(R"(
        typedef int (*Row)[3]; int main(void) { int a[3]={10,20,12}; Row p[] = {0,&a};
            return sizeof(p)==16 && sizeof(*p[1])==12 ? (*p[1])[0]+(*p[1])[1]+(*p[1])[2] : 0; }
    )") == 42);
    check("array of pointers to arrays typedef with added dimensions", compile_and_run(R"(
        typedef int (*Row)[3]; typedef Row Grid[2][3];
        int main(void) { int a[3]={10,20,12}; Grid p = {{0,0,0},{0,0,&a}};
            return sizeof(Grid)==48 && sizeof(p[0])==24 ? (*p[1][2])[0]+(*p[1][2])[1]+(*p[1][2])[2] : 0; }
    )") == 42);
    check("array of pointers to arrays as struct field", compile_and_run(R"(
        typedef int (*Row)[3]; struct S { char x; Row p[2][3]; };
        int main(void) { int a[3]={10,20,12}; struct S s = {0, {{0,0,0},{0,0,&a}}};
            static_assert(sizeof(struct S)==56); return sizeof(s.p)==48 && sizeof(s.p[0])==24 ?
                (*s.p[1][2])[0]+(*s.p[1][2])[1]+(*s.p[1][2])[2] : 0; }
    )") == 42);
    check("array of pointers to arrays as global", compile_and_run(R"(
        int a[3]={10,20,12}; int (*p[2])[3] = {0,&a};
        int main(void) { return sizeof(p)==16 ? (*p[1])[0]+(*p[1])[1]+(*p[1])[2] : 0; }
    )") == 42);
    check("array of pointers to arrays function parameter", compile_and_run(R"(
        int value(int (*p[2])[3]) { return (*p[1])[0]+(*p[1])[1]+(*p[1])[2]; }
        int main(void) { int a[3]={10,20,12}; int (*p[2])[3] = {0,&a}; return value(p); }
    )") == 42);
    check("pointer to array of pointers to array through typedef", compile_and_run(R"(
        typedef int (*Row)[3]; typedef Row Grid[2];
        int main(void) { int a[3]={10,20,12}; Grid p = {0,&a}; Grid *q = &p;
            return sizeof(*q)==16 && sizeof((*q)[0])==8 ?
                (*(*q)[1])[0]+(*(*q)[1])[1]+(*(*q)[1])[2] : 0; }
    )") == 42);
    check("incompatible array pointer element bounds rejected", compile_and_run(R"(
        int main(void) { int a[2]; int (*p[1])[3] = {&a}; return 0; }
    )").status == RunStatus::SemanticError);
    check("multiple alternating pointer and array layers", compile_and_run(R"(
        typedef int (*Row)[3]; typedef Row Grid[2]; typedef Grid *GridPtr; typedef GridPtr Many[2];
        int main(void) { int a[3]={10,20,12}; Grid g={0,&a}; Many m={0,&g}; Many *p=&m;
            static_assert(sizeof(Many)==16); static_assert(sizeof(*p)==16);
            return sizeof(*m[1])==16 && sizeof((*m[1])[1])==8 && sizeof(*(*m[1])[1])==12 ?
                (*(*m[1])[1])[0]+(*(*m[1])[1])[1]+(*(*m[1])[1])[2] : 0; }
    )") == 42);
    check("array of pointer-to-array compound literal", compile_and_run(R"(
        typedef int (*Row)[3]; typedef Row Grid[2];
        int main(void) { int a[3]={10,20,12}; Grid *p = &(Grid){0,&a};
            return (*(*p)[1])[0]+(*(*p)[1])[1]+(*(*p)[1])[2]; }
    )") == 42);
    check("inferred multidimensional array of pointers to arrays with designators", compile_and_run(R"(
        typedef int (*Row)[3]; int main(void) { int a[3]={10,20,12}; Row p[][2] = {[1][1]=&a, 0};
            return sizeof(p)==48 && sizeof(p[1])==16 ? (*p[1][1])[0]+(*p[1][1])[1]+(*p[1][1])[2] : 0; }
    )") == 42);
    check("array pointer layer order affects prototype compatibility", compile_and_run(R"(
        typedef int (*Row)[3]; typedef Row Grid[2]; int f(Grid *p);
        typedef int *Ptrs[3]; typedef Ptrs Other[2]; int f(Other *p);
        int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("array pointer layer order affects assignment compatibility", compile_and_run(R"(
        typedef int (*Row)[3]; typedef Row Grid[2];
        typedef int *Ptrs[3]; typedef Ptrs Other[2];
        int main(void) { Grid g; Other *p = &g; return 0; }
    )").status == RunStatus::SemanticError);
    check("parenthesized scalar declarators and typedefs", compile_and_run(R"(
        typedef int (Number); int (global)=20; int main(void) { Number ((x))=22; return global+x; }
    )") == 42);
    check("parenthesized array and parameter names", compile_and_run(R"(
        int sum(int (p)[3]) { return p[0]+p[1]+p[2]; }
        int main(void) { int (a)[3]={10,20,12}; return sum(a); }
    )") == 42);
    check("nested abstract grouping pointer to array", compile_and_run(R"(
        int main(void) { static_assert(sizeof(int ((*)[3]))==8); int a[3]={10,20,12};
            return (*(int ((*)[3]))&a)[0]+(*(int ((*)[3]))&a)[1]+(*(int ((*)[3]))&a)[2]; }
    )") == 42);
    check("recursive direct pointer to array of pointers to arrays", compile_and_run(R"(
        int main(void) { int a[3]={10,20,12}; int (*rows[2])[3]={0,&a}; int (*(*p)[2])[3] = &rows;
            return sizeof(*p)==16 && sizeof((*p)[1])==8 && sizeof(*(*p)[1])==12 ?
                (*(*p)[1])[0]+(*(*p)[1])[1]+(*(*p)[1])[2] : 0; }
    )") == 42);
    check("recursive direct array of pointers to arrays of pointers to arrays", compile_and_run(R"(
        int main(void) { int a[3]={10,20,12}; int (*rows[2])[3]={0,&a}; int (*(*p[2])[2])[3] = {0,&rows};
            return sizeof(p)==16 && sizeof(*p[1])==16 ?
                (*(*p[1])[1])[0]+(*(*p[1])[1])[1]+(*(*p[1])[1])[2] : 0; }
    )") == 42);
    check("recursive abstract pointer to array of pointers to array", compile_and_run(R"(
        int main(void) { int a[3]={10,20,12}; int (*rows[2])[3]={0,&a};
            static_assert(sizeof(int (*(*)[2])[3]) == 8);
            return (*(*(int (*(*)[2])[3])&rows)[1])[0]+(*(*(int (*(*)[2])[3])&rows)[1])[1]+
                   (*(*(int (*(*)[2])[3])&rows)[1])[2]; }
    )") == 42);
    check("recursive pointer to array of callbacks", compile_and_run(R"(
        int f(int x) { return x+1; } int main(void) { int (*fn[2])(int) = {0,f};
            int (*(*p)[2])(int) = &fn; return (*p)[1](41); }
    )") == 42);
    check("recursive typedef pointer to array of callbacks", compile_and_run(R"(
        typedef int (*(*Fns)[2])(int); int f(int x) { return x+1; }
        int main(void) { int (*fn[2])(int) = {0,f}; Fns p = &fn; return (*p)[1](41); }
    )") == 42);
    check("recursive declarator as parameter", compile_and_run(R"(
        int sum(int (*(*p)[2])[3]) { return (*(*p)[1])[0]+(*(*p)[1])[1]+(*(*p)[1])[2]; }
        int main(void) { int a[3]={10,20,12}; int (*rows[2])[3]={0,&a}; return sum(&rows); }
    )") == 42);
    check("recursive declarator as struct field", compile_and_run(R"(
        struct S { int (*(*p)[2])[3]; }; int main(void) { int a[3]={10,20,12};
            int (*rows[2])[3]={0,&a}; struct S s={&rows};
            return (*(*s.p)[1])[0]+(*(*s.p)[1])[1]+(*(*s.p)[1])[2]; }
    )") == 42);
    check("parameter array of pointer-to-array typedef adjusts correctly", compile_and_run(R"(
        typedef int (*Row)[3]; int value(Row p[]) { return (*p)[1][0] + (*p)[1][1] + (*p)[1][2]; }
        int main(void) { int a[2][3] = {{1,2,3},{10,20,12}}; Row r = a; return value(&r); }
    )") == 42);
    check("mixed local grouped declarators preserve per-declarator type", compile_and_run(R"(
        int add(int n) { return n + 1; }
        int main(void) { int a[3] = {10,20,12};
            int (*r)[3] = &a, (**p)[3] = &r, n = 0, (*f)(int) = add;
            return (**p)[0] + (**p)[1] + (**p)[2] + f(n) - 1; }
    )") == 42);
    check("mixed local grouped declarators ordinary first", compile_and_run(R"(
        int add(int n) { return n + 1; }
        int main(void) { int a[3] = {10,20,12}; int n = 0, (*r)[3] = &a, (*f)(int) = add;
            return (*r)[0] + (*r)[1] + (*r)[2] + f(n) - 1; }
    )") == 42);
    check("mixed global grouped declarators", compile_and_run(R"(
        int add(int n) { return n + 1; }
        int n = 1, (*f)(int) = add, a[3] = {10,20,12}, (*r)[3] = &a;
        int main(void) { return (*r)[0] + (*r)[1] + (*r)[2] + f(n) - 2; }
    )") == 42);
    check("global grouped declarator can be first", compile_and_run(R"(
        int add(int n) { return n + 1; } int (*f)(int) = add, n = 41;
        int main(void) { return f(n); }
    )") == 42);
    check("mixed fields pointer-to-array and callback", compile_and_run(R"(
        int add(int n) { return n + 1; } struct S { int n, (*r)[3], (*f)(int); };
        int main(void) { int a[3] = {10,20,12}; struct S s = {0, &a, add};
            return (*s.r)[0] + (*s.r)[1] + (*s.r)[2] + s.f(s.n) - 1; }
    )") == 42);
    check("mixed declarators preserve lexical shadowing", compile_and_run(R"(
        typedef int T; int f(int n) { return n + 1; }
        int main(void) { int T = 41, (*p)(int) = f; return p(T); }
    )") == 42);
    check("const nested pointer to array cannot be reassigned", compile_and_run(R"(
        int main(void) { int a[3]; int (*r)[3] = &a; int (**const p)[3] = &r;
            p = &r; return 0; }
    )").status == RunStatus::SemanticError);
    check("const pointee pointer to array cannot be reassigned", compile_and_run(R"(
        int main(void) { int a[3]; int (*r)[3] = &a; int (*const *p)[3] = &r;
            *p = &a; return 0; }
    )").status == RunStatus::SemanticError);
    check("nested pointer to array unevaluated sizes", compile_and_run(R"(
        int main(void) { int a[3] = {10,20,12}; int (*r)[3] = &a; int (**p)[3] = &r;
            static_assert(sizeof(*(&r)) == 8); static_assert(sizeof(**(&r)) == 12);
            return sizeof(*p) == 8 && sizeof(**p) == 12 ? (**p)[0]+(**p)[1]+(**p)[2] : 0; }
    )") == 42);
    check("named multi-level pointer to array preserves stride", compile_and_run(R"(
        int main(void) { int a[2][3] = {{1,2,3},{10,20,12}};
            int (*row)[3] = a; int (**p)[3] = &row;
            return (*p)[1][0] + (*p)[1][1] + (*p)[1][2]; }
    )") == 42);
    check("parenthesized nested pointer declarator groups", compile_and_run(R"(
        int main(void) { int a[2][3] = {{1,2,3},{10,20,12}};
            int (*row)[3] = a; int (((**p)))[3] = &row; return (*p)[1][2] + 30; }
    )") == 42);
    check("pointer to array typedef and pointer to typedef", compile_and_run(R"(
        typedef int (*Row)[3]; int main(void) { int a[2][3] = {{1,2,3},{10,20,12}};
            Row r = a; Row *p = &r; return (*p)[1][0] + (*p)[1][1] + (*p)[1][2]; }
    )") == 42);
    check("nested pointer to array typedef supports scoped shadow", compile_and_run(R"(
        typedef int (*Row)[3]; int main(void) { int a[3] = {10,20,12}; Row r = &a;
            { typedef int (*Row)[2]; int b[2]; Row p = &b; (*p)[1] = 5; }
            return (*r)[0] + (*r)[1] + (*r)[2]; }
    )") == 42);
    check("qualified pointer to array typedef remains const", compile_and_run(R"(
        typedef int (*Row)[3]; int main(void) { int a[3]; Row const r = &a; r = &a; return 0; }
    )").status == RunStatus::SemanticError);
    check("pointer to array fields preserve pointer depth and indexing", compile_and_run(R"(
        struct S { int (**p)[3]; }; int main(void) { int a[2][3] = {{1,2,3},{10,20,12}};
            int (*r)[3] = a; struct S s = {&r}; return (*s.p)[1][0] + (*s.p)[1][1] + (*s.p)[1][2]; }
    )") == 42);
    check("pointer to array parameter preserves pointer depth", compile_and_run(R"(
        int sum(int (**p)[3]) { return (*p)[1][0] + (*p)[1][1] + (*p)[1][2]; }
        int main(void) { int a[2][3] = {{1,2,3},{10,20,12}}; int (*r)[3] = a; return sum(&r); }
    )") == 42);
    check("abstract pointer-to-array type size and alignment", compile_and_run(R"(
        static_assert(sizeof(int (*)[3]) == 8); static_assert(alignof(int (*)[3]) == 8);
        int main(void) { return sizeof(int (*)[3]) == 8 ? 42 : 0; }
    )") == 42);
    check("cast to abstract pointer-to-array preserves stride", compile_and_run(R"(
        int main(void) { int a[2][3] = {{1, 2, 3}, {10, 20, 12}};
            return ((int (*)[3])a)[1][0] + ((int (*)[3])a)[1][1] + ((int (*)[3])a)[1][2]; }
    )") == 42);
    check("abstract function pointer cast and size", compile_and_run(R"(
        int f(int n) { return n + 1; }
        static_assert(sizeof(int (*)(int)) == 8); static_assert(alignof(int (*)(int)) == 8);
        int main(void) { return ((int (*)(int))f)(41); }
    )") == 42);
    check("pointer-to-array compound literal type", compile_and_run(R"(
        int main(void) { int a[2] = {20, 22}; return (*(int (*)[2]){&a})[0] + (*(int (*)[2]){&a})[1]; }
    )") == 42);
    // ---- Pointer Arithmetic ----
    std::cout << "\n-- Pointer Arithmetic --\n";

    check("pointer add on int array", compile_and_run(R"(
            int read_second(int* p) {
                p = p + 1;
                return p[0];
            }

            int main() {
                int arr[3];
                arr[0] = 10;
                arr[1] = 20;
                arr[2] = 30;
                return read_second(arr);
            }
        )") == 20);

    check("pointer sub on int array", compile_and_run(R"(
            int main() {
                int arr[3];
                int* p = arr;
                arr[0] = 10;
                arr[1] = 20;
                arr[2] = 30;
                p = p + 2;
                p = p - 1;
                return p[0];
            }
        )") == 20);

    check("numeric plus pointer", compile_and_run(R"(
            int main() {
                int arr[3];
                int* p = arr;
                arr[0] = 10;
                arr[1] = 20;
                arr[2] = 30;
                p = 2 + p;
                return p[0];
            }
        )") == 30);

    check("char pointer arithmetic", compile_and_run(R"(
            int main() {
                char arr[3];
                char* p = arr;
                arr[0] = 'A';
                arr[1] = 'B';
                arr[2] = 'C';
                p = p + 1;
                return p[0];
            }
        )") == 66);

    check("pointer increment scales by element size", compile_and_run(R"(
        int main() { int a[3]; a[1] = 42; int* p = a; ++p; return *p; }
    )") == 42);
    check("pointer postfix increment keeps old pointer", compile_and_run(R"(
        int main() { int a[2]; a[0] = 40; a[1] = 2; int* p = a; int* old = p++; return *old + *p; }
    )") == 42);
    check("pointer-to-pointer array indexing uses pointer width", compile_and_run(R"(
        int main() { int x = 40; int y = 2; int* a[2]; a[0] = &x; a[1] = &y; return *a[0] + *a[1]; }
    )") == 42);
    check(
        "address of global reads and writes",
        compile_and_run("int x = 1; int main() { int* p = &x; *p = 42; return x; }") == 42
    );
    check(
        "address of static persists across calls",
        compile_and_run(
            "int* f() { static int x = 1; return &x; } int main() { int* p = f(); *p = 42; return *f(); }"
        ) == 42
    );
    check(
        "global pointer write narrows signed char",
        compile_and_run("char x = -1; int main() { char* p = &x; *p = 42; return x; }") == 42
    );
    check(
        "global pointer write sign extends int",
        compile_and_run("int x = 0; int main() { int* p = &x; *p = -1; long long y = x; return y == -1; }") ==
            1
    );
    check(
        "global wide value aliases pointer and update",
        compile_and_run(
            "long long x = 0; int main() { long long* p = &x; *p = 4294967296; x++; return *p == 4294967297; "
            "}"
        ) == 1
    );
    check(
        "global double aliases pointer",
        compile_and_run(
            "double x = 0.0; int main() { double* p = &x; *p = 40.0; x++; return (int)*p + 1; }"
        ) == 42
    );
    check(
        "global pointer write then postfix update",
        compile_and_run(
            "char x = -1; int main() { char* p = &x; *p = 40; int old = x++; return old + x; }"
        ) == 81
    );
    check(
        "global pointer initialized before main",
        compile_and_run("int x = 42; int* p = &x; int main() { return *p; }") == 42
    );
    check(
        "global address never equals nullptr",
        compile_and_run("int x; int main() { return &x != nullptr; }") == 1
    );
    check(
        "global aggregate is zero initialized and addressable",
        compile_and_run(
            "struct S { char x; long long y; int z; }; S s; int main() { S* p = &s; p->y = 40; s.z = 2; "
            "return s.x + (int)p->y + s.z; }"
        ) == 42
    );
    check(
        "global arrays span slots and do not alias neighbours",
        compile_and_run(
            "int before = 3; long long a[4]; int after = 2; int main() { a[3] = 40; return (int)a[3] + after "
            "+ a[0] + before - 3; }"
        ) == 42
    );
    check(
        "global array sizeof and pointer",
        compile_and_run(
            "int a[7]; int main() { a[6] = 42; int* p = a; return sizeof(a) == 28 && p[6] == 42; }"
        ) == 1
    );
    check(
        "global struct array",
        compile_and_run(
            "struct S { char c; long long x; }; S a[3]; int main() { a[2].x = 42; return (int)a[2].x; }"
        ) == 42
    );
    check(
        "global array oversized is diagnosed",
        compile_and_run("long long a[257]; int main() { return 0; }").status == RunStatus::SemanticError
    );
    check(
        "global array overflows storage is diagnosed",
        compile_and_run("int a[4294967295]; int main() { return 0; }").status == RunStatus::SemanticError
    );
    check(
        "combined global storage beyond VM limit fails image construction",
        compile_and_run("long long a[200]; long long b[100]; int main() { return 0; }").status ==
            RunStatus::ImageError
    );
    check(
        "global array zero bound is diagnosed",
        compile_and_run("int a[0]; int main() { return 0; }").status == RunStatus::ParseError
    );
    check(
        "static array is zero initialized and persists",
        compile_and_run(
            "int f() { static int x[5]; x[4] = x[4] + 21; return x[4] + x[0]; } int main() { f(); return "
            "f(); }"
        ) == 42
    );
    check(
        "static array sizeof and pointer stride",
        compile_and_run(
            "int main() { static long long a[3]; a[2] = 42; long long* p = a; return sizeof(a) == 24 && *(p "
            "+ 2) == 42; }"
        ) == 1
    );
    check(
        "oversized static array is diagnosed",
        compile_and_run("int main() { static long long a[257]; return 0; }").status ==
            RunStatus::SemanticError
    );
    check(
        "array size overflow is diagnosed",
        compile_and_run("int main() { static int a[4294967296]; return 0; }").status == RunStatus::ParseError
    );
    check(
        "local shadows global for address",
        compile_and_run("int x; int main() { int x = 42; int* p = &x; return *p; }") == 42
    );
    check("pointer subtraction and ordering", compile_and_run(R"(
        int main() { int a[4]; int* x = a + 3; int* y = a + 1; return (x - y) + (x > y) * 40; }
    )") == 42);
    check("pointer cast to bool tests all 64 bits", compile_and_run(R"(
        int main() { int* p = (int*)0; bool b = (bool)p; return b; }
    )") == 0);

    check(
        "pointer conditional with nullptr first retains pointer type",
        compile_and_run("int main() { int a=42; int* p=&a; return *(0 ? nullptr : p); }") == 42
    );
    check(
        "pointer conditional with nullptr second retains pointer type",
        compile_and_run("int main() { int a=42; int* p=&a; return *(1 ? p : nullptr); }") == 42
    );
    check(
        "conditional pointers retain const",
        compile_and_run("int main() { int x=1; int* p=&x; const int* q=&x; int* r=1 ? p : q; return 0; }")
                .status == RunStatus::SemanticError
    );
    check(
        "incompatible aggregate pointer initialization rejected",
        compile_and_run("struct A { int x; }; struct B { int x; }; int main() { A a; B* p=&a; return 0; }")
                .status == RunStatus::SemanticError
    );
    check(
        "incompatible aggregate pointer comparison rejected",
        compile_and_run("struct A { int x; }; struct B { int x; }; int main() { A a; B b; return &a==&b; }")
                .status == RunStatus::SemanticError
    );
    check(
        "incompatible aggregate pointer conditional rejected",
        compile_and_run(
            "struct A { int x; }; struct B { int x; }; int main() { A a; B b; return (1 ? &a : &b) != "
            "nullptr; }"
        )
                .status == RunStatus::SemanticError
    );
    check(
        "aggregate to pointer cast rejected",
        compile_and_run("struct S { int x; }; int main() { S s; int* p=(int*)s; return 0; }").status ==
            RunStatus::SemanticError
    );
    check(
        "pointer to aggregate cast rejected",
        compile_and_run("struct S { int x; }; int main() { int* p=nullptr; S s=(S)p; return 0; }").status ==
            RunStatus::SemanticError
    );
    check(
        "void pointer indexing rejected",
        compile_and_run("int main() { void* p=nullptr; return p[0]; }").status == RunStatus::SemanticError
    );
    check(
        "void pointer dereference rejected",
        compile_and_run("int main() { void* p=nullptr; return *p; }").status == RunStatus::SemanticError
    );
    check(
        "incomplete pointer arithmetic rejected",
        compile_and_run("int main() { struct Missing* p=nullptr; p=p+1; return 0; }").status ==
            RunStatus::SemanticError
    );
    check(
        "incomplete pointer update rejected",
        compile_and_run("int main() { struct Missing* p=nullptr; p++; return 0; }").status ==
            RunStatus::SemanticError
    );
    check(
        "address of whole array explicitly rejected",
        compile_and_run("int main() { int a[2]; int** p=&a; return 0; }").status == RunStatus::SemanticError
    );
    check(
        "array identifier update rejected",
        compile_and_run("int main() { int a[2]; a++; return 0; }").status == RunStatus::SemanticError
    );
    check(
        "sizeof pointer to incomplete type is pointer width",
        compile_and_run("int main() { return sizeof(struct Missing*) == 8; }") == 1
    );
    check(
        "sizeof incomplete dereferenced type is rejected",
        compile_and_run("int main() { struct Missing* p=nullptr; return sizeof(*p); }").status ==
            RunStatus::SemanticError
    );
    check(
        "sizeof void is rejected",
        compile_and_run("int main() { return sizeof(void); }").status == RunStatus::SemanticError
    );
    check(
        "pointer stride above signed 32-bit range",
        compile_and_run(
            "struct Big { char a[2147483648]; int x; }; int main() { Big* p=(Big*)16; "
            "return (long long)(p+1)==2147483668 && (long long)&p->x==2147483664; }"
        ) == 1
    );

    // ---- Bool and Nullptr ----
    std::cout << "\n-- Bool and Nullptr --\n";

    check("bool true", compile_and_run(R"(
        int main() {
            bool a = true;
            if (a) { return 1; }
            return 0;
        }
    )") == 1);

    check("bool false", compile_and_run(R"(
        int main() {
            bool a = false;
            if (a) { return 1; }
            return 0;
        }
    )") == 0);

    check("bool from comparison", compile_and_run(R"(
        int main() {
            bool a = 5 > 3;
            if (a) { return 1; }
            return 0;
        }
    )") == 1);

    check("nullptr to pointer", compile_and_run(R"(
        int main() {
            int* p = nullptr;
            if (p == nullptr) { return 1; }
            return 0;
        }
    )") == 1);

    check("bool in loop", compile_and_run(R"(
        int main() {
            bool running = true;
            int count = 0;
            while (running) {
                count++;
                if (count == 5) {
                    running = false;
                }
            }
            return count;
        }
    )") == 5);

    check("bool not", compile_and_run(R"(
        int main() {
            bool a = true;
            bool b = !a;
            if (b) { return 1; }
            return 0;
        }
    )") == 0);

    check("bool and", compile_and_run(R"(
        int main() {
            bool a = true;
            bool b = false;
            if (a && b) { return 1; }
            return 0;
        }
    )") == 0);

    check("bool or", compile_and_run(R"(
        int main() {
            bool a = true;
            bool b = false;
            if (a || b) { return 1; }
            return 0;
        }
    )") == 1);

    check("nullptr not equal valid pointer", compile_and_run(R"(
        int main() {
            int arr[2];
            arr[0] = 42;
            int* p = arr;
            if (p != nullptr) { return 1; }
            return 0;
        }
    )") == 1);

    check("bool as int", compile_and_run(R"(
        int main() {
            bool a = true;
            bool b = true;
            int sum = a + b;
            return sum;
        }
    )") == 2);

    check("int to bool", compile_and_run(R"(
        int main() {
            int x = 42;
            bool b = x;
            if (b) { return 1; }
            return 0;
        }
    )") == 1);

    check("nullptr assign and check", compile_and_run(R"(
        int main() {
            int arr[2];
            int* p = arr;
            p = nullptr;
            if (p == nullptr) { return 1; }
            return 0;
        }
    )") == 1);

    check("bool function return", compile_and_run(R"(
        bool is_positive(int x) {
            return x > 0;
        }

        int main() {
            if (is_positive(5)) { return 1; }
            return 0;
        }
    )") == 1);

    check("bool array", compile_and_run(R"(
        int main() {
            bool arr[3];
            arr[0] = true;
            arr[1] = false;
            arr[2] = true;
            int count = 0;
            int i = 0;
            while (i < 3) {
                if (arr[i]) { count++; }
                i++;
            }
            return count;
        }
    )") == 2);

    // ---- Edge Cases ----
    std::cout << "\n-- Edge Cases --\n";

    check("array size 1", compile_and_run(R"(
            int main() {
                int arr[1];
                arr[0] = 42;
                return arr[0];
            }
        )") == 42);

    check("nested array indexing", compile_and_run(R"(
            int main() {
                int a[3];
                int b[3];
                a[0] = 5;
                a[1] = 10;
                a[2] = 15;
                b[0] = 0;
                b[1] = 2;
                b[2] = 1;
                return a[b[1]];
            }
        )") == 15);

    check("pointer reassign", compile_and_run(R"(
            int main() {
                int a[2];
                int b[2];
                a[0] = 10;
                b[0] = 20;
                int* p = a;
                int r1 = p[0];
                p = b;
                int r2 = p[0];
                return r1 + r2;
            }
        )") == 30);

    check("array in if branch", compile_and_run(R"(
            int main() {
                int arr[2];
                arr[0] = 1;
                arr[1] = 2;
                int r = 0;
                if (arr[0] < arr[1]) {
                    r = arr[1];
                } else {
                    r = arr[0];
                }
                return r;
            }
        )") == 2);

    check("array in for loop", compile_and_run(R"(
            int main() {
                int arr[10];
                int i;
                for (i = 0; i < 10; i++) {
                    arr[i] = i * i;
                }
                return arr[9];
            }
        )") == 81);

    check("pointer from function return used", compile_and_run(R"(
            int get(int* arr, int i) {
                return arr[i];
            }

            int main() {
                int arr[3];
                arr[0] = 100;
                arr[1] = 200;
                arr[2] = 300;
                return get(arr, 0) + get(arr, 2);
            }
        )") == 400);

    check("two arrays same function", compile_and_run(R"(
            int main() {
                int a[3];
                int b[3];
                int i = 0;
                while (i < 3) {
                    a[i] = i + 1;
                    b[i] = (i + 1) * 10;
                    i++;
                }
                return a[2] + b[2];
            }
        )") == 33);

    check("char array as bytes", compile_and_run(R"(
            int main() {
                char buf[4];
                buf[0] = 1;
                buf[1] = 2;
                buf[2] = 3;
                buf[3] = 4;
                return buf[0] + buf[1] + buf[2] + buf[3];
            }
        )") == 10);

    check("pointer walk forward", compile_and_run(R"(
            int main() {
                int arr[4];
                arr[0] = 10;
                arr[1] = 20;
                arr[2] = 30;
                arr[3] = 40;
                int* p = arr;
                int sum = 0;
                int i = 0;
                while (i < 4) {
                    sum += p[0];
                    p = p + 1;
                    i++;
                }
                return sum;
            }
        )") == 100);

    check("decrement pointer", compile_and_run(R"(
            int main() {
                int arr[3];
                arr[0] = 5;
                arr[1] = 10;
                arr[2] = 15;
                int* p = arr + 2;
                p = p - 1;
                return p[0];
            }
        )") == 10);

    check("string and multiple arrays", [&]() {
        auto code = compile_and_run(R"(
                int main() {
                    int a[2];
                    int b[2];
                    a[0] = 1;
                    a[1] = 2;
                    b[0] = 3;
                    b[1] = 4;
                    __syscall(1, "ok");
                    return a[0] + a[1] + b[0] + b[1];
                }
            )");
        return code == 10 && get_output() == "ok";
    }());

    check("zero length iteration", compile_and_run(R"(
            int main() {
                int arr[5];
                int i = 0;
                while (i < 0) {
                    arr[i] = 99;
                    i++;
                }
                return 0;
            }
        )") == 0);

    check("array passed twice", compile_and_run(R"(
            int first(int* a) { return a[0]; }
            int second(int* a) { return a[1]; }

            int main() {
                int arr[2];
                arr[0] = 11;
                arr[1] = 22;
                return first(arr) + second(arr);
            }
        )") == 33);

    cleanup_test_dir();

    return 0;
}