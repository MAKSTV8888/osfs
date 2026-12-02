#include "test_helpers.h"

#include <oscc/codegen/object_writer.h>
#include <oscc/linker/linker.h>

using namespace test;

namespace {

    struct CompiledModule {
        oscc::vm::BytecodeModule module;
        std::unique_ptr<oscc::frontend::Program> program;
        std::vector<std::string> string_table;
        bool success;
    };

    CompiledModule compile_module(const std::string& code) {
        CompiledModule result{};
        result.success = false;

        oscc::frontend::Lexer lexer(code, "<test>");

        std::vector<oscc::frontend::Token> tokens;
        while (true) {
            oscc::frontend::Token token = lexer.get_next_token();
            tokens.push_back(token);
            if (token.type == oscc::frontend::TokenType::END_OF_FILE) {
                break;
            }
        }

        oscc::frontend::Parser parser(std::move(tokens));
        result.program = parser.parse_program();

        if (parser.has_errors()) {
            std::cout << "    [ERROR] parse failed\n";
            for (const auto& err : parser.get_errors()) {
                std::cout << "      " << err.message << "\n";
            }
            return result;
        }

        oscc::semantic::SemanticAnalyzer semantic;
        if (!semantic.analyze(*result.program, "<test>")) {
            std::cout << "    [ERROR] semantic failed\n";
            for (const auto& err : semantic.get_errors()) {
                std::cout << "      " << err.message << "\n";
            }
            return result;
        }

        oscc::codegen::BytecodeGenerator generator;
        result.module = generator.generate(*result.program);
        result.string_table = generator.get_string_table();
        result.success = true;

        return result;
    }

    std::vector<uint8_t> write_object(const CompiledModule& compiled) {
        oscc::codegen::ObjectWriter writer;
        return writer.write_object(compiled.module, *compiled.program, compiled.string_table);
    }

    RunResult link_and_run(const std::vector<std::vector<uint8_t>>& objects) {
        test_output().clear();

        // Write temp .cpo files
        std::vector<std::string> paths;
        for (size_t i = 0; i < objects.size(); ++i) {
            std::string path = test_file_path("link_test_" + std::to_string(i) + ".cpo");
            std::ofstream out(path, std::ios::binary);
            out.write(reinterpret_cast<const char*>(objects[i].data()), objects[i].size());
            out.close();
            paths.push_back(std::move(path));
        }

        oscc::linker::Linker linker;
        std::vector<uint8_t> image = linker.link(paths);

        // Cleanup temp files
        for (const auto& path : paths) {
            std::filesystem::remove(path);
        }

        if (linker.has_errors()) {
            std::cout << "    [ERROR] link failed\n";
            for (const auto& err : linker.get_errors()) {
                std::cout << "      " << err << "\n";
            }
            return { RunStatus::LinkError, 0, 0 };
        }

        return run_image(image);
    }

    bool link_fails(const std::vector<std::vector<uint8_t>>& objects, const std::string& expected_error) {
        std::vector<std::string> paths;
        for (size_t i = 0; i < objects.size(); ++i) {
            std::string path = test_file_path("link_test_" + std::to_string(i) + ".cpo");
            std::ofstream out(path, std::ios::binary);
            out.write(reinterpret_cast<const char*>(objects[i].data()), objects[i].size());
            out.close();
            paths.push_back(std::move(path));
        }

        oscc::linker::Linker linker;
        linker.link(paths);

        for (const auto& path : paths) {
            std::filesystem::remove(path);
        }

        if (!linker.has_errors()) {
            return false;
        }

        for (const auto& err : linker.get_errors()) {
            if (err.find(expected_error) != std::string::npos) {
                return true;
            }
        }

        return false;
    }

} // namespace

int run_linker_tests() {
    std::cout << "\n=== Linker Tests ===\n\n";

    cleanup_test_dir();
    write_test_file("dummy", "");

    // ---- Basic link ----
    std::cout << "-- Basic Link --\n";

    check("link two modules with extern function",
        [&]() {
            auto math = compile_module(R"(
                int add(int a, int b) {
                    return a + b;
                }
            )");

            auto main_mod = compile_module(R"(
                extern int add(int a, int b);

                int main() {
                    return add(2, 3);
                }
            )");

            if (!math.success || !main_mod.success) return false;

            auto math_obj = write_object(math);
            auto main_obj = write_object(main_mod);

            return link_and_run({ math_obj, main_obj }) == 5;
        }());

    check("link with multiple functions",
        [&]() {
            auto math = compile_module(R"(
                int add(int a, int b) {
                    return a + b;
                }

                int multiply(int a, int b) {
                    return a * b;
                }
            )");

            auto main_mod = compile_module(R"(
                extern int add(int a, int b);
                extern int multiply(int a, int b);

                int main() {
                    return add(2, 3) + multiply(4, 5);
                }
            )");

            if (!math.success || !main_mod.success) return false;

            auto math_obj = write_object(math);
            auto main_obj = write_object(main_mod);

            return link_and_run({ math_obj, main_obj }) == 25;
        }());

    check("link three modules",
        [&]() {
            auto mod_a = compile_module(R"(
                int get_ten() {
                    return 10;
                }
            )");

            auto mod_b = compile_module(R"(
                int get_twenty() {
                    return 20;
                }
            )");

            auto main_mod = compile_module(R"(
                extern int get_ten();
                extern int get_twenty();

                int main() {
                    return get_ten() + get_twenty();
                }
            )");

            if (!mod_a.success || !mod_b.success || !main_mod.success) return false;

            auto obj_a = write_object(mod_a);
            auto obj_b = write_object(mod_b);
            auto main_obj = write_object(main_mod);

            return link_and_run({ obj_a, obj_b, main_obj }) == 30;
        }());

    // ---- Link errors ----
    std::cout << "\n-- Link Errors --\n";

    check("link error: undefined symbol",
        [&]() {
            auto main_mod = compile_module(R"(
                extern int missing_func();

                int main() {
                    return missing_func();
                }
            )");

            if (!main_mod.success) return false;

            auto main_obj = write_object(main_mod);

            return link_fails({ main_obj }, "undefined symbol");
        }());

    check("link error: no main",
        [&]() {
            auto mod = compile_module(R"(
                int helper() {
                    return 42;
                }
            )");

            if (!mod.success) return false;

            auto obj = write_object(mod);

            return link_fails({ obj }, "main");
        }());

    check("link error: duplicate symbol",
        [&]() {
            auto mod_a = compile_module(R"(
                int foo() {
                    return 1;
                }
            )");

            auto mod_b = compile_module(R"(
                int foo() {
                    return 2;
                }
            )");

            if (!mod_a.success || !mod_b.success) return false;

            auto obj_a = write_object(mod_a);
            auto obj_b = write_object(mod_b);

            return link_fails({ obj_a, obj_b }, "duplicate symbol");
        }());

    check("link error: undefined global variable",
        [&]() {
            auto main_mod = compile_module(R"(
                extern int missing_var;

                int main() {
                    return missing_var;
                }
            )");

            if (!main_mod.success) return false;

            auto main_obj = write_object(main_mod);

            return link_fails({ main_obj }, "undefined symbol");
        }());

    check("link error: duplicate global variable",
        [&]() {
            auto mod_a = compile_module(R"(
                int shared_var = 1;
            )");

            auto mod_b = compile_module(R"(
                int shared_var = 2;

                int main() {
                    return 0;
                }
            )");

            if (!mod_a.success || !mod_b.success) return false;

            auto obj_a = write_object(mod_a);
            auto obj_b = write_object(mod_b);

            return link_fails({ obj_a, obj_b }, "duplicate symbol");
        }());

    // ---- Globals and Strings ----
    std::cout << "\n-- Globals and Strings --\n";

    check("link modules with extern global variable",
        [&]() {
            auto mod_a = compile_module(R"(
                int shared_val = 42;
            )");

            auto main_mod = compile_module(R"(
                extern int shared_val;

                int main() {
                    return shared_val;
                }
            )");

            if (!mod_a.success || !main_mod.success) return false;

            auto obj_a = write_object(mod_a);
            auto main_obj = write_object(main_mod);

            return link_and_run({ obj_a, main_obj }) == 42;
        }());

    check("link modules modifying shared global variable",
        [&]() {
            auto mod_a = compile_module(R"(
                int counter = 10;
                void inc_counter() {
                    counter = counter + 5;
                }
            )");

            auto main_mod = compile_module(R"(
                extern int counter;
                extern void inc_counter();

                int main() {
                    inc_counter();
                    return counter;
                }
            )");

            if (!mod_a.success || !main_mod.success) return false;

            auto obj_a = write_object(mod_a);
            auto main_obj = write_object(main_mod);

            return link_and_run({ obj_a, main_obj }) == 15;
        }());

    check("link modules passing string pointers",
        [&]() {
            auto mod_a = compile_module(R"(
                char* get_message() {
                    return "hello";
                }
            )");

            auto main_mod = compile_module(R"(
                extern char* get_message();

                int main() {
                    char* msg = get_message();
                    return msg[1]; // 'e' -> ASCII 101
                }
            )");

            if (!mod_a.success || !main_mod.success) return false;

            auto obj_a = write_object(mod_a);
            auto main_obj = write_object(main_mod);

            return link_and_run({ obj_a, main_obj }) == 101;
        }());

    check("link modules with multiple strings",
        [&]() {
            auto mod_a = compile_module(R"(
                char* get_a() {
                    return "test";
                }
            )");

            auto main_mod = compile_module(R"(
                extern char* get_a();
                char* get_b() {
                    return "test";
                }

                int main() {
                    char* a = get_a();
                    char* b = get_b();
                    // a[0] = 't' (116), b[1] = 'e' (101) => 217
                    return a[0] + b[1];
                }
            )");

            if (!mod_a.success || !main_mod.success) return false;

            auto obj_a = write_object(mod_a);
            auto main_obj = write_object(main_mod);

            return link_and_run({ obj_a, main_obj }) == 217;
        }());

    cleanup_test_dir();

    return 0;
}