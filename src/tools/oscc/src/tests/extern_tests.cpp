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

    cleanup_test_dir();

    return 0;
}