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

    std::cout << "-- Long long --\n";
    check("long long has 8-byte storage", compile_and_run("int main() { return sizeof(long long); }") == 8);
    check("long long literal and arithmetic", compile_and_run("int main() { long long x = 4294967296; return x + 42 == 4294967338; }") == 1);
    check("long long negatives and division", compile_and_run("int main() { long long x = -4294967296; return x / 2 == -2147483648; }") == 1);
    check("long long modulo", compile_and_run("int main() { long long x = 4294967299; return x % 10; }") == 9);
    check("integer specifiers and qualifiers may appear in either order", compile_and_run(R"(
        int main() {
            long unsigned int x = 40;
            int const unsigned y = 2;
            long signed long int z = x + y;
            return z;
        }
    )") == 42);
    check("invalid integer specifier combinations are rejected", compile_and_run(R"(
        int main() { short long x = 1; return x; }
    )").status == RunStatus::ParseError && compile_and_run(R"(
        int main() { signed unsigned int x = 1; return x; }
    )").status == RunStatus::ParseError);

    check("long long unsigned division and comparison", compile_and_run("int main() { unsigned long long x = -1; return x / 2 > 4294967296; }") == 1);
    check("long long unsigned 32 bit conversion", compile_and_run("int main() { unsigned int x = -1; long long y = x; return y == 4294967295; }") == 1);
    check("long long local assignment and update", compile_and_run("int main() { long long x = 4294967296; x++; ++x; return x == 4294967298; }") == 1);
    check("long long global", compile_and_run("long long x = 4294967296; int main() { x++; return x == 4294967297; }") == 1);
    check("long long array", compile_and_run("int main() { long long a[2]; a[0] = 4294967296; a[1] = 42; return a[0] + a[1] == 4294967338; }") == 1);
    check("long long arguments and return", compile_and_run("long long f(long long x) { return x + 42; } int main() { return f(4294967296) == 4294967338; }") == 1);
    check("long long indirect call", compile_and_run("long long f(long long x) { return x + 42; } int main() { long long (*p)(long long) = f; return p(4294967296) == 4294967338; }") == 1);
    check("long long bool conversion uses full value", compile_and_run("int main() { long long x = 4294967296; bool b = x; return b; }") == 1);
    check("long long to int truncation", compile_and_run("int main() { long long x = 4294967338; int y = x; return y; }") == 42);
    check("long long ternary preserves wide branch", compile_and_run("int main() { return (1 ? 1 : 4294967296) + 4294967296 == 4294967297; }") == 1);
    check("long long pointer cast preserves value", compile_and_run("int main() { long long x = 4294967296; int* p = (int*)x; return (long long)p == x; }") == 1);

    check("unsigned 64 to double at high bit", compile_and_run(
        "int main() { unsigned long long x=(unsigned long long)-1; double d=x; return d==18446744073709551616.0; }") == 1);
    check("double to unsigned 64 above signed range", compile_and_run(
        "int main() { double d=9223372036854775808.0; unsigned long long x=d; return x/4294967296==2147483648; }") == 1);
    check("double to unsigned 64 largest representable value below limit", compile_and_run(
        "int main() { double d=18446744073709549568.0; unsigned long long x=d; return (double)x==d; }") == 1);
    check("unsigned 64 to float at high bit", compile_and_run(
        "int main() { unsigned long long x=(unsigned long long)-1; float f=x; return (double)f==18446744073709551616.0; }") == 1);
    check("float to unsigned 64 above signed range", compile_and_run(
        "int main() { float f=9223372036854775808.0f; unsigned long long x=f; return x/4294967296==2147483648; }") == 1);
    check("mixed wide argument and result conversion", compile_and_run(
        "double f(unsigned long long x) { return x; } int main() { unsigned long long x=4294967296; return f(x)==4294967296.0; }") == 1);

    check("unsigned short promotes to signed int for comparison", compile_and_run("int main() { unsigned short x = 1; return x > -1; }") == 1);
    check("unsigned char promotes to signed int for division", compile_and_run("int main() { unsigned char x = 4; return x / -2 == -2; }") == 1);
    check("signed wide represents unsigned int", compile_and_run("int main() { unsigned int x = -1; long long y = -1; return y < x; }") == 1);
    check("unsigned long and signed int common type", compile_and_run("int main() { unsigned long x = 1; return x > -1; }") == 0);
    check("ternary promotes unsigned short", compile_and_run("int main() { unsigned short x = 1; return (1 ? x : -1) > -1; }") == 1);
    check("unary unsigned int remains unsigned", compile_and_run("int main() { unsigned int x = 1; return -x > 1; }") == 1);
    check("wide condition sees high bits", compile_and_run("int main() { long long x = 4294967296; if (x && !0) return 1; return 0; }") == 1);
    check("pointer logical operations", compile_and_run("int main() { int x = 42; int* p = &x; return p && !nullptr; }") == 1);


    std::cout << "-- Bitwise operations and literals --\n";
    check("bitwise operations and precedence", compile_and_run(
        "int main() { return (1 | 2 ^ 3 & 6)==1 && (1 + 2 << 3)==24 && (8 >> 1 + 1)==2; }") == 1);
    check("unary plus applies integer promotion", compile_and_run(
        "int main() { unsigned char x=42; return +x==42 && sizeof(+x)==4; }") == 1);
    check("bitwise complement integer promotion", compile_and_run(
        "int main() { unsigned char a=1; return ~a == -2 && sizeof(~a)==4; }") == 1);
    check("bitwise 64-bit complement and masks", compile_and_run(
        "int main() { unsigned long long x=0xff00000000000000ULL; return (x >> 56)==255 && (~x & 0xffffULL)==65535; }") == 1);
    check("signed and unsigned right shift", compile_and_run(
        "int main() { int x=-8; unsigned int y=0x80000000u; return (x >> 2)==-2 && (y >> 31)==1; }") == 1);
    check("shift result follows promoted left type", compile_and_run(
        "int main() { int x=1; long long n=2; return sizeof(x << n)==4 && (x << n)==4; }") == 1);
    check("bitwise compound on locals globals and members", [&]() {
        auto r = compile_and_run("int g=3; struct S { int x; }; int main() { S s; s.x=7; s.x &= 6; g <<= 2; g |= 2; g ^= 8; return s.x+g+30; }");
        if (!(r == 42)) std::cout << "    result=" << r.value << " error=" << r.error_code << "\n";
        return r == 42;
    }());
    check("bitwise compound evaluates index once", compile_and_run(
        "int main() { int a[2]; int i=0; a[0]=7; a[i++] &= 6; return a[0]+i; }") == 7);
    check("bitwise compound evaluates pointer expression once", [&]() {
        auto r = compile_and_run("int g; int calls; int* f() { calls=calls+1; return &g; } int main() { g=3; *f() <<= 2; return g+calls; }");
        if (!(r == 13)) std::cout << "    result=" << r.value << " error=" << r.error_code << "\n";
        return r == 13;
    }());
    check("bitwise compound expression converts to narrow type", compile_and_run(
        "int main() { unsigned char x=128; int y=(x <<= 1); return x==0 && y==0; }") == 1);
    check("bitwise operations reject floats", compile_and_run(
        "int main() { return 1.0 & 1; }").status == RunStatus::SemanticError);
    check("bitwise compound rejects const", compile_and_run(
        "int main() { const int x=1; x |= 1; return 0; }").status == RunStatus::SemanticError);
    check("negative shift traps", compile_and_run("int main() { int n=-1; return 1 << n; }").status == RunStatus::VmError);
    check("oversized shift traps", compile_and_run("int main() { int n=32; return 1 << n; }").status == RunStatus::VmError);
    check("hex octal binary and suffix literals", compile_and_run(
        "int main() { return 0x20 + 010 + 0b10 + 2u == 44 && sizeof(1LL)==8 && sizeof(1L)==4; }") == 1);
    check("hex unsigned type and full 64-bit literal", compile_and_run(
        "int main() { return 0xffffffff > 0 && 0xffffffffffffffffULL > 0x7fffffffffffffffLL; }") == 1);
    check("wide unsigned decimal literal", compile_and_run(
        "int main() { return 18446744073709551615ULL == 0xffffffffffffffffULL; }") == 1);
    check("numeric literal bases in array bounds", compile_and_run(
        "struct S { int a[0x10]; }; int main() { int a[010]; S s; return sizeof(a)==32 && sizeof(s.a)==64; }") == 1);
    check("invalid octal literal rejected", compile_and_run("int main() { return 09; }").status == RunStatus::ParseError);
    check("invalid suffix rejected", compile_and_run("int main() { return 12uuu; }").status == RunStatus::ParseError);
    check("integer literal overflow rejected", compile_and_run("int main() { return 18446744073709551616ULL; }").status == RunStatus::ParseError);
    check("floating exponent and hexadecimal float", compile_and_run(
        "int main() { return 1e2 + .25e1 == 102.5 && 0x1.5p5 == 42.0 && sizeof(1e1f)==4; }") == 1);
    check("malformed exponent rejected", compile_and_run("int main() { return 1e+; }").status == RunStatus::ParseError);
    check("hex and octal character escapes", compile_and_run(
        R"(int main() { return '\x2a' == 42 && '\052' == 42 && '\a' == 7; })") == 1);
    check("string escapes and adjacent string literals", compile_and_run(
        R"(int main() { char* p="A\x42" "\103\0D"; return p[0]==65 && p[1]==66 && p[2]==67 && p[3]==0 && p[4]==68; })") == 1);
    check("unknown escape rejected", compile_and_run(R"(int main() { return '\q'; })").status == RunStatus::ParseError);
    check("empty hex escape rejected", compile_and_run(R"(int main() { return '\x'; })").status == RunStatus::ParseError);

    cleanup_test_dir();

    return 0;
}