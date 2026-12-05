"""End-to-end tests for the opt-in oscc VM64 command line path."""
import pathlib
import subprocess
import sys
import tempfile
import unittest

OSCC = pathlib.Path(sys.argv[1]).resolve()
sys.argv[1:] = []


class Vm64CliTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = pathlib.Path(self.temp.name)
        self.source = self.root / "main.cp"
        self.image = self.root / "program.tv64"

    def command(self, *args):
        return subprocess.run([str(OSCC), *map(str, args)], cwd=self.root,
                              capture_output=True, text=True, timeout=15)

    def compile(self, source):
        self.source.write_text(source, encoding="utf-8")
        return self.command("--experimental-vm64-compile", self.source, "-o", self.image)

    def assert_result(self, source, value):
        built = self.compile(source)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        self.assertEqual(self.image.read_bytes()[:4], b"TV64")
        result = self.command("--experimental-vm64-run", self.image)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(result.stdout.strip(), f"VM64 result: {value}")

    def test_functions_loops_globals_and_pointer(self):
        self.assert_result("""
int saved = 2;
int calculate(int* p, int n) {
    int sum = 0;
    for (int i = 0; i < n; i++) { sum = sum + *p; }
    return sum;
}
int main() { int x = 8; return calculate(&x, 5) + saved; }
""", 42)

    def test_strings_and_callbacks(self):
        self.assert_result("""
typedef int (*CharScore)(char);
char* message = "OSFS";
int score(char letter) {
    if (letter == 'O') return 10;
    if (letter == 'S') return 11;
    if (letter == 'F') return 10;
    return 0;
}
int sum_chars(char* text, CharScore operation) {
    int total = 0;
    int index = 0;
    while (text[index]) { total = total + operation(text[index]); index++; }
    return total;
}
int main() { return sum_chars(message, score); }
""", 42)

    def test_masm_stack_subset_and_unsupported_program(self):
        built = self.compile("int main() { return 40 + 2; }")
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        result = self.command("--experimental-vm64-run-masm", self.image)
        if sys.platform == "win32":
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout.strip(), "VM64 result: 42")
            built = self.compile("int main() { int x = 42; int *p = &x; return *p; }")
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = self.command("--experimental-vm64-run-masm", self.image)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout.strip(), "VM64 result: 42")
            built = self.compile("int main() { return 42 / 2; }")
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = self.command("--experimental-vm64-run-masm", self.image)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("unsupported", result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("unavailable", result.stderr)

    def test_target_pointer_size(self):
        self.assert_result("int main() { return sizeof(int*); }", 8)

    def test_function_pointer(self):
        self.assert_result('''
typedef int (*Fn)(int);
int add(int x) { return x + 1; }
int apply(Fn operation, int value) { return operation(value); }
int main() { return apply(add, 41); }
''', 42)

    def test_null_function_pointer_call(self):
        built = self.compile("int main() { int (*fn)(int) = nullptr; return fn(42); }")
        self.assertEqual(built.returncode, 0, built.stderr)
        result = self.command("--experimental-vm64-run", self.image)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("invalid function", result.stderr)

    def test_string_and_char_pointer_function(self):
        self.assert_result('''
char* message = "hello";
int length(char* s) { int n = 0; while (s[n]) { n++; } return n; }
int main() { return length(message); }
''', 5)

    def test_string_embedded_null(self):
        self.assert_result(r'int main() { char* s = "a\0b"; return s[2]; }', 98)

    def test_short_pointer_and_array(self):
        self.assert_result("int main() { short a[3]; a[0] = 7; a[1] = 42; short* p = a; return *(p + 1); }", 42)

    def test_char_pointer_sign_extension(self):
        self.assert_result("int main() { char x = 1; char* p = &x; *p = 255; return *p; }", -1)

    def test_sizeof_local_array(self):
        self.assert_result("int main() { int values[3]; return sizeof(values); }", 12)

    def test_sizeof_pointer_variable(self):
        self.assert_result("int main() { int x = 4; int* p = &x; return sizeof(p); }", 8)

    def test_target_aggregate_size(self):
        self.assert_result("struct Pair { char a; int* p; }; int main() { return sizeof(struct Pair); }", 16)

    def test_negative_result(self):
        self.assert_result("int main() { return -1; }", -1)

    def test_preprocessor_file(self):
        (self.root / "answer.hp").write_text("#define ANSWER 42\n", encoding="utf-8")
        self.assert_result('#include "answer.hp"\nint main() { return ANSWER; }', 42)

    def test_custom_sysroot(self):
        sysroot = self.root / "custom-sysroot"
        sysroot.mkdir()
        (sysroot / "custom.hp").write_text("#define ANSWER 42\n", encoding="utf-8")
        self.source.write_text('#include <custom.hp>\nint main() { return ANSWER; }', encoding="utf-8")
        built = self.command("--experimental-vm64-compile", self.source, "-o", self.image,
                             "--sysroot", sysroot)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        result = self.command("--experimental-vm64-run", self.image)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(result.stdout.strip(), "VM64 result: 42")

    def test_unsupported_source_does_not_overwrite_image(self):
        self.image.write_bytes(b"keep")
        result = self.compile("int main() { return sizeof(int*) + 1; }")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("unsupported", result.stderr)
        self.assertEqual(self.image.read_bytes(), b"keep")

    def test_invalid_source_is_rejected(self):
        result = self.compile("int main() { return @1; }")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("invalid token", result.stderr)
        self.assertFalse(self.image.exists())

    def test_runtime_error(self):
        built = self.compile("int main() { int* p = nullptr; return *p; }")
        self.assertEqual(built.returncode, 0, built.stderr)
        result = self.command("--experimental-vm64-run", self.image)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("invalid guest memory access", result.stderr)

    def test_step_limit(self):
        built = self.compile("int main() { while (1) { } return 0; }")
        self.assertEqual(built.returncode, 0, built.stderr)
        result = self.command("--experimental-vm64-run", self.image)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("step limit", result.stderr)

    def test_corrupt_or_missing_image(self):
        self.image.write_bytes(b"bad")
        result = self.command("--experimental-vm64-run", self.image)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("invalid image", result.stderr)
        result = self.command("--experimental-vm64-run", self.root / "missing.tv64")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("cannot open", result.stderr)

    def test_oversized_image_rejected(self):
        with self.image.open("wb") as file:
            file.truncate(16 * 1024 * 1024 + 1)
        result = self.command("--experimental-vm64-run", self.image)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("oversized", result.stderr)

    def test_reject_overwriting_source(self):
        original = "int main() { return 42; }\n"
        self.source.write_text(original, encoding="utf-8")
        result = self.command("--experimental-vm64-compile", self.source, "-o", self.source)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(self.source.read_text(encoding="utf-8"), original)

    def test_arguments(self):
        self.source.write_text("int main() { return 0; }", encoding="utf-8")
        for args in (("--experimental-vm64-compile",),
                     ("--experimental-vm64-compile", self.source),
                     ("--experimental-vm64-compile", self.source, "-o"),
                     ("--experimental-vm64-compile", self.source, "--unexpected"),
                     ("--experimental-vm64-run",),
                     ("--experimental-vm64-run", self.image, "extra")):
            with self.subTest(args=args):
                result = self.command(*args)
                self.assertNotEqual(result.returncode, 0)
                self.assertFalse(self.image.exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
