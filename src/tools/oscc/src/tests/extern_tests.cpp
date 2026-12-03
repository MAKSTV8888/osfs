#include "test_helpers.h"

using namespace test;

int run_extern_tests() {
    std::cout << "\n=== Extern Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // ---- Extern ----
    std::cout << "\n-- Extern --\n";

    check("extern function declaration parses",
        [&]() {
            oscc::frontend::Lexer lexer(R"(
                extern int add(int a, int b);

                int main() {
                    return 0;
                }
            )", "<test>");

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

            return program->functions[0]->is_extern &&
                program->functions[0]->name == "add" &&
                program->functions[0]->body == nullptr &&
                !program->functions[1]->is_extern &&
                program->functions[1]->name == "main";
        }());

    check("extern global declaration parses",
        [&]() {
            oscc::frontend::Lexer lexer(R"(
                extern int counter;

                int main() {
                    return 0;
                }
            )", "<test>");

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

            return program->globals[0]->is_extern &&
                program->globals[0]->name == "counter" &&
                program->globals[0]->initializer == nullptr;
        }());

    check("extern global with initializer is error",
        [&]() {
            oscc::frontend::Lexer lexer(R"(
                extern int counter = 5;

                int main() {
                    return 0;
                }
            )", "<test>");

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
                return true;
            }

            oscc::semantic::SemanticAnalyzer semantic(false);
            bool ok = semantic.analyze(*program, "<test>");

            return !ok;
        }());

    check("extern function not generated in bytecode",
        compile_and_run(R"(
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

    check("direct image rejects referenced import, even with global init", compile_and_run(R"(
        int missing(void); int global = 1; int main(void) { return missing(); }
    )").status == RunStatus::ImageError);

    check("incompatible prototype is diagnosed", compile_and_run(R"(
        int f(int); int f(double x) { return 0; } int main(void) { return 0; }
    )").status == RunStatus::ParseError);

    check("definition parameters need names", compile_and_run(R"(
        int f(int) { return 0; } int main(void) { return 0; }
    )").status == RunStatus::SemanticError);

    check("array parameters decay to pointers", compile_and_run(R"(
        int sum(int values[], int n) { return values[0] + values[n-1]; }
        int main(void) { int a[2]; a[0]=10; a[1]=32; return sum(a,2); }
    )") == 42);

    check("declaration groups preserve scope", compile_and_run(R"(
        int main(void) { int x=3, y=x+1; for (int a=1, b=2; a<2; a=a+1) y=y+b; return y; }
    )") == 6);

    check("duplicate names in declaration group rejected", compile_and_run(R"(
        int main(void) { int x=1, x=2; return x; }
    )").status == RunStatus::SemanticError);

    check("independent local and global declarators", compile_and_run(R"(
        int global = 40, *gp = &global, slots[3];
        int main(void) { int x = 2, *p = &x, a[2]; a[1] = *p; return *gp + a[1]; }
    )") == 42);

    cleanup_test_dir();

    return 0;
}