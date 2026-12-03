#include "test_helpers.h"

#if defined(_MSC_VER) && defined(_M_X64)
#include <cstddef>
struct NativeProductionLayout { char a; long long b; char c; };
static_assert(sizeof(NativeProductionLayout) == 24);
static_assert(offsetof(NativeProductionLayout, b) == 8);
static_assert(offsetof(NativeProductionLayout, c) == 16);
#endif

using namespace test;

int run_struct_tests() {
    std::cout << "\n=== Struct Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // ---- Struct ----
    std::cout << "\n-- Struct --\n";

    check("aggregate assignment by value is diagnosed",
        compile_and_run("struct P { int x; }; int main() { P a; P b; a = b; return 0; }").status == RunStatus::SemanticError);
    check("aggregate initialization by value is diagnosed",
        compile_and_run("struct P { int x; }; int main() { P a; P b = a; return 0; }").status == RunStatus::SemanticError);
    check("aggregate parameter by value is diagnosed",
        compile_and_run("struct P { int x; }; int f(P p) { return p.x; } int main() { P p; return f(p); }").status == RunStatus::SemanticError);
    check("extern aggregate return signature is diagnosed",
        compile_and_run("struct P { int x; }; extern P f(); int main() { return 0; }").status == RunStatus::SemanticError);
    check("aggregate function pointer call is diagnosed",
        compile_and_run("struct P { int x; }; int main() { int (*f)(P); P p; return f(p); }").status == RunStatus::SemanticError);

    check("static struct spans slots and persists",
        compile_and_run("struct S { char a; long long b; int c; }; int f() { static S s; s.b = s.b + 20; s.c = 2; return (int)s.b + s.c; } int main() { f(); return f(); }") == 42);
    check("static array of structs uses element layout",
        compile_and_run("struct S { char a; long long b; }; int main() { static S a[3]; a[2].b = 42; return (int)a[2].b; }") == 42);

    check("struct basic",
        compile_and_run(R"(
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

    check("struct multiple vars",
        compile_and_run(R"(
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

    check("struct sizeof",
        compile_and_run(R"(
            struct Data {
                int a;
                int b;
                int c;
            };

            int main() {
                return sizeof(Data);
            }
        )") == 12);

    check("struct in function",
        compile_and_run(R"(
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

    check("struct nested",
        compile_and_run(R"(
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

    check("struct array",
        compile_and_run(R"(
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

    check("struct pass by pointer",
        compile_and_run(R"(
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

    check("struct return field",
        compile_and_run(R"(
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

    check("struct with bool",
        compile_and_run(R"(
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

    check("struct sizeof variable",
        compile_and_run(R"(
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

    check("struct char fields",
        compile_and_run(R"(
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
    check("invalid recursive struct by value is diagnosed", compile_and_run(R"(
        struct Cycle { Cycle next; }; int main() { return 0; }
    )").status != RunStatus::Success);

    // ---- Union ----
    std::cout << "\n-- Union --\n";

    check("union basic",
        compile_and_run(R"(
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

    check("union sizeof",
        compile_and_run(R"(
            union Value {
                int i;
                char c;
            };

            int main() {
                return sizeof(Value);
            }
        )") == 4);

    check("union overwrite",
        compile_and_run(R"(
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

    check("union pointer",
        compile_and_run(R"(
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

    check("union in function",
        compile_and_run(R"(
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

    check("deref struct pointer dot",
        compile_and_run(R"(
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

    check("arrow basic",
        compile_and_run(R"(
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

    check("arrow write",
        compile_and_run(R"(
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

    check("arrow in function",
        compile_and_run(R"(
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

    check("arrow nested struct",
        compile_and_run(R"(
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

    check("arrow char field",
        compile_and_run(R"(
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

    check("arrow chain read write",
        compile_and_run(R"(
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

    check("typedef basic",
        compile_and_run(R"(
            typedef int i32;

            i32 main() {
                i32 x = 42;
                return x;
            }
        )") == 42);

    check("typedef pointer",
        compile_and_run(R"(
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

    check("typedef struct",
        compile_and_run(R"(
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

    check("local scalar read",
        compile_and_run(R"(
            int main() {
                int x = 42;
                return x;
            }
        )") == 42);

    check("local scalar write",
        compile_and_run(R"(
            int main() {
                int x = 10;
                x = 99;
                return x;
            }
        )") == 99);

    check("char local",
        compile_and_run(R"(
            int main() {
                char c = 65;
                return c;
            }
        )") == 65);

    check("bool local",
        compile_and_run(R"(
            int main() {
                bool b = true;
                return b;
            }
        )") == 1);

    check("multiple locals",
        compile_and_run(R"(
            int main() {
                int a = 1;
                int b = 2;
                int c = 3;
                return a + b + c;
            }
        )") == 6);

    check("address of local scalar",
        compile_and_run(R"(
            int main() {
                int x = 10;
                int* p = &x;
                return *p;
            }
        )") == 10);

    check("store through pointer",
        compile_and_run(R"(
            int main() {
                int x = 10;
                int* p = &x;
                *p = 25;
                return x;
            }
        )") == 25);

    check("post increment",
        compile_and_run(R"(
            int main() {
                int x = 1;
                int a = x++;
                return a * 10 + x;
            }
        )") == 12);

    check("pre increment",
        compile_and_run(R"(
            int main() {
                int x = 1;
                int a = ++x;
                return a * 10 + x;
            }
        )") == 22);

    check("post decrement",
        compile_and_run(R"(
            int main() {
                int x = 5;
                int a = x--;
                return a * 10 + x;
            }
        )") == 54);

    check("pre decrement",
        compile_and_run(R"(
            int main() {
                int x = 5;
                int a = --x;
                return a * 10 + x;
            }
        )") == 44);

    check("local array",
        compile_and_run(R"(
            int main() {
                int arr[3];
                arr[0] = 10;
                arr[1] = 20;
                arr[2] = 30;
                return arr[0] + arr[1] + arr[2];
            }
        )") == 60);

    check("local struct",
        compile_and_run(R"(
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

    check("nested function call with locals",
        compile_and_run(R"(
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

    check("recursion with locals",
        compile_and_run(R"(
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

    check("pointer to array element",
        compile_and_run(R"(
            int main() {
                int arr[3];
                arr[0] = 100;
                arr[1] = 200;
                arr[2] = 300;
                int* p = arr + 1;
                return *p;
            }
        )") == 200);

    check("char array",
        compile_and_run(R"(
            int main() {
                char buf[4];
                buf[0] = 10;
                buf[1] = 20;
                buf[2] = 30;
                buf[3] = 40;
                return buf[0] + buf[1] + buf[2] + buf[3];
            }
        )") == 100);

    cleanup_test_dir();

    return 0;
}