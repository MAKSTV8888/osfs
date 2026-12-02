#include "test_helpers.h"

using namespace test;

int run_parser_tests() {
    std::cout << "\n=== Parser Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // ---- Parser Multi-Error ----
    std::cout << "\n-- Parser Multi-Error --\n";

    check("parser collects multiple errors",
        [&]() {
            oscc::frontend::Lexer lexer(R"(
                int main() {
                    int x = ;
                    int y = ;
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
            parser.parse_program();

            return parser.get_errors().size() >= 2;
        }());

    check("parser recovers after bad statement",
        [&]() {
            oscc::frontend::Lexer lexer(R"(
                int main() {
                    @@@;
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

            return parser.has_errors() && program != nullptr;
        }());

    check("parser recovers after bad top-level",
        [&]() {
            oscc::frontend::Lexer lexer(R"(
                @@@ bad;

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

            return parser.has_errors() &&
                program != nullptr &&
                !program->functions.empty();
        }());

    check("parser collects errors from multiple functions",
        [&]() {
            oscc::frontend::Lexer lexer(R"(
                int foo() {
                    int x = ;
                    return 0;
                }

                int bar() {
                    int y = ;
                    return 0;
                }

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
            parser.parse_program();

            return parser.get_errors().size() >= 2;
        }());

    check("static local not reinitialized after zero",
        compile_and_run(R"(
            int next() {
                static int x = 5;
                int old = x;
                x = 0;
                return old;
            }

            int main() {
                return next() + next() * 10;
            }
        )") == 5);

    check("parser does not hang on extra closing brace after if",
        [&]() {
            oscc::frontend::Lexer lexer(R"(
                int fib(int n) {
                    if (n <= 1)
                        return n;
                    }
                    return fib(n - 1) + fib(n - 2);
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

            return program != nullptr && parser.has_errors();
        }());

    check("parser recovers from top-level return and reaches next function",
        [&]() {
            oscc::frontend::Lexer lexer(R"(
                return 1;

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

            return parser.has_errors() &&
                program != nullptr &&
                !program->functions.empty();
        }());

    check("parser recovers from top-level break and reaches next function",
        [&]() {
            oscc::frontend::Lexer lexer(R"(
                break;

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

            return parser.has_errors() &&
                program != nullptr &&
                !program->functions.empty();
        }());

    check("parser recovers from top-level continue and reaches next function",
        [&]() {
            oscc::frontend::Lexer lexer(R"(
                continue;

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

            return parser.has_errors() &&
                program != nullptr &&
                !program->functions.empty();
        }());

    // ---- Type Prefix ----
    std::cout << "\n-- Type Prefix --\n";

    check("struct keyword in variable declaration",
        compile_and_run(R"(
            struct Point {
                int x;
                int y;
            };

            int main() {
                struct Point p;
                p.x = 3;
                p.y = 4;
                return p.x + p.y;
            }
        )") == 7);

    check("enum keyword in variable declaration",
        compile_and_run(R"(
            enum Color {
                RED,
                GREEN,
                BLUE
            };

            int main() {
                enum Color c = GREEN;
                return c;
            }
        )") == 1);

    check("typedef with struct keyword",
        compile_and_run(R"(
            struct Vec2 {
                int x;
                int y;
            };

            typedef struct Vec2 Vector;

            int main() {
                Vector v;
                v.x = 10;
                v.y = 20;
                return v.x + v.y;
            }
        )") == 30);

    cleanup_test_dir();

    return 0;
}