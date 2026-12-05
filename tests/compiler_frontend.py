"""CLI regression tests; these do not execute VM images."""
import json
import os
import pathlib
import random
import subprocess
import sys
import tempfile
import unittest

OSCC = pathlib.Path(sys.argv[1]).resolve()
SYSROOT = pathlib.Path(sys.argv[2]).resolve()
sys.argv[1:] = []


class CompilerFrontendTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = pathlib.Path(self.tmp.name)
        self.source = self.root / "main.cp"
        self.output = self.root / "output"

    def run_compiler(self, *args):
        return subprocess.run([str(OSCC), *map(str, args)], cwd=self.root,
                              capture_output=True, text=True, timeout=5)

    def assert_rejected_in_all_modes(self, source, expected):
        self.source.write_text(source, encoding="utf-8")
        for mode in ("check", "object", "app"):
            with self.subTest(mode=mode):
                if mode == "check":
                    args = ("--check", self.source)
                elif mode == "object":
                    args = ("-c", self.source, "-o", self.output,
                            "--sysroot", SYSROOT)
                else:
                    args = (self.source, "-o", self.output, "--sysroot", SYSROOT)
                result = self.run_compiler(*args)
                self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertIn(expected, result.stdout)
                self.assertFalse(self.output.exists())
                if mode == "check":
                    self.assertTrue(json.loads(result.stdout))

    def test_valid_program_all_modes(self):
        self.source.write_text("int main() { return 42; }\n", encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertGreater(self.output.stat().st_size, 0)

    def test_check_custom_sysroot_and_invalid_options(self):
        sysroot = self.root / "custom sysroot"
        sysroot.mkdir()
        (sysroot / "config.hp").write_text("#define ANSWER 42\n", encoding="utf-8")
        self.source.write_text('#include <config.hp>\nint main(void) { return ANSWER; }', encoding="utf-8")
        for args in (("--check", self.source, "--sysroot", sysroot),
                     ("--check", "--sysroot", sysroot, self.source)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(json.loads(result.stdout), [])
        missing = self.run_compiler("--check", self.source)
        self.assertNotEqual(missing.returncode, 0)
        self.assertTrue(json.loads(missing.stdout))
        for args in (("--check",), ("--check", self.source, "--sysroot"),
                     ("--check", self.source, "--unknown"),
                     ("--check", self.source, "--bad\x01"),
                     ("--check", self.source, "--sysroot", sysroot, "--sysroot", sysroot),
                     ("--check", self.source, self.source)):
            result = self.run_compiler(*args)
            self.assertNotEqual(result.returncode, 0)
            self.assertTrue(json.loads(result.stdout))

    def test_functions_returning_pointer_declarators_all_modes(self):
        self.source.write_text(
            'typedef int (*Row)[3]; Row row(void); int values[3] = {10,20,12};\n'
            'int (*row(void))[3] { return &values; }\n'
            'int add(int x) { return x + 1; } int (*get(int (*cb)(int)))(int) { return cb; }\n'
            'int main(void) { Row r = row(); return (*r)[0]+(*r)[1]+(*r)[2]+get(add)(0)-1; }',
            encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        self.assert_rejected_in_all_modes(
            'int (*factory(void))[2]; int (*factory(void))[3]; int main(void) { return 0; }',
            'incompatible function declarations')
        self.assert_rejected_in_all_modes(
            'void (*factory(void))[3]; int main(void) { return 0; }',
            'array element type cannot be void')

    def test_complex_named_declarators_all_modes(self):
        self.source.write_text(
            'typedef int Int, (*Row)[3], *Ptr, (*Fn)(int);\n'
            'int f(int x) { return x + 1; }\n'
            'int a[3] = {10, 20, 12}, (*p)[3] = &a;\n'
            'int main(void) { Row r = p; Row *q = &r; Fn cb = f; '
            'return (**q)[0] + (**q)[1] + (**q)[2] + cb(0) - 1; }\n', encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        self.source.write_text(
            'typedef int (*Row)[3]; typedef Row Grid[2]; '
            'int main(void) { int v[3] = {10,20,12}; Grid a = {0, &v}; '
            'static_assert(sizeof(a) == 16); return (*a[1])[0]+(*a[1])[1]+(*a[1])[2]; }',
            encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        self.assert_rejected_in_all_modes(
            'int main(void) { int v[2]; int (*a[2])[3] = {&v, 0}; return 0; }',
            'incompatible initializer type')

    def test_line_directive_locations_and_include_resolution(self):
        (self.root / "nested.hp").write_text(
            '#line 301 "inner.cp"\n#if __LINE__ != 301\n#error inner\n#endif\n', encoding="utf-8")
        self.source.write_text(
            '#define NUMBER 41\n#line NUMBER "missing/virtual.cp"\n'
            '#include "nested.hp"\n#if __LINE__ != 42\n#error outer\n#endif\n'
            'int main(void) { return __LINE__ == 45 ? 0 : 1; }\n', encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        self.source.write_text('#line 77 "virtual.cp"\nint main( { return 0; }\n', encoding="utf-8")
        result = self.run_compiler("--check", self.source)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(json.loads(result.stdout)[0]["file"], "virtual.cp")
        self.assertEqual(json.loads(result.stdout)[0]["line"], 77)
        self.source.write_text('#line 42 "virtual.cp"\n#error expected\n', encoding="utf-8")
        result = self.run_compiler("--check", self.source)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(json.loads(result.stdout)[0]["file"], "virtual.cp")
        self.assertEqual(json.loads(result.stdout)[0]["line"], 42)

    def test_line_directive_early_scanner_errors(self):
        cases = [
            (b'#line 73 "virtual.cp"\nint x; /* unfinished', "unterminated block comment", 73, 8),
            (b'#line 41 "virtual.cp"\nint x; \x00', "NUL byte", 41, 8),
            (b'#line 4 "virtual.cp"\nint x; ??/\n /* unfinished', "unterminated block comment", 5, 2),
        ]
        for source, message, line, column in cases:
            with self.subTest(message=message, line=line):
                self.source.write_bytes(source)
                result = self.run_compiler("--check", self.source)
                self.assertNotEqual(result.returncode, 0)
                error = json.loads(result.stdout)[0]
                self.assertIn(message, error["message"])
                self.assertEqual((error["file"], error["line"], error["column"]),
                                 ("virtual.cp", line, column))

    def test_line_directive_scanner_errors_in_includes_and_inactive_groups(self):
        (self.root / "broken.hp").write_text(
            '#line 800 "virtual-header.hp"\n/* not finished', encoding="utf-8")
        self.source.write_text('#line 20 "virtual-main.cp"\n#include "broken.hp"\n', encoding="utf-8")
        result = self.run_compiler("--check", self.source)
        self.assertNotEqual(result.returncode, 0)
        error = json.loads(result.stdout)[0]
        self.assertEqual((error["file"], error["line"], error["column"]),
                         ("virtual-header.hp", 800, 1))
        self.source.write_text(
            '#line 20 "outer.cp"\n#if 0\n#line 999 "ignored.cp"\n#endif\n/* not finished',
            encoding="utf-8")
        result = self.run_compiler("--check", self.source)
        self.assertNotEqual(result.returncode, 0)
        errors = json.loads(result.stdout)
        self.assertEqual((errors[0]["file"], errors[0]["line"], errors[0]["column"]),
                         ("outer.cp", 23, 1))

    def test_pragma_operator_packing_and_diagnostics(self):
        (self.root / "once.hp").write_text(
            '#line 400 "fake.hp"\n_Pragma("once")\nstruct Included { int x; };\n', encoding="utf-8")
        self.source.write_text(
            '#include "once.hp"\n#include "once.hp"\n'
            '#define STR(x) #x\n#define APPLY(x) _Pragma(STR(x))\n'
            'struct Normal { char c; int i; };\n'
            'APPLY(pack(push, 1)) struct Packed { char c; int i; };\n'
            '_Pragma("pack(pop)") struct Restored { char c; int i; };\n'
            'int main(void) { return sizeof(struct Normal) + sizeof(struct Packed) '
            '+ sizeof(struct Restored) + 21; }\n', encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        # oscc also expands pack operands as an extension, matching #pragma.
        self.source.write_text(
            '#define N __LINE__\n#line 1 "virtual.cp"\n_Pragma("pack(N)")\n'
            'struct P { char c; int i; }; _Static_assert(sizeof(struct P)==5, "packing");\n',
            encoding="utf-8")
        result = self.run_compiler("--check", self.source)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assert_rejected_in_all_modes('_Pragma(123)\nint main(void){return 0;}\n',
                                          '_Pragma requires')
        self.source.write_text('#line 70 "virtual.cp"\n_Pragma("pack(pop)")\n', encoding="utf-8")
        result = self.run_compiler("--check", self.source)
        self.assertNotEqual(result.returncode, 0)
        error = json.loads(result.stdout)[0]
        self.assertIn("without push", error["message"])
        self.assertEqual((error["file"], error["line"], error["column"]), ("virtual.cp", 70, 1))

    def test_c_trigraphs_in_all_modes(self):
        (self.root / "tri.hp").write_text("??=define VALUE 42\n", encoding="utf-8")
        self.source.write_text(
            '??=include "tri.hp"\n'
            '??=define SUM VALUE ??/\n+ 0\n'
            'int main(void) ??< int a??(2??) = ??<SUM, 0??>; '
            "char *s=\"a??/nb\"; return a??(0??) + (s??(1??) != '\\n'); ??>\n",
            encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_c_digraphs_in_all_modes(self):
        self.source.write_text(
            '%:define JOIN(a,b) a %:%: b\n'
            '%:define STR(x) %: x\n'
            'int main(void) <% int a<:2:>=<%20,22%>; int xy=a<:0:>+a<:1:>; '
            "char *s=STR(<:); return JOIN(x,y)+s<:0:>-'<'; %>", encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_c11_utf8_string_prefix(self):
        self.source.write_text(
            '#define u8 99\n#define CAT(a,b) a ## b\n'
            'char a[]=u8"\\u00e9" "!"; '
            'int main(void) { char *p=CAT(u8,"ok"); '
            "return sizeof(a)==4 && p[1]=='k' ? 42 : 0; }", encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        self.assert_rejected_in_all_modes(
            'int main(void) { char *p=u8"\\ud800"; return 0; }', 'invalid string escape')

    def test_sizeof_members_in_constant_expressions(self):
        self.source.write_text(
            'struct S { int x; short a[3]; }; struct S s; '
            '_Static_assert(sizeof(s.x)==4, "x"); '
            '_Static_assert(sizeof(s.a)==6, "a"); '
            '_Static_assert(sizeof(((struct S *)0)->a[0])==2, "element"); '
            'int main(void) { return 0; }', encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        self.assert_rejected_in_all_modes(
            'struct S { unsigned int b:3; }; struct S s; '
            '_Static_assert(sizeof(s.b)>0, "bitfield"); int main(void) { return 0; }',
            'static_assert requires an integer constant expression')

    def test_file_scope_declaration_composites(self):
        self.source.write_text(
            'extern int a[]; extern int a[3]; int a[]={10,20,12}; extern int a[]; '
            'extern int sum(void) { return a[0]+a[1]+a[2]; } '
            'int main(void) { return sum(); }', encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        self.assert_rejected_in_all_modes(
            'extern int a[]; extern int a[2]; int a[3]; int main(void) { return 0; }',
            'incompatible global declarations')
        self.assert_rejected_in_all_modes(
            'extern int a[]; int f(void) { return sizeof(a); } int a[3]; int main(void) { return 0; }',
            'sizeof requires a complete array type')

    def test_incomplete_array_typedefs_all_modes(self):
        self.source.write_text(
            'typedef int A[]; typedef int Matrix[][2]; '
            'int sum(A a) { return a[0]+a[1]+a[2]; } '
            'int main(void) { A a={10,20,12}; Matrix b={{1,2},{3,4}}; '
            'static_assert(sizeof(a)==12); return sum(a)+b[0][0]-1; }', encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        self.assert_rejected_in_all_modes(
            'typedef int A[]; int main(void) { A *p=0; return sizeof(*p); }',
            'sizeof requires a complete array type')
        self.assert_rejected_in_all_modes(
            'typedef int A[]; typedef A B[2]; int main(void) { return 0; }',
            'array element type cannot be incomplete')

    def test_incomplete_array_typedef_inferred_bounds(self):
        programs = []
        for width in range(1, 5):
            for count in range(1, 16):
                name = f'A{width}_{count}'
                values = ','.join('1' for _ in range(count))
                size = ((count + width - 1) // width) * width * 4
                programs.append(f'typedef int {name}[][{width}]; '
                                f'int f{width}_{count}(void) {{ {name} a={{{values}}}; '
                                f'static_assert(sizeof(a)=={size}); return 0; }}\n')
        programs.append('int main(void) { return 0; }\n')
        self.source.write_text(''.join(programs), encoding="utf-8")
        result = self.run_compiler('--check', self.source)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_recursive_declarators_all_modes(self):
        self.source.write_text(
            'typedef int F(int); int add(int n) { return n+1; }\n'
            'int (*fn[2])(int) = {0, add}; '
            'int (*(*factory(void))[2])(int) { return &fn; }\n'
            'int main(void) { F (*p) = (*factory())[1]; return p(41); }\n',
            encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        self.assert_rejected_in_all_modes(
            'typedef int F(int); F v[2]; int main(void) { return 0; }',
            'array element type cannot be a function')

    def test_nested_named_declarator_sizes(self):
        rng = random.Random(41473)
        programs = []
        for i in range(90):
            groups, pointers = rng.randrange(1, 6), rng.randrange(1, 5)
            declarator = '(' * groups + '*' * pointers + 'p' + ')' * groups
            sizes = ''.join(f'static_assert(sizeof({"*" * j}p) == {12 if j == pointers else 8}); '
                            for j in range(pointers + 1))
            programs.append(f'int f{i}(void) {{ int {declarator}[3]; {sizes} return 0; }}\n')
        programs.append('int main(void) { return 0; }\n')
        self.source.write_text(''.join(programs), encoding="utf-8")
        result = self.run_compiler('--check', self.source)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_alternating_array_and_pointer_typedef_layouts(self):
        rng = random.Random(311293)
        programs = []
        for case in range(100):
            typ = f'T{case}_0'
            programs.append(f'typedef int {typ};\n')
            size, alignment = 4, 4
            for level in range(5):
                next_typ = f'T{case}_{level + 1}'
                if rng.randrange(2):
                    bound = rng.randrange(1, 5)
                    programs.append(f'typedef {typ} {next_typ}[{bound}];\n')
                    size *= bound
                else:
                    programs.append(f'typedef {typ} *{next_typ};\n')
                    size, alignment = 8, 8
                typ = next_typ
            programs.append(f'static_assert(sizeof({typ}) == {size}); '
                            f'static_assert(alignof({typ}) == {alignment});\n')
            programs.append(f'struct S{case} {{ char c; {typ} f; }}; '
                            f'static_assert(sizeof(struct S{case}) == {alignment + size}); '
                            f'int f{case}(void) {{ struct S{case} s; '
                            f'return sizeof(s.f) == {size}; }}\n')
        programs.append('int main(void) { return 0; }\n')
        self.source.write_text(''.join(programs), encoding="utf-8")
        result = self.run_compiler('--check', self.source)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_recursive_named_array_pointer_layouts(self):
        programs = []
        for mask in range(128):
            declarator = 'value'
            layers = []
            for bit in range(7):
                if mask & (1 << bit):
                    declarator = '*' + declarator
                    layers.append(('pointer', 0))
                else:
                    if declarator.startswith('*'):
                        declarator = '(' + declarator + ')'
                    declarator += '[2]'
                    layers.append(('array', 2))
            size = 4
            for kind, bound in reversed(layers):
                size = 8 if kind == 'pointer' else size * bound
            programs.append(f'int f{mask}(void) {{ int {declarator}; '
                            f'static_assert(sizeof(value) == {size}); return 0; }}\n')
        programs.append('int main(void) { return 0; }\n')
        self.source.write_text(''.join(programs), encoding="utf-8")
        result = self.run_compiler('--check', self.source)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_recursive_function_array_pointer_layouts(self):
        rng = random.Random(767676)
        programs = []
        for case in range(160):
            layers = []
            array = False
            size = 4
            for _ in range(5):
                choice = rng.randrange(3)
                if choice == 0 or (choice == 2 and array):
                    layers.append('pointer')
                    size, array = 8, False
                elif choice == 1:
                    layers.append('array')
                    size, array = size * 2, True
                else:
                    # Function types may not return an array. Immediately
                    # wrap each function in a pointer to form an object type.
                    layers.extend(('function', 'pointer'))
                    size, array = 8, False
            declarator = 'value'
            for layer in reversed(layers):
                if layer == 'pointer':
                    declarator = '*' + declarator
                else:
                    if declarator.startswith('*'):
                        declarator = '(' + declarator + ')'
                    declarator += '[2]' if layer == 'array' else '(int)'
            programs.append(f'int f{case}(void) {{ int {declarator}; '
                            f'static_assert(sizeof(value) == {size}); return 0; }}\n')
        programs.append('int main(void) { return 0; }\n')
        self.source.write_text(''.join(programs), encoding="utf-8")
        result = self.run_compiler('--check', self.source)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_named_declarator_nesting_is_bounded(self):
        name = '(' * 65 + '*p' + ')' * 65
        self.assert_rejected_in_all_modes(
            f'int main(void) {{ int {name}[2]; return 0; }}',
            'declarator nesting exceeds 64')
        name = '(' + '*' * 65 + 'p)'
        self.assert_rejected_in_all_modes(
            f'int main(void) {{ int {name}[2]; return 0; }}',
            'declarator pointer nesting exceeds 64')

    def test_function_array_and_abstract_types_all_modes(self):
        self.source.write_text(
            'int f(int n) { return n + 1; } int (*a[])(int) = {f};\n'
            'static_assert(sizeof(int (*)(int)) == 8);\n'
            'int main(void) { return ((int (*)(int))a[0])(41); }\n', encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        self.assert_rejected_in_all_modes(
            'int main(void) { return sizeof(void (*)[3]); }',
            'array element type cannot be void')

    def test_universal_character_names_all_modes(self):
        self.source.write_text(
            r'#define TEXT "\u041f\u0440\U0001F600"' + '\n' +
            'char s[] = TEXT; static_assert(sizeof(s) == 9); int main(void) { return s[0]; }',
            encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        self.assert_rejected_in_all_modes(
            r'int main(void) { char *s = "\ud800"; return 0; }', 'invalid string escape')

    def test_function_parameter_declarators_all_modes(self):
        self.source.write_text(
            'int apply(int (*)(int), int); int add(int n) { return n + 1; }\n'
            'int apply(int fn(int), int n) { return fn(n); }\n'
            'int main(void) { return apply(add, 41); }\n', encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        self.assert_rejected_in_all_modes(
            'int apply(int (*fn)(int)); int apply(int fn(long n)) { return fn(1); }',
            'incompatible function declarations')

    def test_nested_function_parameters_are_bounded(self):
        callback = "int"
        for _ in range(80):
            callback = f"int (*)({callback})"
        self.assert_rejected_in_all_modes(
            f"int apply({callback}); int main(void) {{ return 0; }}",
            'function parameter nesting exceeds 64')

    def test_compound_literals_all_modes(self):
        self.source.write_text(
            'struct P { int a; int b; }; int *p = (int[]){20, 22};\n'
            'int main(void) { struct P q = (struct P){p[0], p[1]}; '
            'int *v = (int[]){q.a, q.b}; return v[0] + v[1]; }\n', encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        self.assert_rejected_in_all_modes(
            'int main() { static int *p = (int[]){42}; return *p; }',
            'compound literal in a static local initializer')

    def test_c11_aliases_and_sizeof_unary_all_modes(self):
        self.source.write_text(
            '#define bit _Bool\n_Static_assert(_Alignof(int) == 4, "alignment");\n'
            'int main(void) { bit x = 5; int a[3]; '
            '_Static_assert(sizeof a == 12, "size"); return x ? 42 : 0; }\n', encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.output.unlink()
        self.assert_rejected_in_all_modes(
            '_Static_assert(_Alignof(int) == 3, "bad alignment"); int main() { return 0; }',
            'static assertion failed')

    def test_inferred_struct_array_bounds_cursor(self):
        rng = random.Random(92037)
        programs = ["struct P { int a; int b; int c; };\n"]
        for case in range(120):
            cursor = high = 0
            entries = []
            for _ in range(rng.randrange(2, 9)):
                choice = rng.randrange(4)
                value = rng.randrange(1, 50)
                if choice == 0:
                    index, field = rng.randrange(5), rng.randrange(3)
                    entries.append(f"[{index}].{'abc'[field]} = {value}")
                    cursor = index * 3 + field + 1
                elif choice == 1:
                    index = rng.randrange(5)
                    entries.append(f"[{index}] = {{{value}}}")
                    cursor = index * 3 + 3
                elif choice == 2 and cursor % 3 == 0:
                    entries.append(f"{{{value}}}")
                    cursor += 3
                else:
                    entries.append(str(value))
                    cursor += 1
                high = max(high, (cursor + 2) // 3)
            programs.append(f"int f{case}(void) {{ struct P a[] = {{ {', '.join(entries)} }}; "
                            f"static_assert(sizeof(a) == {high * 12}); return 0; }}\n")
        programs.append("int main(void) { return 0; }\n")
        self.source.write_text("".join(programs), encoding="utf-8")
        result = self.run_compiler("--check", self.source)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_inferred_nested_struct_array_bounds_cursor(self):
        rng = random.Random(61814)
        programs = ["struct P { int x[2]; int y; };\n"]
        for case in range(150):
            cursor = high = 0
            entries = []
            for _ in range(rng.randrange(2, 9)):
                choice = rng.randrange(5)
                value = rng.randrange(1, 50)
                index = rng.randrange(5)
                if choice == 0:
                    field = rng.randrange(3)
                    member = f"x[{field}]" if field < 2 else "y"
                    entries.append(f"[{index}].{member} = {value}")
                    cursor = index * 3 + field + 1
                elif choice == 1:
                    entries.append(f"[{index}].x = {{{value}}}")
                    cursor = index * 3 + 2
                elif choice == 2:
                    entries.append(f"[{index}] = {{{{{value}}}, {value}}}")
                    cursor = index * 3 + 3
                elif choice == 3 and cursor % 3 == 0:
                    entries.append(f"{{{{{value}}}, {value}}}")
                    cursor += 3
                else:
                    entries.append(str(value))
                    cursor += 1
                high = max(high, (cursor + 2) // 3)
            programs.append(f"int g{case}(void) {{ struct P a[] = {{ {', '.join(entries)} }}; "
                            f"static_assert(sizeof(a) == {high * 12}); return 0; }}\n")
        programs.append("int main(void) { return 0; }\n")
        self.source.write_text("".join(programs), encoding="utf-8")
        result = self.run_compiler("--check", self.source)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_inferred_heterogeneous_struct_bounds_cursor(self):
        rng = random.Random(43212)
        programs = ["struct Q { int x; int y; }; struct P { int a; struct Q q; int x[2]; };\n"]
        for case in range(120):
            cursor = high = 0
            entries = []
            for _ in range(rng.randrange(2, 9)):
                choice, value, index = rng.randrange(6), rng.randrange(1, 50), rng.randrange(5)
                if choice == 0:
                    field = rng.randrange(5)
                    member = ("a", "q.x", "q.y", "x[0]", "x[1]")[field]
                    entries.append(f"[{index}].{member} = {value}")
                    cursor = index * 5 + field + 1
                elif choice == 1:
                    entries.append(f"[{index}].q = {{{value}}}")
                    cursor = index * 5 + 3
                elif choice == 2:
                    entries.append(f"[{index}].x = {{{value}}}")
                    cursor = index * 5 + 5
                elif choice == 3:
                    entries.append(f"[{index}] = {{{value}, {{{value}}}, {{{value}}}}}")
                    cursor = index * 5 + 5
                elif choice == 4 and cursor % 5 == 0:
                    entries.append(f"{{{value}, {{{value}}}, {{{value}}}}}")
                    cursor += 5
                else:
                    entries.append(str(value))
                    cursor += 1
                high = max(high, (cursor + 4) // 5)
            programs.append(f"int h{case}(void) {{ struct P a[] = {{ {', '.join(entries)} }}; "
                            f"static_assert(sizeof(a) == {high * 20}); return 0; }}\n")
        programs.append("int main(void) { return 0; }\n")
        self.source.write_text("".join(programs), encoding="utf-8")
        result = self.run_compiler("--check", self.source)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_inferred_nested_shape_complexity_is_bounded(self):
        definitions = ["struct T0 { int x; };\n"]
        for i in range(1, 17):
            definitions.append(f"struct T{i} {{ struct T{i-1} a; struct T{i-1} b; }};\n")
        definitions.append("int main(void) { struct T16 a[] = {1, 2}; return 0; }\n")
        self.source.write_text("".join(definitions), encoding="utf-8")
        result = self.run_compiler("--check", self.source)
        self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("array requires an inferable bound", result.stdout)

    def test_integer_constant_arithmetic_llp64(self):
        rng = random.Random(6123)
        assertions = []
        for width in (32, 64):
            suffix = "u" if width == 32 else "ull"
            mask = (1 << width) - 1
            for _ in range(250):
                a, b, shift = rng.getrandbits(width), rng.getrandbits(width), rng.randrange(width)
                operations = [("+", (a + b) & mask), ("-", (a - b) & mask),
                              ("*", (a * b) & mask), ("&", a & b), ("|", a | b),
                              ("^", a ^ b), (">>", a >> shift), ("<<", (a << shift) & mask)]
                op, expected = rng.choice(operations)
                rhs = str(shift) if op in ("<<", ">>") else str(b) + suffix
                assertions.append(f"static_assert(({a}{suffix} {op} {rhs}) == {expected}{suffix});")
        for _ in range(200):
            a, b = rng.randrange(-2147483647, 2147483648), rng.getrandbits(32)
            expected = int((a & 0xffffffff) < b)
            assertions.append(f"static_assert((({a}) < {b}u) == {expected});")
        self.source.write_text("\n".join(assertions) + "\nint main() { return 0; }\n", encoding="utf-8")
        result = self.run_compiler("--check", self.source)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_invalid_static_assert_rejected_in_all_modes(self):
        self.assert_rejected_in_all_modes(
            'static_assert(0, "broken"); int main() { return 0; }\n', "static assertion failed")

    def test_global_address_compiles_in_all_production_modes(self):
        self.source.write_text("int x; int main() { int* p = &x; return 0; }\n", encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_invalid_aggregate_layout_diagnosed_in_all_modes(self):
        self.assert_rejected_in_all_modes(
            "struct Cycle { struct Cycle next; }; int main() { return 0; }\n",
            "recursive aggregate by value")

    def test_sysroot_64_bit_types_compile(self):
        self.source.write_text('#include <std/stddef.hp>\n#include <std/stdint.hp>\n'
                               'int main() { size_t n = sizeof(int*); uintptr_t p = 4294967296; '
                               'int64_t x = (int64_t)p; return n == 8 && x == 4294967296; }\n', encoding="utf-8")
        result = self.run_compiler(self.source, "-o", self.output, "--sysroot", SYSROOT)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_link_separate_objects_and_reject_damaged_object(self):
        other = self.root / "other.cp"
        other_object = self.root / "other.cpo"
        main_object = self.root / "main.cpo"
        other.write_text('int add(int x) { return x + 1; }\n', encoding="utf-8")
        self.source.write_text('extern int add(int x); int main() { int (*f)(int) = add; return f(41); }\n', encoding="utf-8")
        for source, obj in ((other, other_object), (self.source, main_object)):
            result = self.run_compiler("-c", source, "-o", obj, "--sysroot", SYSROOT)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(obj.read_bytes()[:8], b"CPOB\x0c\x00\x00\x00")
        result = self.run_compiler("--link", other_object, main_object, "-o", self.output)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(self.output.read_bytes()[:4], b"OSAP")
        damaged = bytearray(main_object.read_bytes())
        damaged[20:28] = b"\xff" * 8  # symbols_offset
        main_object.write_bytes(damaged)
        self.output.write_bytes(b"keep")
        result = self.run_compiler("--link", other_object, main_object, "-o", self.output)
        self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("invalid object file structure", result.stdout)
        self.assertEqual(self.output.read_bytes(), b"keep")

    def test_invalid_token_is_not_silently_discarded(self):
        self.assert_rejected_in_all_modes("int main() { return @1; }\n", "invalid token")

    def test_unterminated_block_comment_rejected_in_all_modes(self):
        self.assert_rejected_in_all_modes("int main() { return 0; }\n/* unfinished\n", "unterminated block comment")

    def test_unterminated_comment_location(self):
        self.source.write_text("int main() { return 0; }\n   /* unfinished", encoding="utf-8")
        result = self.run_compiler("--check", self.source)
        self.assertNotEqual(result.returncode, 0)
        errors = json.loads(result.stdout)
        self.assertTrue(any(e["line"] == 2 and e["column"] == 4 and
                            "unterminated block comment" in e["message"] for e in errors), errors)

    def test_unterminated_comment_in_include(self):
        (self.root / "bad.hp").write_text("int x;\n  /* unfinished\n", encoding="utf-8")
        self.assert_rejected_in_all_modes('#include "bad.hp"\nint main() { return 0; }\n',
                                          "unterminated block comment")

    def test_comments_are_processed_before_directives(self):
        self.source.write_text('/* comment\n#unknown ignored\n*/\n'
                               '/*prefix*/ #define ANSWER 42 /*suffix*/\n'
                               'int main() { return ANSWER; }\n', encoding="utf-8")
        result = self.run_compiler(self.source, "-o", self.output, "--sysroot", SYSROOT)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertTrue(self.output.exists())

    def test_comment_markers_inside_literals_are_preserved(self):
        self.source.write_text('int main() { char* s = "/* not a comment */ //"; return s[0]; }\n',
                               encoding="utf-8")
        result = self.run_compiler(self.source, "-o", self.output, "--sysroot", SYSROOT)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_multiline_string_literal_is_rejected(self):
        self.assert_rejected_in_all_modes('int main() { char* s = "first\nsecond"; return 0; }\n', "invalid token")

    def test_backslash_newline_splicing(self):
        self.source.write_text('int main() { char* s = "first\\\nsecond"; return s[0]; }\n', encoding="utf-8")
        result = self.run_compiler(self.source, "-o", self.output, "--sysroot", SYSROOT)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_unterminated_string_at_eof_is_rejected(self):
        self.assert_rejected_in_all_modes('int main() { char* s = "unfinished', "invalid token")

    def test_embedded_nul_is_not_eof(self):
        self.assert_rejected_in_all_modes('int main() { return 0; }\x00 ignored\n', "NUL byte in source")

    def test_embedded_nul_in_comment_is_rejected(self):
        self.assert_rejected_in_all_modes('/* comment \x00 */ int main() { return 0; }\n', "NUL byte in source")

    def test_unknown_directive_is_not_ignored(self):
        self.assert_rejected_in_all_modes("#unknown anything\nint main() { return 0; }\n",
                                          "unknown preprocessor directive")

    def test_invalid_macro_replacement(self):
        self.assert_rejected_in_all_modes("#define X @1\nint main() { return X; }\n",
                                          "invalid macro replacement")

    def test_included_file_error_is_propagated(self):
        (self.root / "bad.hp").write_text("#unknown x\n", encoding="utf-8")
        self.assert_rejected_in_all_modes('#include "bad.hp"\nint main() { return 0; }\n',
                                          "unknown preprocessor directive")

    def test_static_at_top_level_is_accepted(self):
        self.source.write_text("static int f() { return 1; }\n"
                               "int main() { return f(); }\n", encoding="utf-8")
        for args in (("--check", self.source),
                     ("-c", self.source, "-o", self.output, "--sysroot", SYSROOT),
                     (self.source, "-o", self.output, "--sysroot", SYSROOT)):
            result = self.run_compiler(*args)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_recovery_reaches_next_function(self):
        self.source.write_text("static int f() { int y = ; return 1; }\n"
                               "int main() { int x = ; return 0; }\n", encoding="utf-8")
        result = self.run_compiler("--check", self.source)
        self.assertNotEqual(result.returncode, 0)
        errors = json.loads(result.stdout)
        self.assertTrue(any(error["line"] == 1 for error in errors), errors)
        self.assertTrue(any(error["line"] == 2 for error in errors), errors)

    def test_preprocessor_reports_multiple_invalid_tokens(self):
        self.source.write_text("int main() { return @1 $ 2; }\n", encoding="utf-8")
        result = self.run_compiler("--check", self.source)
        self.assertNotEqual(result.returncode, 0)
        self.assertGreaterEqual(len(json.loads(result.stdout)), 2)

    def test_mixed_case_paths_and_include(self):
        directory = self.root / "MixedCase Directory"
        directory.mkdir()
        header = directory / "MixedHeader.hp"
        source = directory / "Main.cp"
        header.write_text("#define ANSWER 42\n", encoding="utf-8")
        source.write_text('#include "MixedHeader.hp"\nint main() { return ANSWER; }\n', encoding="utf-8")
        result = self.run_compiler(source, "-o", self.output, "--sysroot", SYSROOT)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertTrue(self.output.exists())

    def test_distinct_case_sensitive_headers(self):
        upper = self.root / "CaseHeader.hp"
        lower = self.root / "caseheader.hp"
        upper.write_text("#pragma once\n#define UPPER 5\n", encoding="utf-8")
        if lower.exists():
            self.skipTest("filesystem is case-insensitive")
        lower.write_text("#pragma once\n#define LOWER 7\n", encoding="utf-8")
        self.source.write_text('#include "CaseHeader.hp"\n#include "caseheader.hp"\n'
                               'int main() { return UPPER + LOWER; }\n', encoding="utf-8")
        result = self.run_compiler(self.source, "-o", self.output, "--sysroot", SYSROOT)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_pragma_once_recognizes_hard_link_alias(self):
        header = self.root / "Original.hp"
        alias = self.root / "Alias.hp"
        header.write_text("#pragma once\nint answer() { return 42; }\n", encoding="utf-8")
        try:
            os.link(header, alias)
        except (OSError, NotImplementedError) as error:
            self.skipTest(f"hard links not supported: {error}")
        self.source.write_text('#include "Original.hp"\n#include "Alias.hp"\n'
                               'int main() { return answer(); }\n', encoding="utf-8")
        result = self.run_compiler(self.source, "-o", self.output, "--sysroot", SYSROOT)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_valid_include(self):
        (self.root / "ok.hp").write_text("#define ANSWER 42\n", encoding="utf-8")
        self.source.write_text('#include "ok.hp"\nint main() { return ANSWER; }\n',
                               encoding="utf-8")
        result = self.run_compiler(self.source, "-o", self.output, "--sysroot", SYSROOT)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertTrue(self.output.exists())



if __name__ == "__main__":
    unittest.main(verbosity=2)
