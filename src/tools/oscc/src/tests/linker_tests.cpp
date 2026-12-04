#include "test_helpers.h"

#include <oscc/codegen/object_writer.h>
#include <oscc/codegen/app_writer.h>
#include <shared/app_format.h>
#include <oscc/codegen/object_format.h>
#include <oscc/codegen/abi_signature.h>
#include <oscc/linker/linker.h>
#include <runtime/image.h>

#include <cstring>

using namespace test;

namespace {

    struct CompiledModule {
        oscc::vm::BytecodeModule module;
        std::unique_ptr<oscc::frontend::Program> program;
        std::vector<std::string> string_table;
        bool success;
    };

    CompiledModule compile_tokens(std::vector<oscc::frontend::Token> tokens, const std::string& file) {
        CompiledModule result{};
        result.success = false;
        oscc::frontend::Parser parser(std::move(tokens));
        result.program = parser.parse_program();
        if (parser.has_errors()) {
            for (const auto& error : parser.get_errors()) {
                std::cout << "    [ERROR] parse: " << error.message << "\n";
            }
            return result;
        }
        oscc::semantic::SemanticAnalyzer semantic(false);
        if (!semantic.analyze(*result.program, file)) {
            for (const auto& error : semantic.get_errors()) {
                std::cout << "    [ERROR] semantic: " << error.message << "\n";
            }
            return result;
        }
        oscc::codegen::BytecodeGenerator generator;
        result.module = generator.generate(*result.program);
        result.string_table = generator.get_string_table();
        result.success = true;
        return result;
    }

    CompiledModule compile_module(const std::string& code) {
        oscc::frontend::Lexer lexer(code, "<test>");
        std::vector<oscc::frontend::Token> tokens;
        while (true) {
            auto token = lexer.get_next_token();
            tokens.push_back(token);
            if (token.type == oscc::frontend::TokenType::END_OF_FILE) {
                break;
            }
        }
        return compile_tokens(std::move(tokens), "<test>");
    }

    CompiledModule compile_preprocessed_file(const std::string& relative_path) {
        const std::string file = test_file_path(relative_path);
        oscc::frontend::Preprocessor preprocessor(test_file_path("sysroot"));
        if (!preprocessor.process(file)) {
            for (const auto& error : preprocessor.get_errors()) {
                std::cout << "    [ERROR] preprocess: " << error.message << "\n";
            }
            return {};
        }
        return compile_tokens(preprocessor.get_tokens(), file);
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
    check("linked goto comma and switch retain control flow", [] {
        auto a = compile_module(R"(
            long long wide(void) { return 4294967296; }
        )");
        auto b = compile_module(R"(
            long long wide(void);
            int main() { int x = 0; goto start; again: x += 21; start:
                switch (wide()) { case 4294967296: if (x < 42) goto again; break;
                    default: x = 1; } return (x += 1, x - 1); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked brace-elided aggregate initializer", [] {
        auto a = compile_module(R"(
            struct S { int a[2]; int b; }; int get(struct S s) { return s.a[0] + s.a[1] + s.b; }
        )");
        auto b = compile_module(R"(
            struct S { int a[2]; int b; }; int get(struct S s);
            int main() { struct S s = {10, 20, 12}; return get(s); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked global nested designator continuation", [] {
        auto a = compile_module(R"(
            struct P { int x; int y; }; struct S { struct P p; int z; };
            struct S s = { .p.x = 10, 20, 12 }; int get(void) { return s.p.x + s.p.y + s.z; }
        )");
        auto b = compile_module("int get(void); int main() { return get(); }");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked global nested initializer replacement", [] {
        auto a = compile_module(R"(
            int a[2][2] = { [0] = {1, 20}, [0] = {42} };
            int get(void) { return a[0][0] + a[0][1]; }
        )");
        auto b = compile_module("int get(void); int main() { return get(); }");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked inferred struct array with nested designator", [] {
        auto a = compile_module(R"(
            struct P { int x; int y; }; struct P a[] = {[0].y = 20, 22};
            int get(void) { return sizeof(a) == 16 ? a[0].y + a[1].x : 0; }
        )");
        auto b = compile_module("int get(void); int main() { return get(); }");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked file scope compound literals retain private storage", [] {
        auto a = compile_module(R"(
            struct P { int x; int y; }; int *numbers = (int[]){3, 4, 5, 6};
            struct P *pair = &(struct P){20, 22};
            int total(void) { return numbers[2] + numbers[3] + pair->x + pair->y - 11; }
        )");
        auto b = compile_module("int total(void); int main() { return total(); }");
        return a.success && b.success && link_and_run({ write_object(b), write_object(a) }) == 42;
    }());
    check("linked function pointer array rejects different signature", [] {
        auto a = compile_module("int f(int n) { return n; } int (*callbacks[2])(int) = {f, f};");
        auto b = compile_module("extern int (*callbacks[2])(long); int main(void) { return 0; }");
        return a.success && b.success && link_fails({write_object(a), write_object(b)}, "ABI signature mismatch");
    }());
    check("linked grouped pointer and function declarators", [] {
        auto a = compile_module(R"(
            int add(int n) { return n + 1; } int (*fn)(int) = add, value = 41;
        )");
        auto b = compile_module(R"(
            extern int value, (*fn)(int); int main(void) { return fn(value); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked function returns pointer to array", [] {
        auto a = compile_module(R"(
            int v[3] = {10,20,12}; int (*factory(void))[3] { return &v; }
        )");
        auto b = compile_module(R"(
            typedef int (*Row)[3]; Row factory(void);
            int main(void) { Row r = factory(); return (*r)[0] + (*r)[1] + (*r)[2]; }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked function returns function pointer", [] {
        auto a = compile_module(R"(
            int f(int n) { return n + 1; } int (*factory(void))(int) { return f; }
        )");
        auto b = compile_module(R"(
            typedef int (*Fn)(int); Fn factory(void); int main(void) { return factory()(41); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked factory return array bound mismatch rejected", [] {
        auto a = compile_module("int v[3]; int (*factory(void))[3] { return &v; }");
        auto b = compile_module("int (*factory(void))[2]; int main(void) { factory(); return 0; }");
        return a.success && b.success && link_fails({write_object(a), write_object(b)}, "ABI signature mismatch");
    }());
    check("linked function typedef prototype matches ordinary definition", [] {
        auto a = compile_module("int add(int n) { return n+1; }");
        auto b = compile_module("typedef int Fn(int); Fn add; int main(void) { return add(41); }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("linked function typedef mismatched signature rejected", [] {
        auto a = compile_module("int add(int n) { return n+1; }");
        auto b = compile_module("typedef int Fn(long); Fn add; int main(void) { return add(41); }");
        return a.success && b.success && link_fails({write_object(a), write_object(b)}, "ABI signature mismatch");
    }());
    check("linked recursive function return matches typedef prototype", [] {
        auto a = compile_module(R"(
            int a[3]={10,20,12}; int (*rows[2])[3]={0,&a};
            int (*(*factory(void))[2])[3] { return &rows; }
        )");
        auto b = compile_module(R"(
            typedef int (*Row)[3]; typedef Row Grid[2]; Grid *factory(void);
            int main(void) { Grid *p=factory(); return (*(*p)[1])[0]+(*(*p)[1])[1]+(*(*p)[1])[2]; }
        )");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("linked array of pointers to arrays global", [] {
        auto a = compile_module("int a[3]={10,20,12}; int (*rows[2])[3]={0,&a};");
        auto b = compile_module(R"(
            typedef int (*Row)[3]; extern Row rows[2];
            int main(void) { return sizeof(rows)==16 ? (*rows[1])[0]+(*rows[1])[1]+(*rows[1])[2] : 0; }
        )");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("linked pointer-to-array parameter preserves nested pointer layers", [] {
        auto a = compile_module(R"(
            typedef int (*Row)[3]; typedef Row Grid[2];
            int sum(Grid *g) { return (*(*g)[1])[0]+(*(*g)[1])[1]+(*(*g)[1])[2]; }
        )");
        auto b = compile_module(R"(
            typedef int A[3]; typedef A *Grid[2]; int sum(Grid *g);
            int main(void) { int a[3]={10,20,12}; Grid g={0,&a}; return sum(&g); }
        )");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("linker rejects different ordering of array pointer layers", [] {
        auto a = compile_module(R"(
            typedef int (*Row)[3]; typedef Row Grid[2]; int sum(Grid *g) { return 0; }
        )");
        auto b = compile_module(R"(
            typedef int *Ptrs[3]; typedef Ptrs Other[2]; int sum(Other *g);
            int main(void) { Other x; return sum(&x); }
        )");
        return a.success && b.success && link_fails({write_object(a), write_object(b)}, "ABI signature mismatch");
    }());
    check("linked typedef array parameter ABI matches direct declarator", [] {
        auto a = compile_module(R"(
            typedef int Matrix[2][3]; int sum(Matrix m) { return m[1][0]+m[1][1]+m[1][2]; }
        )");
        auto b = compile_module(R"(
            int sum(int m[][3]); int main(void) { int m[2][3]={{1,2,3},{10,20,12}}; return sum(m); }
        )");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("linked incomplete array typedef parameter adjusts to pointer", [] {
        auto a = compile_module("typedef int A[]; int sum(A a) { return a[0]+a[1]+a[2]; }");
        auto b = compile_module("int sum(int *p); int main(void) { int a[3]={10,20,12}; return sum(a); }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("merged global definition exports one complete array", [] {
        auto a = compile_module("extern int a[]; int a[3]; int a[3]={10,20,12}; extern int a[];");
        auto b = compile_module("extern int a[3]; int main(void) { return a[0]+a[1]+a[2]; }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("merged global imports preserve complete array bound", [] {
        auto a = compile_module("int a[3]={10,20,12};");
        auto b = compile_module("extern int a[]; extern int a[2]; int main(void) { return a[0]; }");
        return a.success && b.success && link_fails({write_object(a), write_object(b)}, "global storage size mismatch");
    }());
    check("merged static and extern object remains private", [] {
        auto a = compile_module("static int a=40; extern int a; int f(void) { return a; }");
        auto b = compile_module("int a=2; int f(void); int main(void) { return a+f(); }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("extern function definition exports normally", [] {
        auto a = compile_module("extern int f(void) { return 42; }");
        auto b = compile_module("extern int f(void); int main(void) { return f(); }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("extern function definition inherits static prototype", [] {
        auto a = compile_module("static int f(void); extern int f(void) { return 40; } int g(void) { return f(); }");
        auto b = compile_module("int f(void) { return 2; } int g(void); int main(void) { return f()+g(); }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("extern with initializer exports a definition", [] {
        auto a = compile_module("extern int a; extern int a=42;");
        auto b = compile_module("extern int a; int main(void) { return a; }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("linked u8 initialized array matches incomplete import", [] {
        auto a = compile_module(R"(char text[]=u8"\u00e9!";)");
        auto b = compile_module(R"(extern char text[]; int main(void) {
            return (unsigned char)text[0]==0xc3 && (unsigned char)text[1]==0xa9 && text[2]=='!' ? 42 : 0; })");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("linked extern incomplete array reads complete definition", [] {
        auto a = compile_module("int a[3]={10,20,12};");
        auto b = compile_module("extern int a[]; int main(void) { return a[0]+a[1]+a[2]; }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("linked extern incomplete array typedef reads complete definition", [] {
        auto a = compile_module("int a[3]={10,20,12};");
        auto b = compile_module("typedef int A[]; extern A a; int main(void) { return a[0]+a[1]+a[2]; }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("linked extern incomplete multidimensional array", [] {
        auto a = compile_module("int m[2][3]={{1,2,3},{10,20,12}};");
        auto b = compile_module("extern int m[][3]; int main(void) { return m[1][0]+m[1][1]+m[1][2]; }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("linked extern incomplete array of structures", [] {
        auto a = compile_module("struct S { int a,b,c; }; struct S items[2]={{1,2,3},{10,20,12}};");
        auto b = compile_module("struct S { int a,b,c; }; extern struct S items[]; "
                                "int main(void) { return items[1].a+items[1].b+items[1].c; }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("incomplete array extern cannot bind scalar", [] {
        auto a = compile_module("int a=42;");
        auto b = compile_module("extern int a[]; int main(void) { return a[0]; }");
        return a.success && b.success && link_fails({write_object(a), write_object(b)}, "ABI signature mismatch");
    }());
    check("incomplete array extern rejects different element type", [] {
        auto a = compile_module("float a[3];");
        auto b = compile_module("extern int a[]; int main(void) { return a[0]; }");
        return a.success && b.success && link_fails({write_object(a), write_object(b)}, "ABI signature mismatch");
    }());
    check("incomplete array extern rejects incompatible inner bound", [] {
        auto a = compile_module("int m[2][3];");
        auto b = compile_module("extern int m[][2]; int main(void) { return m[0][0]; }");
        return a.success && b.success && link_fails({write_object(a), write_object(b)}, "ABI signature mismatch");
    }());
    check("linked incomplete array pointer parameter to complete definition", [] {
        auto a = compile_module("int sum(int (*p)[3]) { return (*p)[0]+(*p)[1]+(*p)[2]; }");
        auto b = compile_module("typedef int A[]; int sum(A *p); "
                                "int main(void) { int a[3]={10,20,12}; return sum(&a); }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("linked complete array pointer parameter to incomplete definition", [] {
        auto a = compile_module("typedef int A[]; int sum(A *p) { return (*p)[0]+(*p)[1]+(*p)[2]; }");
        auto b = compile_module("int sum(int (*p)[3]); "
                                "int main(void) { int a[3]={10,20,12}; return sum(&a); }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("nested callback pointer to incomplete array links", [] {
        auto a = compile_module("int invoke(int (*f)(int (*)[3]), int (*p)[3]) { return f(p); }");
        auto b = compile_module("int invoke(int (*f)(int (*)[]), int (*)[]); "
                                "int sum(int (*p)[]) { return (*p)[0]+(*p)[1]+(*p)[2]; } "
                                "int main(void) { int a[3]={10,20,12}; return invoke(sum,&a); }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("nested callback conflicting full array bounds do not link", [] {
        auto a = compile_module("int invoke(int (*f)(int (*)[3])) { return 0; }");
        auto b = compile_module("int invoke(int (*f)(int (*)[2])); "
                                "int sum(int (*p)[2]) { return 0; } "
                                "int main(void) { return invoke(sum); }");
        return a.success && b.success && link_fails({write_object(a), write_object(b)}, "ABI signature mismatch");
    }());
    check("composite function definition retains prior complete bound at link", [] {
        auto a = compile_module("int f(int (*p)[2]); int f(int (*p)[]) { return 0; }");
        auto b = compile_module("int f(int (*p)[3]); int main(void) { int a[3]; return f(&a); }");
        return a.success && b.success && link_fails({write_object(a), write_object(b)}, "ABI signature mismatch");
    }());
    check("composite import retains later complete bound at link", [] {
        auto a = compile_module("int f(int (*p)[3]) { return 0; }");
        auto b = compile_module("int f(int (*p)[]); int f(int (*p)[2]); "
                                "int main(void) { int a[2]; return f(&a); }");
        return a.success && b.success && link_fails({write_object(a), write_object(b)}, "ABI signature mismatch");
    }());
    check("incomplete definition does not hide conflicting imported bounds", [] {
        auto a = compile_module("int f(int (*p)[]) { return 0; }");
        auto b = compile_module("int f(int (*p)[2]); int g(void) { int a[2]; return f(&a); }");
        auto c = compile_module("int f(int (*p)[3]); int main(void) { int a[3]; return f(&a); }");
        return a.success && b.success && c.success &&
            link_fails({write_object(a), write_object(b), write_object(c)}, "ABI signature mismatch");
    }());
    check("struct fields with incomplete pointer array bounds remain checked", [] {
        auto a = compile_module("struct S { int (*p)[3]; int x; }; int f(struct S s) { return s.x; }");
        auto b = compile_module("struct S { int (*p)[]; float x; }; int f(struct S s); "
                                "int main(void) { struct S s; return f(s); }");
        return a.success && b.success && link_fails({write_object(a), write_object(b)}, "ABI signature mismatch");
    }());
    check("ABI matcher checks nested array pointer bounds and rejects malformed signatures", [] {
        using oscc::codegen::compatible_abi_signatures;
        return !compatible_abi_signatures("G?:", "G2:") &&
               !compatible_abi_signatures("G?:T999999999999999999999999:", "G2:T0:") &&
               !compatible_abi_signatures("G?:T3:999999999999999999999999:", "G2:T3:1:") &&
               !compatible_abi_signatures("G?:T3:0:0:999999:", "G2:T3:0:0:999999:") &&
               !compatible_abi_signatures("G?:T3:0:0:0:0:0:0:0:0:0:", "G0:T3:0:0:0:0:0:0:0:0:0:");
    }());
    check("linked global inferred through incomplete array typedef", [] {
        auto a = compile_module("typedef int A[]; A a={10,20,12};");
        auto b = compile_module("extern int a[3]; int main(void) { return a[0]+a[1]+a[2]; }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("linked typedef array global ABI matches direct declarator", [] {
        auto a = compile_module("typedef int Row[3]; Row a={10,20,12};");
        auto b = compile_module("extern int a[3]; int main(void) { return a[0]+a[1]+a[2]; }");
        return a.success && b.success && link_and_run({write_object(a), write_object(b)}) == 42;
    }());
    check("linked pointer-to-array typedef and parameter", [] {
        auto a = compile_module(R"(
            typedef int (*Row)[3]; int sum(Row *p) { return (*p)[1][0]+(*p)[1][1]+(*p)[1][2]; }
        )");
        auto b = compile_module(R"(
            int sum(int (**p)[3]); int main(void) { int a[2][3] = {{1,2,3},{10,20,12}};
                int (*row)[3] = a; return sum(&row); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked function pointer array carries relocations", [] {
        auto a = compile_module(R"(
            int add(int x) { return x + 1; } int (*callbacks[2])(int) = {add, add};
        )");
        auto b = compile_module(R"(
            extern int (*callbacks[2])(int); int main(void) { return callbacks[1](41); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked function pointer parameter declarators", [] {
        auto a = compile_module(R"(
            int apply(int (*fn)(int), int x) { return fn(x); }
        )");
        auto b = compile_module(R"(
            int apply(int fn(int), int); int add(int x) { return x + 2; }
            int main(void) { return apply(add, 40); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked inferred nested struct array", [] {
        auto a = compile_module(R"(
            struct P { int x[2]; int y; }; struct P a[] = {[0].x[1] = 20, 22, 1};
            int get(void) { return sizeof(a) == 24 ? a[0].x[1] + a[0].y : 0; }
        )");
        auto b = compile_module("int get(void); int main() { return get(); }");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked flexible array by-value ABI", [] {
        auto a = compile_module(R"(
            struct S { int n; int a[]; }; int get(struct S p) { return p.n; }
        )");
        auto b = compile_module(R"(
            struct S { int n; int a[]; }; int get(struct S p);
            int main() { struct S s = {42}; return get(s); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked universal character string retains UTF-8 bytes", [] {
        auto a = compile_module(R"(
            void show(void) { __syscall(1, "\u041f\u0440\U0001f600"); }
        )");
        auto b = compile_module("void show(void); int main(void) { show(); return 42; }");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42 &&
            get_output() == "\xd0\x9f\xd1\x80\xf0\x9f\x98\x80";
    }());
    check("preprocessed and linked UTF-8 string retains bytes", [] {
        const std::string text = "\xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82";
        write_test_file("utf8.c", "int main() { __syscall(1, \"" + text + "\"); return 42; }");
        auto a = compile_preprocessed_file("utf8.c");
        return a.success && link_and_run({ write_object(a) }) == 42 && get_output() == text;
    }());
    check("linked flexible function pointer array field", [] {
        auto a = compile_module(R"(
            struct S { int n; int (*fn[])(int); }; int apply(struct S *p) { return p->fn[0](41); }
        )");
        auto b = compile_module(R"(
            struct S { int n; int (*fn[])(int); }; int apply(struct S*); int f(int n) { return n + 1; }
            int main(void) { long long buf[3]; struct S *p = (struct S*)buf; p->fn[0] = f; return apply(p); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked flexible array aggregate signature and access", [] {
        auto a = compile_module(R"(
            struct S { int n; int a[]; }; int get(struct S* p) { return p->a[1]; }
        )");
        auto b = compile_module(R"(
            struct S { int n; int a[]; }; int get(struct S* p);
            int main() { long long buf[4]; struct S* p = (struct S*)buf; p->a[1] = 42; return get(p); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("preprocessed and linked constant declarations", [] {
        write_test_file("ice_link.c", R"(
            #define COUNT (1u << 2)
            static_assert(COUNT == 4, "macro");
            struct S { char c; long long v; };
            static_assert(alignof(struct S) == 8);
            int f(void) { int values[COUNT] = { [COUNT - 1] = 42 }; return values[3]; }
        )");
        auto a = compile_preprocessed_file("ice_link.c");
        auto b = compile_module("int f(void); int main() { return f(); }");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("preprocessed alignof observes packing", [] {
        write_test_file("alignof_pack.c", R"(
            #pragma pack(push, 2)
            struct S { char c; long long n; };
            #pragma pack(pop)
            int main() { return alignof(struct S) + 40; }
        )");
        auto a = compile_preprocessed_file("alignof_pack.c");
        return a.success && link_and_run({ write_object(a) }) == 42;
    }());


    cleanup_test_dir();
    write_test_file("dummy", "");

    check("cross-module object pointer conversion and integer promotions", [&]() {
        auto a = compile_module(R"(
            int read_value(const void *v, unsigned short add) {
                const int *p = v; return *p + add;
            }
        )");
        auto b = compile_module(R"(
            int read_value(const void *v, unsigned short add);
            int main() { int x = 40; int *p = &x; return read_value(p, 2); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());

    check("cross-module signedness mismatches are diagnosed", [&]() {
        auto a = compile_module("int f(unsigned long x) { return x; }");
        auto b = compile_module("int f(signed long x); int main() { return f(42); }");
        return a.success && b.success && link_fails({ write_object(a), write_object(b) }, "ABI");
    }());

    check("preprocessed guarded modules link and execute", [&]() {
        write_test_file("macro_shared.hp", R"(
#ifndef MACRO_SHARED_H
#define MACRO_SHARED_H
#define JOIN_I(a, b) a ## b
#define JOIN(a, b) JOIN_I(a, b)
#define ADD(a, ...) ((a) __VA_OPT__(+ __VA_ARGS__))
int JOIN(answer, _from_module)(void);
#endif
        )");
        write_test_file("macro_a.cp", R"(
#include "macro_shared.hp"
#include "macro_shared.hp"
#if __has_include("macro_shared.hp")
int JOIN(answer, _from_module)(void) { return ADD(40, 2); }
#endif
        )");
        write_test_file("macro_b.cp", R"(
#include "macro_shared.hp"
int main(void) { return answer_from_module(); }
        )");
        auto a = compile_preprocessed_file("macro_a.cp");
        auto b = compile_preprocessed_file("macro_b.cp");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());

    check("private functions and multi-slot globals do not collide", [&]() {
        auto a = compile_module(R"(
            static int data[4];
            static int helper(void) { data[3] = 20; return data[3]; }
            int left(void) { return helper(); }
        )");
        auto b = compile_module(R"(
            int left(void);
            static int data[4];
            static int helper(void) { data[3] = 22; return data[3]; }
            int main(void) { return left() + helper(); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());

    check("private function address relocates locally", [&]() {
        auto a = compile_module(R"(
            static int value(void) { return 40; }
            int left(void) { int (*p)(void); p = value; return p(); }
        )");
        auto b = compile_module(R"(
            int left(void); static int value(void) { return 2; }
            int main(void) { return left() + value(); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());

    check("private function cannot satisfy an external import", [&]() {
        auto a =
            compile_module("static int hidden(void) { return 42; } int visible(void) { return hidden(); }");
        auto b = compile_module("int hidden(void); int main(void) { return hidden(); }");
        return a.success && b.success &&
               link_fails({ write_object(a), write_object(b) }, "undefined symbol: hidden");
    }());

    check("old v11 objects require recompilation", [&]() {
        auto compiled = compile_module("int main(void) { return 0; }");
        if (!compiled.success) {
            return false;
        }
        auto object = write_object(compiled);
        if (object.size() < sizeof(oscc::codegen::ObjectHeader)) {
            return false;
        }
        oscc::codegen::ObjectHeader header{};
        std::memcpy(&header, object.data(), sizeof(header));
        header.version = 11;
        std::memcpy(object.data(), &header, sizeof(header));
        return link_fails({ object }, "unsupported object file version");
    }());

    check("variadic call across modules", [&]() {
        auto a = compile_module(R"(
            void __builtin_va_start(char *p, ...);
            int read(int n, ...) {
                char *p = nullptr;
                __builtin_va_start(p, n);
                return *(int*)p;
            }
        )");
        auto b = compile_module(R"(
            int read(int n, ...);
            int main() { return read(1, 42); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());

    check("indirect variadic function across modules", [&]() {
        auto a = compile_module(R"(
            void __builtin_va_start(char *p, ...);
            int read(int n, ...) { char *p = nullptr; __builtin_va_start(p, n); return *(int*)p + n; }
        )");
        auto b = compile_module(R"(
            int read(int n, ...);
            int main() { int (*p)(int, ...) = read; return p(2, 40); }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());

    check("variadic and fixed cross-module signatures conflict", [&]() {
        auto a = compile_module("int read(int n, ...) { return n; }");
        auto b = compile_module("int read(int n); int main() { return read(42); }");
        return a.success && b.success &&
               link_fails({ write_object(a), write_object(b) }, "mismatch");
    }());

    check("nested pointer qualification mismatch across modules", [&]() {
        auto a = compile_module("int read(const int **p) { return 0; }");
        auto b = compile_module("int read(int **p); int main() { return read(nullptr); }");
        return a.success && b.success &&
               link_fails({ write_object(a), write_object(b) }, "ABI signature mismatch");
    }());

    check("bit-field aggregate ABI mismatch across modules", [&]() {
        auto a = compile_module(R"(
            struct Bits { unsigned int value:3; };
            int read(struct Bits b) { return b.value; }
        )");
        auto b = compile_module(R"(
            struct Bits { unsigned int value:4; };
            int read(struct Bits b);
            int main() { struct Bits b = { 1 }; return read(b); }
        )");
        return a.success && b.success &&
               link_fails({ write_object(a), write_object(b) }, "ABI signature mismatch");
    }());

    write_test_file("packed_export.cp", R"(
        #pragma pack(push, 1)
        struct S { char c; int n; };
        #pragma pack(pop)
        int read(struct S s) { return s.c + s.n; }
    )");
    write_test_file("packed_import.cp", R"(
        struct S { char c; int n; };
        int read(struct S s);
        int main() { struct S s = { 2, 40 }; return read(s); }
    )");
    check("different packing rejected across modules", [&]() {
        auto a = compile_preprocessed_file("packed_export.cp");
        auto b = compile_preprocessed_file("packed_import.cp");
        return a.success && b.success &&
               link_fails({ write_object(a), write_object(b) }, "ABI signature mismatch");
    }());

    check("linked initialized global and static arrays", [&]() {
        auto a = compile_module(R"(
            int data[2][3] = {{1, 2}, {[2] = 20}};
            static int private_data[3] = {[1] = 21};
            int get(void) { return data[1][2] + private_data[1] + data[0][2]; }
        )");
        auto b = compile_module(R"(
            int get(void);
            int main(void) { static int more[] = {1, 2}; return get() + more[0]; }
        )");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());

    check("linked multidimensional array signature mismatch rejected", [&]() {
        auto a = compile_module("int data[2][3];");
        auto b = compile_module("extern int data[2][4]; int main(void) { return data[0][0]; }");
        return a.success && b.success &&
               link_fails({ write_object(a), write_object(b) }, "storage size mismatch");
    }());

    // ---- Basic link ----
    std::cout << "-- Basic Link --\n";

    check("link two modules with extern function", [&]() {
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

        if (!math.success || !main_mod.success) {
            return false;
        }

        auto math_obj = write_object(math);
        auto main_obj = write_object(main_mod);

        return link_and_run({ math_obj, main_obj }) == 5;
    }());

    check("link with multiple functions", [&]() {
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

        if (!math.success || !main_mod.success) {
            return false;
        }

        auto math_obj = write_object(math);
        auto main_obj = write_object(main_mod);

        return link_and_run({ math_obj, main_obj }) == 25;
    }());

    check("link three modules", [&]() {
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

        if (!mod_a.success || !mod_b.success || !main_mod.success) {
            return false;
        }

        auto obj_a = write_object(mod_a);
        auto obj_b = write_object(mod_b);
        auto main_obj = write_object(main_mod);

        return link_and_run({ obj_a, obj_b, main_obj }) == 30;
    }());

    // ---- Link errors ----
    std::cout << "\n-- Link Errors --\n";

    check("link error: undefined symbol", [&]() {
        auto main_mod = compile_module(R"(
                extern int missing_func();

                int main() {
                    return missing_func();
                }
            )");

        if (!main_mod.success) {
            return false;
        }

        auto main_obj = write_object(main_mod);

        return link_fails({ main_obj }, "undefined symbol");
    }());

    check("link error: no main", [&]() {
        auto mod = compile_module(R"(
                int helper() {
                    return 42;
                }
            )");

        if (!mod.success) {
            return false;
        }

        auto obj = write_object(mod);

        return link_fails({ obj }, "main");
    }());

    check("link error: duplicate symbol", [&]() {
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

        if (!mod_a.success || !mod_b.success) {
            return false;
        }

        auto obj_a = write_object(mod_a);
        auto obj_b = write_object(mod_b);

        return link_fails({ obj_a, obj_b }, "duplicate symbol");
    }());

    check("link error: undefined global variable", [&]() {
        auto main_mod = compile_module(R"(
                extern int missing_var;

                int main() {
                    return missing_var;
                }
            )");

        if (!main_mod.success) {
            return false;
        }

        auto main_obj = write_object(main_mod);

        return link_fails({ main_obj }, "undefined symbol");
    }());

    check("link error: duplicate global variable", [&]() {
        auto mod_a = compile_module(R"(
                int shared_var = 1;
            )");

        auto mod_b = compile_module(R"(
                int shared_var = 2;

                int main() {
                    return 0;
                }
            )");

        if (!mod_a.success || !mod_b.success) {
            return false;
        }

        auto obj_a = write_object(mod_a);
        auto obj_b = write_object(mod_b);

        return link_fails({ obj_a, obj_b }, "duplicate symbol");
    }());

    // ---- Globals and Strings ----
    std::cout << "\n-- Globals and Strings --\n";

    check("link modules with extern global variable", [&]() {
        auto mod_a = compile_module(R"(
                int shared_val = 42;
            )");

        auto main_mod = compile_module(R"(
                extern int shared_val;

                int main() {
                    return shared_val;
                }
            )");

        if (!mod_a.success || !main_mod.success) {
            return false;
        }

        auto obj_a = write_object(mod_a);
        auto main_obj = write_object(main_mod);

        return link_and_run({ obj_a, main_obj }) == 42;
    }());

    check("link modules modifying shared global variable", [&]() {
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

        if (!mod_a.success || !main_mod.success) {
            return false;
        }

        auto obj_a = write_object(mod_a);
        auto main_obj = write_object(main_mod);

        return link_and_run({ obj_a, main_obj }) == 15;
    }());

    check("link modules passing string pointers", [&]() {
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

        if (!mod_a.success || !main_mod.success) {
            return false;
        }

        auto obj_a = write_object(mod_a);
        auto main_obj = write_object(main_mod);

        return link_and_run({ obj_a, main_obj }) == 101;
    }());

    check("link modules with multiple strings", [&]() {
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

        if (!mod_a.success || !main_mod.success) {
            return false;
        }

        auto obj_a = write_object(mod_a);
        auto main_obj = write_object(main_mod);

        return link_and_run({ obj_a, main_obj }) == 217;
    }());

    check("distinct strings in separate modules are relocated", [&]() {
        auto a = compile_module("char* first() { return \"apple\"; }");
        auto b = compile_module(
            "extern char* first(); int main() { char* a = first(); char* b = \"zebra\"; return a[0] + b[0]; }"
        );
        if (!a.success || !b.success) {
            return false;
        }
        return link_and_run({ write_object(a), write_object(b) }) == 219;
    }());

    check("local function pointer is relocated between modules", [&]() {
        auto a = compile_module("int unrelated() { return 99; }");
        auto b = compile_module(
            "int add(int x) { return x + 1; } int main() { int (*f)(int) = add; return f(41); }"
        );
        if (!a.success || !b.success) {
            return false;
        }
        return link_and_run({ write_object(a), write_object(b) }) == 42;
    }());

    check("imported function pointer is relocated", [&]() {
        auto a = compile_module("int unrelated() { return 99; } int add(int x) { return x + 1; }");
        auto b = compile_module("extern int add(int x); int main() { int (*f)(int) = add; return f(41); }");
        if (!a.success || !b.success) {
            return false;
        }
        return link_and_run({ write_object(a), write_object(b) }) == 42;
    }());

    check("private static slots relocated independently per module", [&]() {
        auto a = compile_module("int tick() { static int x = 10; x = x + 1; return x; }");
        auto b = compile_module(
            "extern int tick(); int main() { static int x = 30; x = x + 1; return tick() + x; }"
        );
        if (!a.success || !b.success) {
            return false;
        }
        return link_and_run({ write_object(a), write_object(b) }) == 42;
    }());

    check("global function pointer initializer is relocated", [&]() {
        auto a = compile_module("int unused() { return 99; } int add(int x) { return x + 1; }");
        auto b = compile_module("extern int add(int x); int (*f)(int) = add; int main() { return f(41); }");
        if (!a.success || !b.success) {
            return false;
        }
        return link_and_run({ write_object(a), write_object(b) }) == 42;
    }());

    check("import kind mismatch rejected", [&]() {
        auto a = compile_module("int item = 42;");
        auto b = compile_module("extern int item(); int main() { return item(); }");
        if (!a.success || !b.success) {
            return false;
        }
        return link_fails({ write_object(a), write_object(b) }, "symbol kind mismatch");
    }());

    check("import function parameter count mismatch rejected", [&]() {
        auto a = compile_module("int add(int x, int y) { return x + y; }");
        auto b = compile_module("extern int add(int x); int main() { return add(42); }");
        if (!a.success || !b.success) {
            return false;
        }
        return link_fails({ write_object(a), write_object(b) }, "parameter count mismatch");
    }());

    check("malformed CPO sections and tables rejected", [&]() {
        auto compiled = compile_module("int main() { char* s = \"abc\"; return s[0]; }");
        if (!compiled.success) {
            return false;
        }
        const auto valid = write_object(compiled);
        if (valid.size() < sizeof(oscc::codegen::ObjectHeader)) {
            return false;
        }
        oscc::codegen::ObjectHeader header{};
        std::memcpy(&header, valid.data(), sizeof(header));
        auto header_case = [&](const oscc::codegen::ObjectHeader& changed) {
            auto bad = valid;
            std::memcpy(bad.data(), &changed, sizeof(changed));
            return link_fails({ bad }, "invalid object file structure");
        };
        auto bad = header;
        bad.symbols_offset = UINT64_MAX;
        if (!header_case(bad)) {
            return false;
        }
        bad = header;
        bad.symbol_count = UINT32_MAX;
        if (!header_case(bad)) {
            return false;
        }
        bad = header;
        bad.instructions_offset = bad.functions_offset;
        if (!header_case(bad)) {
            return false;
        }
        bad = header;
        bad.strings_size = UINT64_MAX;
        if (!header_case(bad)) {
            return false;
        }
        bad = header;
        bad.string_count++;
        if (!header_case(bad)) {
            return false;
        }
        bad = header;
        bad.init_function_payload_index = 0;
        if (!header_case(bad)) {
            return false;
        }
        bad = header;
        bad.reserved = 1;
        if (!header_case(bad)) {
            return false;
        }
        auto truncated = valid;
        truncated.pop_back();
        if (!link_fails({ truncated }, "invalid object file structure")) {
            return false;
        }
        auto bad_string = valid;
        const uint32_t oversized = UINT32_MAX;
        std::memcpy(bad_string.data() + header.strings_offset, &oversized, sizeof(oversized));
        if (!link_fails({ bad_string }, "invalid object file structure")) {
            return false;
        }
        auto bad_symbol = valid;
        oscc::codegen::SymbolEntry symbol{};
        std::memcpy(&symbol, bad_symbol.data() + header.symbols_offset, sizeof(symbol));
        symbol.name_offset = UINT64_MAX;
        std::memcpy(bad_symbol.data() + header.symbols_offset, &symbol, sizeof(symbol));
        if (!link_fails({ bad_symbol }, "invalid object file structure")) {
            return false;
        }
        auto small_frame = valid;
        oscc::codegen::ObjectFunctionEntry frame_function{};
        std::memcpy(&frame_function, small_frame.data() + header.functions_offset, sizeof(frame_function));
        frame_function.parameter_count = 1;
        frame_function.frame_size = 4;
        std::memcpy(small_frame.data() + header.functions_offset, &frame_function, sizeof(frame_function));
        if (!link_fails({ small_frame }, "invalid object file structure")) {
            return false;
        }
        auto bad_function = valid;
        oscc::codegen::ObjectFunctionEntry function{};
        std::memcpy(&function, bad_function.data() + header.functions_offset, sizeof(function));
        function.instruction_count = UINT32_MAX;
        std::memcpy(bad_function.data() + header.functions_offset, &function, sizeof(function));
        if (!link_fails({ bad_function }, "invalid object file structure")) {
            return false;
        }
        bad = header;
        bad.version = 9;
        auto old = valid;
        std::memcpy(old.data(), &bad, sizeof(bad));
        return link_fails({ old }, "unsupported object file version");
    }());

    check("invalid object relocation rejected instead of truncated", [&]() {
        auto compiled = compile_module("int main() { return 42; }");
        if (!compiled.success) {
            return false;
        }
        auto object = write_object(compiled);
        oscc::codegen::ObjectHeader header{};
        std::memcpy(&header, object.data(), sizeof(header));
        runtime::Instruction instruction{};
        instruction.opcode = oscc::codegen::OBJECT_FUNCTION_ADDRESS;
        instruction.operand = INT64_C(4294967296);
        std::memcpy(object.data() + header.instructions_offset, &instruction, sizeof(instruction));
        return link_fails({ object }, "invalid function index");
    }());

    check("64-bit constants and opcode 61 survive direct and object image paths", [&]() {
        auto compiled = compile_module("int main() { return 42; }");
        if (!compiled.success || compiled.module.functions.empty()) {
            return false;
        }
        using shared::vm::Opcode;
        auto& code = compiled.module.functions[0].instructions;
        code = { oscc::vm::make_instruction(Opcode::PUSH_CONST, INT64_C(0x123456789abcdef0)),
                 oscc::vm::make_instruction(Opcode::PUSH_CONST, 2),
                 oscc::vm::make_instruction(Opcode::ADD_I64),
                 oscc::vm::make_instruction(Opcode::PUSH_CONST, INT64_C(0x123456789abcdef2)),
                 oscc::vm::make_instruction(Opcode::CMP_EQ_I64),
                 oscc::vm::make_instruction(Opcode::RET) };
        oscc::codegen::ImageWriter writer;
        return run_image(writer.write_runtime_image(compiled.module, compiled.string_table)) == 1 &&
               link_and_run({ write_object(compiled) }) == 1;
    }());

    check("wide local symbol index is relocated", [&]() {
        auto compiled = compile_module("int f() { return 42; } int main() { return f(); }");
        if (!compiled.success) {
            return false;
        }
        auto object = write_object(compiled);
        oscc::codegen::ObjectHeader h{};
        std::memcpy(&h, object.data(), sizeof(h));
        for (uint32_t i = 0; i < h.symbol_count; ++i) {
            oscc::codegen::SymbolEntry symbol{};
            auto* ptr = object.data() + h.symbols_offset + i * sizeof(symbol);
            std::memcpy(&symbol, ptr, sizeof(symbol));
            if (symbol.object_index == 0 &&
                symbol.kind == static_cast<uint8_t>(oscc::codegen::SymbolKind::FUNCTION)) {
                symbol.object_index = 65536;
                std::memcpy(ptr, &symbol, sizeof(symbol));
            }
        }
        for (uint64_t i = h.instructions_offset; i < h.strings_offset; i += sizeof(runtime::Instruction)) {
            runtime::Instruction inst{};
            std::memcpy(&inst, object.data() + i, sizeof(inst));
            if (inst.opcode == static_cast<uint8_t>(shared::vm::Opcode::CALL) && inst.operand == 0) {
                inst.operand = 65536;
                std::memcpy(object.data() + i, &inst, sizeof(inst));
            }
        }
        return link_and_run({ object }) == 42;
    }());

    check("linked OSAP carries the wide runtime image", [&]() {
        auto compiled = compile_module("int main() { return 42; }");
        if (!compiled.success) {
            return false;
        }
        compiled.module.functions[0].instructions = {
            oscc::vm::make_instruction(shared::vm::Opcode::PUSH_CONST, INT64_C(0x123456789abcdef0)),
            oscc::vm::make_instruction(shared::vm::Opcode::RET)
        };
        auto object = write_object(compiled);
        auto path = test_file_path("wide_app.cpo");
        {
            std::ofstream file(path, std::ios::binary);
            file.write(reinterpret_cast<const char*>(object.data()), object.size());
        }
        oscc::linker::Linker linker;
        const auto image = linker.link({ path });
        std::filesystem::remove(path);
        if (image.empty() || linker.has_errors()) {
            return false;
        }
        oscc::codegen::AppWriter writer;
        const auto app = writer.write_app(image);
        shared::app::CodeRange range{};
        if (!shared::app::find_code(app.data(), app.size(), range)) {
            return false;
        }
        std::vector<uint8_t> memory(1024);
        auto config = runtime::create_default_config();
        config.memory_base = memory.data();
        config.memory_size = memory.size();
        const auto result = runtime::execute_image(app.data() + range.offset, range.size, config);
        return result.success && result.return_value == INT64_C(0x123456789abcdef0);
    }());

    check("linked bitwise operations and literals", [&]() {
        auto a =
            compile_module("unsigned long long f(unsigned long long x) { return (x ^ 0xff00ULL) >> 8; }");
        auto b = compile_module(
            "extern unsigned long long f(unsigned long long x); int main() { return f(0xd500ULL); }"
        );
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked address of imported function", [&]() {
        auto a = compile_module("int f(int x) { return x+2; }");
        auto b = compile_module("extern int f(int x); int main() { int (*p)(int)=&f; return p(40); }");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked array field through aggregate calls", [&]() {
        auto a = compile_module("struct S { char c; int a[3]; }; S f(S s) { s.a[2]=s.a[2]+2; return s; }");
        auto b = compile_module(
            "struct S { char c; int a[3]; }; extern S f(S s); int main() { S a; a.a[2]=40; S b=f(a); return "
            "b.a[2]; }"
        );
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("different array bounds with identical layout are rejected", [&]() {
        auto a = compile_module("struct S { char a[3]; int b; }; int f(S s) { return s.b; }");
        auto b = compile_module(
            "struct S { char a[4]; int b; }; extern int f(S s); int main() { S s; return f(s); }"
        );
        return a.success && b.success &&
               link_fails({ write_object(a), write_object(b) }, "ABI signature mismatch");
    }());
    check("global aggregate array bound mismatch is rejected", [&]() {
        auto a = compile_module("struct S { char a[3]; int b; }; S g;");
        auto b = compile_module("struct S { char a[4]; int b; }; extern S g; int main() { return g.b; }");
        return a.success && b.success &&
               link_fails({ write_object(a), write_object(b) }, "ABI signature mismatch");
    }());
    check("array versus scalar field mismatch is rejected", [&]() {
        auto a = compile_module("struct S { int x[1]; }; int f(S s) { return s.x[0]; }");
        auto b = compile_module("struct S { int x; }; extern int f(S s); int main() { S s; return f(s); }");
        return a.success && b.success &&
               link_fails({ write_object(a), write_object(b) }, "ABI signature mismatch");
    }());

    check("linked aggregate argument and return by value", [&]() {
        auto a =
            compile_module("struct P { char c; long long x; }; P add(P p, int n) { p.x=p.x+n; return p; }");
        auto b = compile_module(
            "struct P { char c; long long x; }; extern P add(P p, int n); int main() { P p; p.x=40; P "
            "result=add(p,2); return (int)result.x; }"
        );
        return a.success && b.success && link_and_run({ write_object(b), write_object(a) }) == 42;
    }());
    check("linked aggregate initializer calls imported function", [&]() {
        auto a =
            compile_module("struct P { int x; long long y; }; P make() { P p; p.x=2; p.y=40; return p; }");
        auto b = compile_module(
            "struct P { int x; long long y; }; extern P make(); P data=make(); int main() { return data.x + "
            "(int)data.y; }"
        );
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());

    check("linked imported aggregate function pointer", [&]() {
        auto a = compile_module("struct P { int x; long long y; }; P add(P p) { p.x=p.x+2; return p; }");
        auto b = compile_module(
            "struct P { int x; long long y; }; extern P add(P p); int main() { P (*f)(P)=add; P p; p.x=40; P "
            "r=f(p); return r.x; }"
        );
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("aggregate layout mismatch is rejected even at same size", [&]() {
        auto a = compile_module("struct P { int x; int y; }; int f(P p) { return p.x; }");
        auto b =
            compile_module("struct P { int y; int x; }; extern int f(P p); int main() { P p; return f(p); }");
        return a.success && b.success &&
               link_fails({ write_object(a), write_object(b) }, "ABI signature mismatch");
    }());
    check("aggregate return mismatch with same physical arity is rejected", [&]() {
        auto a = compile_module("struct P { int x; }; P f(int x) { P p; p.x=x; return p; }");
        auto b = compile_module("extern int f(int x, int y); int main() { return f(1,2); }");
        return a.success && b.success &&
               link_fails({ write_object(a), write_object(b) }, "ABI signature mismatch");
    }());
    check("same size incompatible global declarations are rejected", [&]() {
        auto a = compile_module("int g;");
        auto b = compile_module("extern float g; int main() { return (int)g; }");
        return a.success && b.success &&
               link_fails({ write_object(a), write_object(b) }, "ABI signature mismatch");
    }());
    check("corrupt ABI descriptor bounds are rejected", [&]() {
        auto a = compile_module("int main() { return 0; }");
        if (!a.success) {
            return false;
        }
        auto object = write_object(a);
        oscc::codegen::ObjectHeader h{};
        std::memcpy(&h, object.data(), sizeof(h));
        oscc::codegen::SymbolEntry s{};
        std::memcpy(&s, object.data() + h.symbols_offset, sizeof(s));
        s.signature_offset = UINT64_MAX;
        std::memcpy(object.data() + h.symbols_offset, &s, sizeof(s));
        return link_fails({ object }, "invalid object file structure");
    }());

    check("linked imported global arrays retain contiguous storage", [&]() {
        auto a = compile_module(
            "int before = 9; long long values[4]; int after = 2; int set() { values[3] = 40; return after; }"
        );
        auto b = compile_module(
            "extern long long values[4]; extern int set(); int main() { int x = set(); return (int)values[3] "
            "+ x + (int)values[0]; }"
        );
        return a.success && b.success && link_and_run({ write_object(b), write_object(a) }) == 42;
    }());
    check("linked imported global struct spans slots", [&]() {
        auto a = compile_module(
            "struct S { char c; long long x; int y; }; S data; int set() { data.x = 40; data.y = 2; return "
            "0; }"
        );
        auto b = compile_module(
            "struct S { char c; long long x; int y; }; extern S data; extern int set(); int main() { set(); "
            "return (int)data.x + data.y; }"
        );
        return a.success && b.success && link_and_run({ write_object(b), write_object(a) }) == 42;
    }());
    check("invalid global span in object is rejected", [&]() {
        auto a = compile_module("long long values[4]; int main() { return 0; }");
        if (!a.success) {
            return false;
        }
        auto object = write_object(a);
        oscc::codegen::ObjectHeader h{};
        std::memcpy(&h, object.data(), sizeof(h));
        for (uint32_t i = 0; i < h.symbol_count; ++i) {
            const auto offset = h.symbols_offset + i * sizeof(oscc::codegen::SymbolEntry);
            oscc::codegen::SymbolEntry s{};
            std::memcpy(&s, object.data() + offset, sizeof(s));
            if (s.kind != static_cast<uint8_t>(oscc::codegen::SymbolKind::GLOBAL)) {
                continue;
            }
            s.parameter_count = UINT32_MAX;
            std::memcpy(object.data() + offset, &s, sizeof(s));
            return link_fails({ object }, "invalid object file structure");
        }
        return false;
    }());

    check("global byte size mismatch within one slot rejected", [&]() {
        auto a = compile_module("char values[7];");
        auto b = compile_module("extern char values[8]; int main() { return values[0]; }");
        return a.success && b.success &&
               link_fails({ write_object(a), write_object(b) }, "global storage size mismatch");
    }());

    check("global storage span mismatch rejected", [&]() {
        auto a = compile_module("long long values[4]; int set() { return 0; }");
        auto b = compile_module("extern long long values[5]; int main() { return (int)values[0]; }");
        return a.success && b.success &&
               link_fails({ write_object(a), write_object(b) }, "global storage size mismatch");
    }());

    check("shuffled private slots preserve contiguous storage", [&]() {
        auto a = compile_module("int main() { static int a[5]; a[4] = 42; return a[4]; }");
        if (!a.success) {
            return false;
        }
        auto object = write_object(a);
        oscc::codegen::ObjectHeader h{};
        std::memcpy(&h, object.data(), sizeof(h));
        std::vector<uint64_t> locals;
        for (uint32_t i = 0; i < h.symbol_count; ++i) {
            const auto offset = h.symbols_offset + i * sizeof(oscc::codegen::SymbolEntry);
            oscc::codegen::SymbolEntry s{};
            std::memcpy(&s, object.data() + offset, sizeof(s));
            if (s.binding == static_cast<uint8_t>(oscc::codegen::SymbolBinding::LOCAL)) {
                locals.push_back(offset);
            }
        }
        if (locals.size() < 2) {
            return false;
        }
        oscc::codegen::SymbolEntry first{}, second{};
        std::memcpy(&first, object.data() + locals[0], sizeof(first));
        std::memcpy(&second, object.data() + locals[1], sizeof(second));
        std::memcpy(object.data() + locals[0], &second, sizeof(second));
        std::memcpy(object.data() + locals[1], &first, sizeof(first));
        return link_and_run({ object }) == 42;
    }());

    check("linked private static arrays retain contiguous storage", [&]() {
        auto a = compile_module("int f() { static long long a[4]; a[3] = a[3] + 20; return (int)a[3]; }");
        auto b = compile_module(
            "extern int f(); int main() { static int b[7]; b[6] = 2; f(); return f() + b[6]; }"
        );
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked private static struct spans slots", [&]() {
        auto a = compile_module(
            "struct S { char a; long long b; int c; }; int f() { static S s; s.b = 40; s.c = 2; return "
            "(int)s.b + s.c; }"
        );
        auto b = compile_module("extern int f(); int main() { return f(); }");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());

    check("linked global address and partial writes", [&]() {
        auto a = compile_module("char x = -1; int read() { return x; }");
        auto b = compile_module(
            "extern char x; extern int read(); int main() { char* p = &x; *p = 42; return read(); }"
        );
        return a.success && b.success && link_and_run({ write_object(b), write_object(a) }) == 42;
    }());
    check("linked global 64-bit address and static address", [&]() {
        auto a = compile_module(
            "long long x = 4294967296; long long* get() { static long long y = 2; return &y; }"
        );
        auto b = compile_module(
            "extern long long x; extern long long* get(); int main() { long long* p = &x; *get() = 42; "
            "return *p == 4294967296 && *get() == 42; }"
        );
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 1;
    }());
    check("linked function pointer relocation is nonnull", [&]() {
        auto a = compile_module("int first(int x) { return x + 1; }");
        auto b = compile_module(
            "extern int first(int x); int main() { int (*f)(int) = first; if (!f || f == nullptr) return 0; "
            "return f(41); }"
        );
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 42;
    }());
    check("linked long long argument and return", [&]() {
        auto a = compile_module("long long f(long long x) { return x + 42; }");
        auto b = compile_module(
            "extern long long f(long long x); int main() { return f(4294967296) == 4294967338; }"
        );
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 1;
    }());
    check("linked double argument and return", [&]() {
        auto a = compile_module("double f(double x) { return x + 0.25; }");
        auto b =
            compile_module("extern double f(double x); int main() { return f(16777217.0) > 16777217.0; }");
        return a.success && b.success && link_and_run({ write_object(a), write_object(b) }) == 1;
    }());

    cleanup_test_dir();

    return 0;
}