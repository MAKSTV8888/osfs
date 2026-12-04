#include "test_helpers.h"

using namespace test;

int run_extern_tests() {
    std::cout << "\n=== Extern Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // ---- Extern ----
    std::cout << "\n-- Extern --\n";

    check("extern function declaration parses", [&]() {
        oscc::frontend::Lexer lexer(
            R"(
                extern int add(int a, int b);

                int main() {
                    return 0;
                }
            )",
            "<test>"
        );

        std::vector<oscc::frontend::Token> tokens;
        while (true) {
            oscc::frontend::Token token = lexer.get_next_token();
            tokens.push_back(token);
            if (token.type == oscc::frontend::TokenType::END_OF_FILE) {
                break;
            }
        }

        oscc::frontend::Parser parser(std::move(tokens));
        auto program = parser.parse_program();

        if (parser.has_errors()) {
            return false;
        }

        if (program->functions.size() != 2) {
            return false;
        }

        return program->functions[0]->is_extern && program->functions[0]->name == "add" &&
               program->functions[0]->body == nullptr && !program->functions[1]->is_extern &&
               program->functions[1]->name == "main";
    }());

    check("extern global declaration parses", [&]() {
        oscc::frontend::Lexer lexer(
            R"(
                extern int counter;

                int main() {
                    return 0;
                }
            )",
            "<test>"
        );

        std::vector<oscc::frontend::Token> tokens;
        while (true) {
            oscc::frontend::Token token = lexer.get_next_token();
            tokens.push_back(token);
            if (token.type == oscc::frontend::TokenType::END_OF_FILE) {
                break;
            }
        }

        oscc::frontend::Parser parser(std::move(tokens));
        auto program = parser.parse_program();

        if (parser.has_errors()) {
            return false;
        }

        if (program->globals.size() != 1) {
            return false;
        }

        return program->globals[0]->is_extern && program->globals[0]->name == "counter" &&
               program->globals[0]->initializer == nullptr;
    }());

    check("extern global with initializer defines the object", compile_and_run(R"(
        extern int counter = 42; int main(void) { return counter; }
    )") == 42);

    check("extern function definition is supported", compile_and_run(R"(
        extern int f(void) { return 42; } int main(void) { return f(); }
    )") == 42);
    check("extern definition can follow static function prototype", compile_and_run(R"(
        static int f(void); extern int f(void) { return 42; } int main(void) { return f(); }
    )") == 42);
    check("extern definition can return pointer to array", compile_and_run(R"(
        int a[2]={20,22}; extern int (*f(void))[2] { return &a; }
        int main(void) { return (*f())[0]+(*f())[1]; }
    )") == 42);
    check("extern function not generated in bytecode", compile_and_run(R"(
            extern int add(int a, int b);

            int main() {
                return 0;
            }
        )") == 0);

    check("ordinary prototypes with unnamed parameters and void", compile_and_run(R"(
        int add(int, int); int get_value(void);
        int main(void) { return add(get_value(), 2); }
        int get_value(void) { return 40; }
        int add(int a, int b) { return a + b; }
    )") == 42);

    check("unused import does not shift direct function indices", compile_and_run(R"(
        int missing(int); int helper(void) { return 42; }
        int main(void) { return helper(); }
    )") == 42);

    check(
        "direct image rejects referenced import, even with global init",
        compile_and_run(R"(
        int missing(void); int global = 1; int main(void) { return missing(); }
    )")
                .status == RunStatus::ImageError
    );

    check(
        "incompatible prototype is diagnosed",
        compile_and_run(R"(
        int f(int); int f(double x) { return 0; } int main(void) { return 0; }
    )")
                .status == RunStatus::ParseError
    );

    check(
        "definition parameters need names",
        compile_and_run(R"(
        int f(int) { return 0; } int main(void) { return 0; }
    )")
                .status == RunStatus::SemanticError
    );

    check("array parameters decay to pointers", compile_and_run(R"(
        int sum(int values[], int n) { return values[0] + values[n-1]; }
        int main(void) { int a[2]; a[0]=10; a[1]=32; return sum(a,2); }
    )") == 42);

    check("declaration groups preserve scope", compile_and_run(R"(
        int main(void) { int x=3, y=x+1; for (int a=1, b=2; a<2; a=a+1) y=y+b; return y; }
    )") == 6);

    check(
        "duplicate names in declaration group rejected",
        compile_and_run(R"(
        int main(void) { int x=1, x=2; return x; }
    )")
                .status == RunStatus::SemanticError
    );

    check("independent local and global declarators", compile_and_run(R"(
        int global = 40, *gp = &global, slots[3];
        int main(void) { int x = 2, *p = &x, a[2]; a[1] = *p; return *gp + a[1]; }
    )") == 42);

    check("compatible repeated extern and definition", compile_and_run(R"(
        extern int x; extern int x; int x=42; extern int x;
        int main(void) { return x; }
    )") == 42);
    check("repeated tentative definitions share a global", compile_and_run(R"(
        int x; int x; int x=42; int x; int main(void) { return x; }
    )") == 42);
    check("extern initialized definition supersedes tentative", compile_and_run(R"(
        int x; extern int x=42; int main(void) { return x; }
    )") == 42);
    check("static object and extern retain internal linkage", compile_and_run(R"(
        static int x=42; extern int x; int main(void) { return x; }
    )") == 42);
    check("external then static global rejected", compile_and_run(R"(
        extern int x; static int x; int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("internal then ordinary external global rejected", compile_and_run(R"(
        static int x; int x; int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("conflicting global types rejected", compile_and_run(R"(
        extern int x; double x; int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("conflicting global const qualifiers rejected", compile_and_run(R"(
        extern const int x; int x; int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("conflicting global array bounds rejected", compile_and_run(R"(
        extern int a[]; extern int a[2]; int a[3]; int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("multiple initialized global definitions rejected", compile_and_run(R"(
        int x=1; int x=2; int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("function and global object conflict rejected", compile_and_run(R"(
        int x(void); int x; int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("tentative incomplete global array becomes one element", compile_and_run(R"(
        int a[]; int main(void) { a[0]=42; return a[0]; }
    )") == 42);
    check("static incomplete tentative array rejected", compile_and_run(R"(
        static int a[]; static int a[3]; int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("static incomplete redeclaration inherits known bound", compile_and_run(R"(
        static int a[2]; static int a[]; int main(void) { a[1]=42; return a[1]; }
    )") == 42);
    check("nested array pointer redeclarations retain full bound", compile_and_run(R"(
        int a[3]={10,20,12}; extern int (*p)[]; int (*p)[3]=&a; extern int (*p)[];
        int main(void) { return (*p)[0]+(*p)[1]+(*p)[2]; }
    )") == 42);
    check("nested pointer full bounds remain conflicting", compile_and_run(R"(
        extern int (*p)[]; extern int (*p)[2]; extern int (*p)[3]; int main(void) { return 0; }
    )").status == RunStatus::ParseError);
    check("repeated global multidimensional array declarations merge", compile_and_run(R"(
        extern int a[][3]; extern int a[2][3]; int a[2][3]={{1,2,3},{10,20,12}};
        int main(void) { return a[1][0]+a[1][1]+a[1][2]; }
    )") == 42);
    check("array initializer uses previously declared bound", compile_and_run(R"(
        extern int a[3]; int a[]={40,2}; int main(void) { return sizeof(a)+a[0]+a[1]-12; }
    )") == 42);
    check("known global bound survives later incomplete declaration", compile_and_run(R"(
        int a[3]; extern int a[]; static_assert(sizeof(a)==12); int main(void) { return 42; }
    )") == 42);
    check("sizeof before completing extern array rejected", compile_and_run(R"(
        extern int a[]; int f(void) { return sizeof(a); } int a[3]; int main(void) { return 0; }
    )").status == RunStatus::SemanticError);
    check("sizeof after completing extern array accepted", compile_and_run(R"(
        extern int a[]; int a[3]; int f(void) { return sizeof(a); } int main(void) { return f()+30; }
    )") == 42);
    check("incomplete array remains incomplete in earlier global initializer", compile_and_run(R"(
        extern int a[]; int size=sizeof(a); int a[3]; int main(void) { return 0; }
    )").status == RunStatus::SemanticError);
    check("global definition initializers retain source order", compile_and_run(R"(
        extern int x; int y=40; int x=y+2; int main(void) { return x; }
    )") == 42);
    check("global before its first declaration is not visible", compile_and_run(R"(
        int f(void) { return x; } int x=42; int main(void) { return f(); }
    )").status == RunStatus::SemanticError);
    check("initializer exceeding prior array bound rejected", compile_and_run(R"(
        extern int a[2]; int a[]={1,2,3}; int main(void) { return 0; }
    )").status == RunStatus::SemanticError);
    check("tentative const global is zero initialized", compile_and_run(R"(
        const int x; int main(void) { return x+42; }
    )") == 42);

    cleanup_test_dir();

    return 0;
}