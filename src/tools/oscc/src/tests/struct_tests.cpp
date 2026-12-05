#include "test_helpers.h"

#if defined(_MSC_VER) && defined(_M_X64)
#include <cstddef>
struct NativeProductionLayout {
    char a;
    long long b;
    char c;
};
struct NativeArrayInner {
    char c;
    int x;
};
struct NativeArrayFields {
    char head;
    NativeArrayInner items[3];
    int* ptrs[2];
    long long tail;
};
union NativeArrayUnion {
    char bytes[5];
    long long values[2];
};
static_assert(sizeof(NativeProductionLayout) == 24);
static_assert(offsetof(NativeProductionLayout, b) == 8);
static_assert(offsetof(NativeProductionLayout, c) == 16);
static NativeProductionLayout native_aggregate_transform(NativeProductionLayout value, int increment) {
    value.b += increment;
    value.c += 1;
    return value;
}
#endif

using namespace test;

int run_struct_tests() {
    std::cout << "\n=== Struct Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // ---- Struct ----
    std::cout << "\n-- Struct --\n";

#if defined(_MSC_VER) && defined(_M_X64)
    NativeProductionLayout native_input{ 1, 38, 1 };
    const auto native_result = native_aggregate_transform(native_input, 2);
    const int native_value =
        native_result.a + static_cast<int>(native_result.b) + native_result.c - native_input.c;
    check("multidimensional member layout and independent fields", compile_and_run(R"(
        struct Values { int a[2][3], *p, last; };
        int main(void) {
            Values v;
            int n = 41;
            v.p = &n; v.a[1][2] = 1; v.last = 0;
            return *v.p + v.a[1][2] + v.last + (sizeof(v.a[0]) == 12);
        }
    )") == 43);

    check("nested and designated aggregate initializers", compile_and_run(R"(
        struct Point { int x; int y; };
        struct Box { Point p; int a[3]; };
        int main(void) {
            Box b = {.p.y = 20, .a[2] = 22};
            return b.p.x + b.p.y + b.a[0] + b.a[2];
        }
    )") == 42);

    check(
        "unknown designated field rejected",
        compile_and_run(R"(
        struct Point { int x; int y; };
        int main(void) { Point p = {.z = 1}; return p.x; }
    )")
                .status == RunStatus::SemanticError
    );

    check(
        "MSVC native by-value result matches compiled aggregate semantics",
        compile_and_run(
            "struct P { char a; long long b; char c; }; P f(P p, int n) { p.b=p.b+n; p.c=p.c+1; return p; } "
            "int main() { P a; a.a=1; a.b=38; a.c=1; P b=f(a,2); return b.a+(int)b.b+b.c-a.c; }"
        ) == native_value
    );
#endif

#if defined(_MSC_VER) && defined(_M_X64)
    check(
        "MSVC array field size and offsets",
        compile_and_run(
            "struct I { char c; int x; }; struct S { char head; I items[3]; int* ptrs[2]; long long tail; }; "
            "int main() { S s; return sizeof(s)==56 && sizeof(s.items)==24 && sizeof(s.ptrs)==16 && "
            "(char*)&s.items[0]-(char*)&s==4 && (char*)&s.ptrs[0]-(char*)&s==32 && "
            "(char*)&s.tail-(char*)&s==48; }"
        ) == (sizeof(NativeArrayFields) == 56 && offsetof(NativeArrayFields, items) == 4 &&
              offsetof(NativeArrayFields, ptrs) == 32 && offsetof(NativeArrayFields, tail) == 48)
    );
    check(
        "MSVC union array field size",
        compile_and_run(
            "union U { char bytes[5]; long long values[2]; }; int main() { union U u; return sizeof(u)==16 "
            "&& sizeof(u.values)==16; }"
        ) == (sizeof(NativeArrayUnion) == 16)
    );
#endif
    check(
        "array fields layout, sizeof, and nested member addresses",
        compile_and_run(
            "struct I { char c; int x; }; struct S { char head; I items[3]; int* ptrs[2]; long long tail; }; "
            "int main() { S s; s.items[2].x=40; s.tail=2; return sizeof(s)==56 && sizeof(s.items)==24 && "
            "sizeof(s.ptrs)==16 && "
            "(char*)&s.items[0]-(char*)&s==4 && (char*)&s.ptrs[0]-(char*)&s==32 && "
            "s.items[2].x+(int)s.tail==42; }"
        ) == 1
    );
    check(
        "array field decays to element pointer",
        compile_and_run(
            "struct S { int values[3]; }; int read(int* p) { return p[2]; } int main() { S s; "
            "s.values[2]=42; return read(s.values); }"
        ) == 42
    );
    check(
        "array field of pointers uses 64-bit elements",
        compile_and_run(
            "struct S { int* p[2]; }; int main() { int x=42; S s; s.p[1]=&x; return *s.p[1]; }"
        ) == 42
    );
    check(
        "union arrays alias same storage",
        compile_and_run(
            "union U { char bytes[16]; long long values[2]; }; int main() { union U u; u.values[1]=42; "
            "return (int)u.values[1] + u.bytes[0]; }"
        ) == 42
    );
    check(
        "aggregate copy and calls preserve array fields",
        compile_and_run(
            "struct S { int a[3]; long long x; }; S f(S s) { s.a[2]=s.a[2]+2; return s; } "
            "int main() { S a; a.a[2]=40; a.x=7; S b=f(a); return b.a[2] + a.a[2] - 40; }"
        ) == 42
    );
    check(
        "global and static array fields",
        compile_and_run(
            "struct S { char pad; int a[4]; }; S g; int f() { static S s; s.a[3]=s.a[3]+20; return s.a[3]; } "
            "int main() { g.a[3]=2; f(); return f()+g.a[3]; }"
        ) == 42
    );
    check(
        "sizeof array field does not evaluate its object",
        compile_and_run(
            "struct S { int a[5]; }; S g; int calls; S* get() { calls=calls+1; return &g; } "
            "int main() { int n=sizeof(get()->a); return n==20 && calls==0; }"
        ) == 1
    );
    check(
        "const aggregate pointer cannot modify array field",
        compile_and_run("struct S { int a[2]; }; int main() { S s; const S* p=&s; p->a[0]=1; return 0; }")
                .status == RunStatus::SemanticError
    );
    check(
        "const pointer to mutable aggregate can modify array field",
        compile_and_run(
            "struct S { int a[2]; }; int main() { S s; S* const p=&s; p->a[1]=42; return s.a[1]; }"
        ) == 42
    );
    check(
        "const aggregate array element member cannot be modified",
        compile_and_run(
            "struct I { int x; }; struct S { I a[2]; }; int main() { S s; const S* p=&s; p->a[0].x=1; return "
            "0; }"
        )
                .status == RunStatus::SemanticError
    );
    check(
        "const array element address cannot drop const",
        compile_and_run(
            "struct S { int a[2]; }; int main() { S s; const S* p=&s; int* q=&p->a[0]; return 0; }"
        )
                .status == RunStatus::SemanticError
    );
    check(
        "const element array cannot be modified",
        compile_and_run("struct S { const int a[2]; }; int main() { S s; s.a[0]=1; return 0; }").status ==
            RunStatus::SemanticError
    );
    check(
        "mutable nested array element member",
        compile_and_run(
            "struct I { int x; }; struct S { I a[2]; }; int main() { S s; s.a[0].x=42; return s.a[0].x; }"
        ) == 42
    );
    check(
        "const aggregate array element read",
        compile_and_run(
            "struct S { int a[2]; }; int main() { S s; s.a[1]=42; const S* p=&s; return p->a[1]; }"
        ) == 42
    );
    check(
        "array element address retains const for const pointer",
        compile_and_run(
            "struct S { int a[2]; }; int main() { S s; s.a[1]=42; const S* p=&s; const int* q=&p->a[1]; "
            "return *q; }"
        ) == 42
    );
    check(
        "array field itself is not assignable",
        compile_and_run("struct S { int a[2]; }; int main() { S s; int a[2]; s.a=a; return 0; }").status ==
            RunStatus::SemanticError
    );
    check(
        "address of whole array field is diagnosed",
        compile_and_run("struct S { int a[2]; }; int main() { S s; int** p=&s.a; return 0; }").status ==
            RunStatus::SemanticError
    );
    check(
        "zero array field bound rejected",
        compile_and_run("struct S { int a[0]; }; int main() { return 0; }").status == RunStatus::ParseError
    );
    check("brace elision initializes nested arrays and struct fields", compile_and_run(R"(
        struct S { int a[2]; int b; }; int main() { struct S s = {10, 20, 12};
            int m[2][2] = {1, 2, 3, 4}; return s.a[0] + s.a[1] + s.b + m[0][0] - 1; }
    )") == 42);
    check("brace elision handles nested aggregates mixed with explicit braces", compile_and_run(R"(
        struct Pair { int a; int b; }; struct S { struct Pair p[2]; int n; };
        int main() { struct S s = {{ {1, 2}, 3, 4 }, 32};
            return s.p[0].a + s.p[0].b + s.p[1].a + s.p[1].b + s.n; }
    )") == 42);
    check("brace elision stops at enclosing designator", compile_and_run(R"(
        struct S { int a[2]; int b; }; int main() { struct S s = { 20, .b = 22 };
            return s.a[0] + s.a[1] + s.b; }
    )") == 42);
    check("array designator followed by elided row elements", compile_and_run(R"(
        int main() { int a[2][2] = { [1] = 20, 22 }; return a[1][0] + a[1][1]; }
    )") == 42);
    check("aggregate expression remains a whole subobject initializer", compile_and_run(R"(
        struct Pair { int a; int b; }; struct S { struct Pair p; int n; };
        int main() { struct Pair p = {20, 21}; struct S s = {p, 1}; return s.p.a + s.p.b + s.n; }
    )") == 42);
    check("compound struct literal supports member access", compile_and_run(R"(
        struct P { int x; int y; }; int main() { return (struct P){.y = 22, .x = 20}.x +
            (struct P){20, 22}.y; }
    )") == 42);
    check("compound struct literal is a modifiable lvalue", compile_and_run(R"(
        struct P { int x; int y; }; int main() { struct P *p = &(struct P){1, 20};
            p->x = 22; return p->x + p->y; }
    )") == 42);
    check("compound aggregate literal passes by value", compile_and_run(R"(
        struct P { int x; int y; }; int sum(struct P p) { return p.x + p.y; }
        int main() { return sum((struct P){20, 22}); }
    )") == 42);
    check("inferred array accepts compound struct values", compile_and_run(R"(
        struct P { int x; int y; }; int main() { struct P a[] = {(struct P){20, 22}};
            return sizeof(a) == 8 ? a[0].x + a[0].y : 0; }
    )") == 42);
    check("compound literal supports nested designators", compile_and_run(R"(
        struct P { int v[2]; int x; }; int main() { struct P p = (struct P){.v[0] = 10, 20, 12};
            return p.v[0] + p.v[1] + p.x; }
    )") == 42);
    check("compound literal rejects unknown field", compile_and_run(R"(
        struct P { int x; }; int main() { (struct P){.missing = 1}; return 0; }
    )").status == RunStatus::SemanticError);
    check("compound literal of incomplete struct is rejected", compile_and_run(R"(
        struct Missing; int main() { (struct Missing){}; return 0; }
    )").status == RunStatus::SemanticError);
    check("compound literal supports bit-field initializer", compile_and_run(R"(
        struct P { unsigned int a:4; unsigned int b:4; };
        int main() { return (struct P){.a=4, .b=8}.a + (struct P){.a=4, .b=8}.b + 30; }
    )") == 42);
    check("compound literal respects const", compile_and_run(R"(
        struct P { int x; }; int main() { (const struct P){1}.x = 2; return 0; }
    )").status == RunStatus::SemanticError);
    check("nested field designator continues within subobject", compile_and_run(R"(
        struct P { int x; int y; }; struct S { struct P p; int z; };
        int main() { struct S s = { .p.x = 10, 20, 12 }; return s.p.x + s.p.y + s.z; }
    )") == 42);
    check("nested designator to array gathers elided children", compile_and_run(R"(
        struct P { int a[2]; int y; }; struct S { struct P p; int z; };
        int main() { struct S s = { .p.a = 10, 20, 5, 7 }; return s.p.a[0] + s.p.a[1] + s.p.y + s.z; }
    )") == 42);
    check("nested continuation leaves union for next struct field", compile_and_run(R"(
        struct P { int a; int b; }; union U { struct P p; long long x; };
        struct S { union U u; int z; };
        int main() { struct S s = { .u.p.a = 10, 20, 12 }; return s.u.p.a + s.u.p.b + s.z; }
    )") == 42);
    check("braced struct replacement resets omitted fields", compile_and_run(R"(
        struct P { int a; int b; }; struct S { struct P p; int z; };
        int main() { struct S s = { .p = {1, 20}, .z = 12, .p = {30} };
            return s.p.a + s.p.b + s.z; }
    )") == 42);
    check("nested bit-field designators retain offsets", compile_and_run(R"(
        struct P { unsigned int a:4; unsigned int b:4; }; struct S { struct P p; int z; };
        int main() { struct S s = { .p.a = 4, 8, 30 }; return s.p.a + s.p.b + s.z; }
    )") == 42);
    check("nested designated initialization preserves source evaluation order", compile_and_run(R"(
        int counter; int next() { counter += 1; return counter; }
        struct P { int a; int b; }; struct S { struct P p; int x; };
        int main() { struct S s = { .p.a = next(), next(), next() };
            return s.p.a * 10 + s.p.b * 10 + s.x * 4; }
    )") == 42);
    check("brace elision rejects too many scalar initializers", compile_and_run(R"(
        struct S { int a[2]; }; int main() { struct S s = {1, 2, 3}; return 0; }
    )").status == RunStatus::SemanticError);

    check("flexible function pointer array field layout and access", compile_and_run(R"(
        int add(int x) { return x + 1; }
        struct S { int n; int (*fn[])(int); };
        int main(void) { long long storage[4]; struct S *p = (struct S*)storage;
            p->n = 1; p->fn[0] = add; return sizeof(struct S) == 8 ? p->fn[0](41) : 0; }
    )") == 42);
    check("flexible function pointer array multidimensional member", compile_and_run(R"(
        int add(int x) { return x + 1; }
        struct S { int n; int (*fn[][2])(int); };
        int main(void) { long long storage[6]; struct S *p = (struct S*)storage;
            p->fn[1][1] = add; return p->fn[1][1](41); }
    )") == 42);
    check("flexible function pointer array must be last", compile_and_run(R"(
        struct S { int n; int (*fn[])(int); int x; }; int main(void) { return 0; }
    )").status == RunStatus::SemanticError);
    check("flexible function pointer array cannot be only field", compile_and_run(R"(
        struct S { int (*fn[])(int); }; int main(void) { return 0; }
    )").status == RunStatus::SemanticError);
    check("flexible function pointer array cannot be in union", compile_and_run(R"(
        union U { int n; int (*fn[])(int); }; int main(void) { return 0; }
    )").status == RunStatus::SemanticError);
    check("flexible function pointer array initializer is rejected", compile_and_run(R"(
        int f(int n) { return n; } struct S { int n; int (*fn[])(int); };
        int main(void) { struct S s = {1, {f}}; return 0; }
    )").status == RunStatus::SemanticError);
    check("incomplete callback array typedef is flexible aggregate member", compile_and_run(R"(
        typedef int (*Callbacks[])(int); struct S { int n; Callbacks callbacks; };
        int main(void) { return sizeof(struct S)==8 ? 42 : 0; }
    )") == 42);
    check("incomplete array typedef is flexible aggregate member", compile_and_run(R"(
        typedef int Values[]; struct S { int n; Values values; };
        int main(void) { return sizeof(struct S)==4 ? 42 : 0; }
    )") == 42);
    check("sizeof dereferenced flexible typedef array is rejected", compile_and_run(R"(
        typedef int Values[]; struct S { int n; Values values; };
        int main(void) { struct S s; return sizeof(*(&s.values)); }
    )").status == RunStatus::SemanticError);
    check("address of flexible typedef array has pointer size", compile_and_run(R"(
        typedef int Values[]; struct S { int n; Values values; };
        int main(void) { struct S s; return sizeof(&s.values)==8 ? 42 : 0; }
    )") == 42);
    check("flexible array typedef must be last", compile_and_run(R"(
        typedef int Values[]; struct S { int n; Values values; int last; };
        int main(void) { return 0; }
    )").status == RunStatus::SemanticError);
    check("flexible function pointer array sizeof is rejected", compile_and_run(R"(
        struct S { int n; int (*fn[])(int); }; int main(void) { struct S s; return sizeof(s.fn); }
    )").status == RunStatus::SemanticError);
    check("flexible array member layout and access", compile_and_run(R"(
        struct S { int n; int a[]; }; int main() { long long space[4];
            struct S* p = (struct S*)space; p->n = 2; p->a[0] = 20; p->a[1] = 22;
            return sizeof(struct S) == 4 ? p->a[0] + p->a[1] : 0; }
    )") == 42);
    check("flexible array cannot appear before final field", compile_and_run(R"(
        struct S { int n; int a[]; int b; }; int main() { return 0; }
    )").status == RunStatus::SemanticError);
    check("flexible array cannot be the only named field", compile_and_run(R"(
        struct S { int a[]; }; int main() { return 0; }
    )").status == RunStatus::SemanticError);
    check("union cannot contain flexible array", compile_and_run(R"(
        union U { int n; int a[]; }; int main() { return 0; }
    )").status == RunStatus::SemanticError);
    check("sizeof flexible array member is rejected", compile_and_run(R"(
        struct S { int n; int a[]; }; int main() { struct S s; return sizeof(s.a); }
    )").status == RunStatus::SemanticError);
    check("flexible array member cannot be initialized", compile_and_run(R"(
        struct S { int n; int a[]; }; int main() { struct S s = {1, {2}}; return 0; }
    )").status == RunStatus::SemanticError);
    check("array element containing a flexible array is rejected", compile_and_run(R"(
        struct S { int n; int a[]; }; int main() { struct S array[2]; return 0; }
    )").status == RunStatus::SemanticError);
    check("flexible array can have multidimensional element type", compile_and_run(R"(
        struct S { int n; int a[][2]; }; int main() { long long buf[4]; struct S* p = (struct S*)buf;
            p->a[1][0] = 42; return p->a[1][0]; }
    )") == 42);
    check("struct containing flexible array cannot be a member", compile_and_run(R"(
        struct S { int n; int a[]; }; struct Outer { struct S s; }; int main() { return 0; }
    )").status == RunStatus::SemanticError);

    check(
        "multidimensional array fields supported",
        compile_and_run("struct S { int a[2][3]; }; int main() { S s; s.a[1][2] = 42; return s.a[1][2]; }") ==
            42
    );
    check(
        "expression bound array fields accepted",
        compile_and_run("struct S { int a[1+2]; }; int main() { return sizeof(struct S); }") == 12
    );
    check(
        "oversized array field layout rejected",
        compile_and_run("struct S { long long a[4294967295]; }; int main() { return 0; }").status ==
            RunStatus::SemanticError
    );
    check(
        "qualified pointer array field is accepted",
        compile_and_run("struct S { const int* a[2]; }; int main() { return 0; }") == 0
    );

    check(
        "aggregate assignment copies all fields and keeps independent storage",
        compile_and_run(
            "struct P { char a; long long b; int c; }; int main() { P x; P y; x.a = 2; x.b = 40; x.c = 9; y "
            "= x; x.b = 1; return y.a + (int)y.b; }"
        ) == 42
    );
    check(
        "aggregate initialization copies value",
        compile_and_run(
            "struct P { int x; long long y; }; int main() { P a; a.x = 2; a.y = 40; P b = a; a.x = 0; return "
            "b.x + (int)b.y; }"
        ) == 42
    );
    check(
        "aggregate assignment expression and chaining",
        compile_and_run(
            "struct P { char c; long long x; }; int main() { P a; P b; P c; a.x = 42; (c = b = a).c = 0; "
            "return (int)c.x + (int)b.x - 42; }"
        ) == 42
    );
    check(
        "aggregate copy through pointers and self assignment",
        compile_and_run(
            "struct P { char c; long long x; }; int main() { P a; P b; P* p = &a; P* q = &b; a.x = 42; *q = "
            "*p; *q = *q; return (int)b.x; }"
        ) == 42
    );
    check(
        "union copies complete wide representation",
        compile_and_run(
            "union U { long long x; char c; }; int main() { U a; U b; a.x = 4294967296; b = a; return b.x == "
            "4294967296; }"
        ) == 1
    );
    check(
        "global aggregate assignment",
        compile_and_run(
            "struct S { int a; long long b; }; S x; S y; int main() { x.a = 2; x.b = 40; y = x; return y.a + "
            "(int)y.b; }"
        ) == 42
    );
    check(
        "one-byte aggregate parameter and return",
        compile_and_run(
            "struct B { char c; }; B f(B b) { return b; } int main() { B a; a.c=42; B b=f(a); return b.c; }"
        ) == 42
    );
    check(
        "union parameter and return preserve wide value",
        compile_and_run(
            "union U { long long x; char c; }; U f(U u) { return u; } int main() { U a; a.x=4294967296; U "
            "b=f(a); return b.x == 4294967296; }"
        ) == 1
    );
    check(
        "nested aggregates copy and return",
        compile_and_run(
            "struct Inner { int n; long long x; }; struct Outer { char c; Inner inner; }; Outer f(Outer x) { "
            "x.inner.n=x.inner.n+2; return x; } int main() { Outer a; a.inner.n=40; Outer b=f(a); return "
            "b.inner.n; }"
        ) == 42
    );
    check(
        "aggregate parameters are independent copies",
        compile_and_run(
            "struct P { char c; long long x; }; int f(P p) { p.x = 2; return (int)p.x; } int main() { P p; "
            "p.x = 40; return f(p) + (int)p.x; }"
        ) == 42
    );
    check(
        "aggregate arguments mixed with scalars",
        compile_and_run(
            "struct P { int x; long long y; }; int f(int a, P p, char b, P q) { return a + p.x + (int)p.y + "
            "b + q.x; } int main() { P p; P q; p.x=10; p.y=20; q.x=5; return f(3,p,4,q); }"
        ) == 42
    );
    check(
        "aggregate argument snapshot before later argument side effects",
        compile_and_run(
            "struct P { int x; }; int change(P* p) { p->x = 2; return 0; } int f(P p, int n) { return p.x + "
            "n; } int main() { P p; p.x=42; return f(p, change(&p)); }"
        ) == 42
    );
    check(
        "aggregate return and member access",
        compile_and_run(
            "struct P { char c; long long x; }; P make(int x) { P p; p.c=2; p.x=x; return p; } int main() { "
            "P a = make(40); return a.c + (int)make(40).x; }"
        ) == 42
    );
    check(
        "aggregate return through nested and recursive calls",
        compile_and_run(
            "struct P { int x; long long y; }; P f(P p, int n) { if (n == 0) return p; p.x = p.x + 1; return "
            "f(p, n-1); } int main() { P p; p.x=39; p.y=8; P q = f(p,3); return q.x; }"
        ) == 42
    );
    check(
        "conditional function pointer expression carries aggregate ABI",
        compile_and_run(
            "struct P { int x; }; P add(P p) { p.x=p.x+2; return p; } int main() { P (*f)(P)=add; P p; "
            "p.x=40; P r=(true ? f : f)(p); return r.x; }"
        ) == 42
    );
    check(
        "return slots are independent at separate call sites",
        compile_and_run(
            "struct P { int x; }; P make(int n) { P p; p.x=n; return p; } int main() { P a=make(2); P "
            "b=make(40); return a.x+b.x; }"
        ) == 42
    );
    check(
        "aggregate conditional requires same type",
        compile_and_run(
            "struct A { int x; }; struct B { int x; }; int main() { A a; B b; A c=true ? a : b; return 0; }"
        )
                .status == RunStatus::SemanticError
    );
    check(
        "oversized local frame fails safely",
        compile_and_run("int main() { char a[2147483647]; return 0; }").status == RunStatus::ImageError
    );
    check(
        "aggregate function pointer argument and return",
        compile_and_run(
            "struct P { int x; long long y; }; P f(P p) { p.x = p.x + 2; return p; } int main() { P (*fn)(P) "
            "= f; P p; p.x=40; P r = fn(p); return r.x + p.x - 40; }"
        ) == 42
    );
    check(
        "aggregate copies preserve overlap in both directions",
        compile_and_run(
            "struct P { long long x; long long y; }; int main() { char raw[40]; P* a=(P*)&raw[0]; P* "
            "b=(P*)&raw[8]; a->x=20; a->y=22; *b=*a; if(b->x != 20 || b->y != 22) return 0; *a=*b; return "
            "(int)(a->x+a->y); }"
        ) == 42
    );
    check(
        "aggregate assignment evaluates index once",
        compile_and_run(
            "struct P { int x; }; int main() { P a[2]; P x; int i=0; x.x=41; a[i++] = x; return a[0].x + i; }"
        ) == 42
    );
    check(
        "global aggregate initializer copies value",
        compile_and_run(
            "struct P { int x; long long y; }; P make() { P a; a.x=2; a.y=40; return a; } P b = make(); int "
            "main() { return b.x + (int)b.y; }"
        ) == 42
    );
    check(
        "static aggregate initialized once by value",
        compile_and_run(
            "struct P { int x; long long y; }; int f(P p) { static P saved = p; saved.x=saved.x+1; return "
            "saved.x; } int main() { P p; p.x=40; f(p); p.x=2; return f(p); }"
        ) == 42
    );
    check(
        "incomplete aggregate parameter is diagnosed",
        compile_and_run("extern int f(struct Missing p); int main() { return 0; }").status ==
            RunStatus::SemanticError
    );
    check(
        "main cannot return aggregate",
        compile_and_run("struct P { int x; }; P main() { P p; return p; }").status == RunStatus::SemanticError
    );

    check(
        "static struct spans slots and persists",
        compile_and_run(
            "struct S { char a; long long b; int c; }; int f() { static S s; s.b = s.b + 20; s.c = 2; return "
            "(int)s.b + s.c; } int main() { f(); return f(); }"
        ) == 42
    );
    check(
        "static array of structs uses element layout",
        compile_and_run(
            "struct S { char a; long long b; }; int main() { static S a[3]; a[2].b = 42; return (int)a[2].b; "
            "}"
        ) == 42
    );

    check("struct basic", compile_and_run(R"(
            struct Point {
                int x;
                int y;
            };

            int main() {
                Point p;
                p.x = 10;
                p.y = 20;
                return p.x + p.y;
            }
        )") == 30);

    check("struct multiple vars", compile_and_run(R"(
            struct Vec2 {
                int x;
                int y;
            };

            int main() {
                Vec2 a;
                Vec2 b;
                a.x = 1;
                a.y = 2;
                b.x = 3;
                b.y = 4;
                return a.x + a.y + b.x + b.y;
            }
        )") == 10);

    check("struct sizeof", compile_and_run(R"(
            struct Data {
                int a;
                int b;
                int c;
            };

            int main() {
                return sizeof(Data);
            }
        )") == 12);

    check("struct in function", compile_and_run(R"(
            struct Point {
                int x;
                int y;
            };

            int sum(Point* p) {
                return p[0].x + p[0].y;
            }

            int main() {
                Point p;
                p.x = 100;
                p.y = 200;
                return sum(&p);
            }
        )") == 300);

    check("struct nested", compile_and_run(R"(
            struct Vec2 {
                int x;
                int y;
            };

            struct Rect {
                Vec2 pos;
                Vec2 size;
            };

            int main() {
                Rect r;
                r.pos.x = 10;
                r.pos.y = 20;
                r.size.x = 100;
                r.size.y = 200;
                return r.pos.x + r.pos.y + r.size.x + r.size.y;
            }
        )") == 330);

    check("struct array", compile_and_run(R"(
            struct Point {
                int x;
                int y;
            };

            int main() {
                Point arr[3];
                arr[0].x = 1;
                arr[0].y = 2;
                arr[1].x = 3;
                arr[1].y = 4;
                arr[2].x = 5;
                arr[2].y = 6;
                return arr[0].x + arr[1].y + arr[2].x;
            }
        )") == 10);

    check("struct pass by pointer", compile_and_run(R"(
            struct Data {
                int a;
                int b;
            };

            void set_values(Data* d, int a, int b) {
                d[0].a = a;
                d[0].b = b;
            }

            int main() {
                Data d;
                set_values(&d, 42, 58);
                return d.a + d.b;
            }
        )") == 100);

    check("struct return field", compile_and_run(R"(
            struct Pair {
                int first;
                int second;
            };

            int get_second(Pair* p) {
                return p[0].second;
            }

            int main() {
                Pair p;
                p.first = 10;
                p.second = 20;
                return get_second(&p);
            }
        )") == 20);

    check("struct with bool", compile_and_run(R"(
            struct Flags {
                bool active;
                bool visible;
                int value;
            };

            int main() {
                Flags f;
                f.active = true;
                f.visible = false;
                f.value = 99;
                if (f.active && !f.visible) {
                    return f.value;
                }
                return 0;
            }
        )") == 99);

    check("struct sizeof variable", compile_and_run(R"(
            struct Vec3 {
                int x;
                int y;
                int z;
            };

            int main() {
                Vec3 v;
                return sizeof(v);
            }
        )") == 12);

    check("struct char fields", compile_and_run(R"(
            struct Color {
                char r;
                char g;
                char b;
            };

            int main() {
                Color c;
                c.r = 10;
                c.g = 20;
                c.b = 30;
                return c.r + c.g + c.b;
            }
        )") == 60);

    check("LLP64 struct padding and pointer stride", compile_and_run(R"(
        struct Item { char a; long long b; char c; };
        int main() { Item items[2]; items[1].b = 42; return sizeof(Item) == 24 && items[1].b == 42; }
    )") == 1);
    check("LLP64 nested struct and union padding", compile_and_run(R"(
        union Value64 { double d; int i; }; struct Item { char a; Value64 value; short c; };
        int main() { Item x; x.value.i = 42; return sizeof(Item) == 24 && x.value.i == 42; }
    )") == 1);
    check("LLP64 field offsets from guest addresses", compile_and_run(R"(
        struct Item { char a; long long b; char c; };
        int main() { Item x; return (long long)&x.b - (long long)&x == 8 && (long long)&x.c - (long long)&x == 16; }
    )") == 1);
    check("64-bit locals are aligned with trailing narrow local", compile_and_run(R"(
        int main() { long long x; char tail; return (long long)&x % 8 == 0; }
    )") == 1);
    check(
        "invalid recursive struct by value is diagnosed",
        compile_and_run(R"(
        struct Cycle { Cycle next; }; int main() { return 0; }
    )")
                .status != RunStatus::Success
    );

    // ---- Union ----
    std::cout << "\n-- Union --\n";

    check("union basic", compile_and_run(R"(
            union Value {
                int i;
                char c;
            };

            int main() {
                Value v;
                v.i = 65;
                return v.c;
            }
        )") == 65);

    check("union sizeof", compile_and_run(R"(
            union Value {
                int i;
                char c;
            };

            int main() {
                return sizeof(Value);
            }
        )") == 4);

    check("union overwrite", compile_and_run(R"(
            union Value {
                int i;
                char c;
            };

            int main() {
                Value v;
                v.i = 1000;
                v.c = 42;
                return v.c;
            }
        )") == 42);

    check("union pointer", compile_and_run(R"(
            union Value {
                int i;
                char c;
            };

            int main() {
                Value v;
                v.i = 100;
                Value* p = &v;
                return p->i;
            }
        )") == 100);

    check("union in function", compile_and_run(R"(
            union Num {
                int x;
                short s;
            };

            int get(Num* n) {
                return n->x;
            }

            int main() {
                Num n;
                n.x = 42;
                return get(&n);
            }
        )") == 42);

    // ---- Arrow Operator ----
    std::cout << "\n-- Arrow Operator --\n";

    check("deref struct pointer dot", compile_and_run(R"(
            struct Point {
                int x;
                int y;
            };

            int main() {
                Point p;
                p.x = 10;
                p.y = 20;
                Point* ptr = &p;
                return (*ptr).x + (*ptr).y;
            }
        )") == 30);

    check("arrow basic", compile_and_run(R"(
            struct Point {
                int x;
                int y;
            };

            int main() {
                Point p;
                p.x = 5;
                p.y = 15;
                Point* ptr = &p;
                return ptr->x + ptr->y;
            }
        )") == 20);

    check("arrow write", compile_and_run(R"(
            struct Point {
                int x;
                int y;
            };

            int main() {
                Point p;
                p.x = 0;
                p.y = 0;
                Point* ptr = &p;
                ptr->x = 42;
                ptr->y = 58;
                return p.x + p.y;
            }
        )") == 100);

    check("arrow in function", compile_and_run(R"(
            struct Rect {
                int w;
                int h;
            };

            int area(Rect* r) {
                return r->w * r->h;
            }

            int main() {
                Rect rect;
                rect.w = 6;
                rect.h = 7;
                return area(&rect);
            }
        )") == 42);

    check("arrow nested struct", compile_and_run(R"(
            struct Point {
                int x;
                int y;
            };

            struct Line {
                Point start;
                Point end;
            };

            int main() {
                Line line;
                line.start.x = 1;
                line.start.y = 2;
                line.end.x = 10;
                line.end.y = 20;
                Line* ptr = &line;
                return ptr->start.x + ptr->end.y;
            }
        )") == 21);

    check("arrow char field", compile_and_run(R"(
            struct Color {
                char r;
                char g;
                char b;
            };

            int main() {
                Color c;
                Color* ptr = &c;
                ptr->r = 10;
                ptr->g = 20;
                ptr->b = 30;
                return c.r + c.g + c.b;
            }
        )") == 60);

    check("arrow chain read write", compile_and_run(R"(
            struct Vec2 {
                int x;
                int y;
            };

            void set(Vec2* v, int x, int y) {
                v->x = x;
                v->y = y;
            }

            int main() {
                Vec2 a;
                Vec2 b;
                set(&a, 3, 4);
                set(&b, 10, 20);
                return a.x + a.y + b.x + b.y;
            }
        )") == 37);

    // ---- Typedef ----
    std::cout << "\n-- Typedef --\n";

    check("typedef basic", compile_and_run(R"(
            typedef int i32;

            i32 main() {
                i32 x = 42;
                return x;
            }
        )") == 42);

    check("typedef pointer", compile_and_run(R"(
            typedef int* IntPtr;

            int main() {
                int arr[3];
                arr[0] = 10;
                arr[1] = 20;
                arr[2] = 30;
                IntPtr p = arr;
                return p[1];
            }
        )") == 20);

    check("typedef struct", compile_and_run(R"(
            struct Vec2 {
                int x;
                int y;
            };

            typedef Vec2 Point;

            int main() {
                Point p;
                p.x = 5;
                p.y = 10;
                return p.x + p.y;
            }
        )") == 15);

    // ---- BP Memory Layout ----
    std::cout << "\n-- BP Memory Layout --\n";

    check("local scalar read", compile_and_run(R"(
            int main() {
                int x = 42;
                return x;
            }
        )") == 42);

    check("local scalar write", compile_and_run(R"(
            int main() {
                int x = 10;
                x = 99;
                return x;
            }
        )") == 99);

    check("char local", compile_and_run(R"(
            int main() {
                char c = 65;
                return c;
            }
        )") == 65);

    check("bool local", compile_and_run(R"(
            int main() {
                bool b = true;
                return b;
            }
        )") == 1);

    check("multiple locals", compile_and_run(R"(
            int main() {
                int a = 1;
                int b = 2;
                int c = 3;
                return a + b + c;
            }
        )") == 6);

    check("address of local scalar", compile_and_run(R"(
            int main() {
                int x = 10;
                int* p = &x;
                return *p;
            }
        )") == 10);

    check("store through pointer", compile_and_run(R"(
            int main() {
                int x = 10;
                int* p = &x;
                *p = 25;
                return x;
            }
        )") == 25);

    check("post increment", compile_and_run(R"(
            int main() {
                int x = 1;
                int a = x++;
                return a * 10 + x;
            }
        )") == 12);

    check("pre increment", compile_and_run(R"(
            int main() {
                int x = 1;
                int a = ++x;
                return a * 10 + x;
            }
        )") == 22);

    check("post decrement", compile_and_run(R"(
            int main() {
                int x = 5;
                int a = x--;
                return a * 10 + x;
            }
        )") == 54);

    check("pre decrement", compile_and_run(R"(
            int main() {
                int x = 5;
                int a = --x;
                return a * 10 + x;
            }
        )") == 44);

    check("local array", compile_and_run(R"(
            int main() {
                int arr[3];
                arr[0] = 10;
                arr[1] = 20;
                arr[2] = 30;
                return arr[0] + arr[1] + arr[2];
            }
        )") == 60);

    check("local struct", compile_and_run(R"(
            struct Point {
                int x;
                int y;
            };

            int main() {
                Point p;
                p.x = 3;
                p.y = 4;
                return p.x + p.y;
            }
        )") == 7);

    check("nested function call with locals", compile_and_run(R"(
            int add(int a, int b) {
                int sum = a + b;
                return sum;
            }

            int main() {
                int x = 10;
                int y = 20;
                return add(x, y);
            }
        )") == 30);

    check("recursion with locals", compile_and_run(R"(
            int fact(int n) {
                if (n <= 1) {
                    return 1;
                }
                int prev = fact(n - 1);
                return n * prev;
            }

            int main() {
                return fact(5);
            }
        )") == 120);

    check("pointer to array element", compile_and_run(R"(
            int main() {
                int arr[3];
                arr[0] = 100;
                arr[1] = 200;
                arr[2] = 300;
                int* p = arr + 1;
                return *p;
            }
        )") == 200);

    check("char array", compile_and_run(R"(
            int main() {
                char buf[4];
                buf[0] = 10;
                buf[1] = 20;
                buf[2] = 30;
                buf[3] = 40;
                return buf[0] + buf[1] + buf[2] + buf[3];
            }
        )") == 100);

    check("volatile aggregate and pointer fields preserve reads and writes",
        compile_and_run(R"(
            struct S { volatile int value; volatile int *p[1]; unsigned int flag:3; };
            int main() {
                volatile int x = 38;
                volatile struct S s;
                s.value = 3;
                s.p[0] = &x;
                s.flag = 1;
                return *s.p[0] + s.value + s.flag;
            }
        )") == 42);

    check("dropping volatile from a pointer is rejected",
        compile_and_run(R"(
            int main() { volatile int x = 1; int *p = &x; return 0; }
        )").status == RunStatus::SemanticError);

    check("unsafe deep volatile conversion is rejected",
        compile_and_run(R"(
            int main() { int x = 1; int *p = &x; volatile int **q = &p; return 0; }
        )").status == RunStatus::SemanticError);

    check("qualified pointer array fields retain pointee qualifiers",
        compile_and_run(R"(
            struct S { const int *p[2]; };
            int main() {
                const int x = 40;
                const int y = 2;
                struct S s;
                s.p[0] = &x;
                s.p[1] = &y;
                return *s.p[0] + *s.p[1];
            }
        )") == 42);

    check("const aggregate makes pointer array elements non-modifiable",
        compile_and_run(R"(
            struct S { int *p[2]; };
            int main() {
                int x = 1;
                struct S s = { { &x, &x } };
                const struct S *p = &s;
                p->p[0] = &x;
                return 0;
            }
        )").status == RunStatus::SemanticError);

    check("const pointer array element cannot be reassigned",
        compile_and_run(R"(
            struct S { int *const p[2]; };
            int main() {
                int x = 1;
                struct S s = { { &x, &x } };
                s.p[0] = &x;
                return 0;
            }
        )").status == RunStatus::SemanticError);

    check("unsafe nested pointer qualification is rejected",
        compile_and_run(R"(
            int main() {
                int x = 1;
                int *p = &x;
                const int **q = &p;
                return 0;
            }
        )").status == RunStatus::SemanticError);

    check("bit-field width constant expressions and enum constants",
        compile_and_run(R"(
            enum Width { W = 3 };
            struct Bits { unsigned int a:(W + 1); unsigned int b:(1 << 2); };
            int main() { struct Bits s = { 7, 9 }; return s.a + s.b + 26; }
        )") == 42);

    check("invalid bit-field width expression is rejected",
        compile_and_run(R"(
            struct Bits { unsigned int a:(1 / 0); };
            int main() { return 0; }
        )").status == RunStatus::ParseError);

    check("bit-field width short circuits constant expressions",
        compile_and_run(R"(
            struct Bits { int a:(1 || (1 / 0)); int b:(0 ? (1 / 0) : 3); };
            int main() { return sizeof(struct Bits) + 38; }
        )") == 42);

    check("unevaluated nonconstant bit-field width is rejected",
        compile_and_run(R"(
            int x; struct Bits { int a:(1 || x); }; int main() { return 0; }
        )").status == RunStatus::ParseError);

    check("unsigned bit-field width follows usual conversions",
        compile_and_run(R"(
            struct Bits { int a:(1u < -1); }; int main() { return sizeof(struct Bits); }
        )") == 4);

    check("aggregate assignment rejects nested const members", compile_and_run(R"(
        struct Inner { const int x; }; struct Outer { struct Inner inner; };
        int main() { struct Outer a = { { 1 } }; struct Outer b = { { 2 } }; a = b; return 0; }
    )").status == RunStatus::SemanticError);

    check("aggregate with pointer to const remains assignable", compile_and_run(R"(
        struct S { const int *p; }; int main() {
            int x = 42; struct S a = { &x }; struct S b = { &x }; a = b; return *a.p;
        }
    )") == 42);

    check("enum bit-field stores and retrieves its underlying integer",
        compile_and_run(R"(
            enum E { TWO = 2, THREE = 3 };
            struct Bits { enum E value:4; };
            int main() { struct Bits s = { TWO }; s.value = THREE; return s.value + 39; }
        )") == 42);

    check("bit-fields share storage and preserve adjacent values",
        compile_and_run(R"(
            struct Bits { unsigned int a:3, b:5; signed int c:6; };
            int main() {
                struct Bits s = { 3, 10, -2 };
                s.b = 12;
                return s.a + s.b + s.c + 29;
            }
        )") == 42);

    check("bit-field zero separator and distinct storage units",
        compile_and_run(R"(
            struct Bits { unsigned char a:4; unsigned int :0; unsigned int b:4; char end; };
            int main() {
                struct Bits s = { 5, 6, 31 };
                return s.a + s.b + s.end + (sizeof(s) != 12);
            }
        )") == 42);

    check("bit-field compound assignments and updates",
        compile_and_run(R"(
            struct Bits { unsigned int a:4; unsigned int b:4; };
            int main() {
                struct Bits s = { 3, 2 };
                int old = s.a++;
                s.a += 3;
                s.b |= 4;
                return old + s.a + s.b + 26;
            }
        )") == 42);

    check("unsigned narrow bit-field is promoted to int",
        compile_and_run(R"(
            struct Bits { unsigned int a:3; };
            int main() { struct Bits s = { 1 }; return (s.a - 2 < 0) ? 42 : 0; }
        )") == 42);

    check("bit-field designators and unnamed fields",
        compile_and_run(R"(
            struct Bits { unsigned int :2; unsigned int a:3; unsigned int :0; unsigned int b:5; };
            int main() { struct Bits s = { .b = 22, .a = 20 }; return s.a + s.b + 16; }
        )") == 42);

    check("union bit-fields and global initializer",
        compile_and_run(R"(
            union Bits { unsigned int a:4; unsigned char byte; };
            union Bits bits = { .a = 10 };
            int main() { return bits.byte + 32; }
        )") == 42);

    check("signed bit-field assignment yields truncated value",
        compile_and_run(R"(
            struct Bits { signed int a:4; unsigned int b:4; };
            int main() {
                struct Bits s = { 0, 9 };
                int value = (s.a = 15);
                return value + s.a + s.b + 35;
            }
        )") == 42);

    check("address of bit-field is rejected",
        compile_and_run(R"(
            struct Bits { unsigned int a:3; };
            int main() { struct Bits s; return &s.a != nullptr; }
        )").status == RunStatus::SemanticError);

    check("sizeof bit-field is rejected",
        compile_and_run(R"(
            struct Bits { unsigned int a:3; };
            int main() { struct Bits s; return sizeof(s.a); }
        )").status == RunStatus::SemanticError);

    check("named zero width bit-field is rejected",
        compile_and_run(R"(
            struct Bits { int a:0; };
            int main() { return 0; }
        )").status == RunStatus::ParseError);

    check("oversized bit-field is rejected",
        compile_and_run(R"(
            struct Bits { unsigned char a:9; };
            int main() { return 0; }
        )").status == RunStatus::SemanticError);

    write_test_file("packed.cp", R"(
        #pragma pack(push, 1)
        struct Packed { char a; int b; };
        #pragma pack(push, 2)
        struct Two { char a; int b; };
        #pragma pack(pop)
        struct Again { char a; int b; };
        #pragma pack(pop)
        struct Normal { char a; int b; };
        int main() {
            struct Packed x = { 2, 40 };
            return x.a + x.b + (sizeof(struct Packed) != 5) +
                (sizeof(struct Two) != 6) + (sizeof(struct Again) != 5) +
                (sizeof(struct Normal) != 8);
        }
    )");
    check("pragma pack push and pop affect aggregate layout", compile_file_and_run("packed.cp") == 42);

    write_test_file("packed_named.cp", R"(
        #define PACK_SIZE 1
        #pragma pack(push, outer, PACK_SIZE)
        struct One { char c; int n; };
        #pragma pack(push, inner, 2)
        struct Two { char c; int n; };
        #pragma pack(pop, outer, 4)
        struct Four { char c; int n; };
        #pragma pack()
        struct Normal { char c; int n; };
        int main() {
            return sizeof(struct One) + sizeof(struct Two) + sizeof(struct Four) + sizeof(struct Normal) + 15;
        }
    )");
    check("named pragma pack stack and macro expansion", compile_file_and_run("packed_named.cp") == 42);

    write_test_file("pragma_operator.cp", R"src(
        #define STRING(x) #x
        #define APPLY(x) _Pragma(STRING(x))
        struct Normal { char c; int i; };
        APPLY(pack(push, 1))
        struct Packed { char c; int i; };
        _Pragma("pack(pop)")
        struct Restored { char c; int i; };
        int main(void) {
            return sizeof(struct Normal) + sizeof(struct Packed) + sizeof(struct Restored) + 21;
        }
    )src");
    check("_Pragma from macro applies packing in token order", compile_file_and_run("pragma_operator.cp") == 42);
    write_test_file("pragma_operator_bad.cp", "_Pragma(123)\n");
    check("invalid _Pragma diagnosed", preprocess_fails("pragma_operator_bad.cp", "_Pragma requires"));
    write_test_file("pragma_operator_bad_pack.cp", "#line 20 \"virtual.cp\"\n_Pragma(\"pack(pop)\")\n");
    check("invalid _Pragma packing diagnosed", preprocess_fails("pragma_operator_bad_pack.cp", "without push"));
    write_test_file("packed_bad.cp", "#pragma pack(push, 3)\nint main() { return 0; }\n");
    check("invalid pragma packing is diagnosed", preprocess_fails("packed_bad.cp", "invalid #pragma pack"));

    cleanup_test_dir();

    return 0;
}