# COMPILER V1 — разрыв до практической замены C

Status: ACTIVE
Last updated: 2026-12-02
Baseline commit: `26b93de`
Verification: static inspection + targeted frontend/codegen probes.
Runtime-прогоны на VM в этой сессии не выполнялись.

## 1. Цель

Ближайшая крупная цель проекта — **довести C+ как язык и `oscc` как компилятор
до практической замены C для написания stdlib и ОС**.

v1 не означает C++: классы, наследование, шаблоны, перегрузки, references,
exceptions, RAII и `defer` в цель не входят.

Предлагаемая формулировка target:

> Практическая совместимость с freestanding C11 на 32-битной VM:
> pointer/long — 32 бита, `long long` — 64 бита, `double` — 64 бита.
> Расширения C+ (`bool`, `nullptr`, `enum class`) могут оставаться,
> но обычный C-style код не должен требовать их использования.

Точный набор optional C11 features фиксируется отдельно. Atomics, threads,
complex и wide-char library не должны незаметно блокировать v1, если они не
нужны для ОС.

## 2. Что уже есть

Не нужно начинать компилятор с нуля. В коде уже присутствуют:

- preprocessor с `#include`, `#pragma once`, object-like `#define`;
- lexer/parser с source locations и multi-error recovery;
- AST, semantic analysis, прямая bytecode generation без IR;
- `if/else`, `while`, `do-while`, `for`, `switch`, `break`, `continue`,
  `return`, ternary;
- `struct`, `union`, `enum`, `enum class`, `typedef`;
- указатели, function pointers, локальные одномерные массивы;
- `const`, `extern`, `static` local, арифметика, сравнения, logical ops,
  assignment/compound assignment, `sizeof`, casts;
- `float` и VM float opcodes;
- separate compilation `.cpo`, linker, `.app`;
- LSP diagnostics и VS Code extension;
- sysroot с 18 headers;
- 367 вызовов `check(...)` в test sources. Это размер набора, **не** результат
  последнего прогона.

## 3. Критические ошибки корректности

Эти проблемы надо чинить до расширения языка, иначе новые tests могут давать
ложное «поддержка есть».

### 3.1. Lexer/preprocessor errors не всегда проваливают компиляцию

`Preprocessor::append_tokens_from_text()` добавляет ошибку на `ERROR_TOKEN`,
но продолжает работу и возвращает `true`. `main.cpp` проверяет только
результат `process()`, а не `has_errors()`.

Подтверждённый probe:

```c
int main() {
    int a = 6;
    return ~a;
}
```

`~` превращается в `ERROR_TOKEN`, затем фактически исчезает, и компилятор
успешно собирает `return a`. Это не поддержка bitwise NOT, а silent miscompile.

Аналогично неизвестные directives `#if`, `#ifdef`, `#ifndef`, `#else`, `#endif`,
`#undef` могут попасть в ошибки preprocessor, но не остановить pipeline.

### 3.2. `static` на уровне функции может подвешивать compiler

Probe:

```c
static int f() { return 1; }
int main() { return f(); }
```

не завершился за 5 секунд и был убит ОС. Top-level `static` не разобран как
штатное объявление; recovery в этом пути требует отдельного исправления.

### 3.3. `--check` проверяет не все ошибки

Все три режима `main.cpp` должны проверять `preprocessor.has_errors()` после
`process()`, даже если `process()` вернул `true`. Нужны negative tests,
которые гарантируют ненулевой exit code и JSON diagnostics.

## 4. Gap matrix

### 4.1. Операторы и выражения

| Возможность C | Состояние | Приоритет |
|---|---|---|
| `+ - * / %`, comparisons, `&&`, `||`, `!`, `?:` | есть | — |
| `=`, `+=`, `-=`, `*=`, `/=`, `%=` | есть | — |
| `++`, `--`, `[]`, `.`, `->`, casts, `sizeof` | есть, с ограничениями | P1 audit |
| `&`, `|`, `^`, `~` | нет | **P0** |
| `<<`, `>>` | нет | **P0** |
| `&=`, `|=`, `^=`, `<<=`, `>>=` | нет | **P0** |
| unary `+` | нет | P1 |
| comma operator | нет | P1 |
| compound literals `(T){...}` | нет | P1 |
| `_Generic` | нет | P2 / optional |
| `_Alignof` | нет | P1 |

Для bitwise/shift операций недостаточно parser: в VM opcode set сейчас нет
соответствующих инструкций. Потребуется согласованное изменение lexer,
parser, AST, semantic, codegen, `opcode.h`, MASM VM и reference VM.

### 4.2. Литералы

| Возможность | Состояние |
|---|---|
| Decimal integer | есть |
| Hex `0x...`, octal с корректной базой, binary `0b...` | нет |
| Integer suffixes `u`, `l`, `ll` | нет |
| Float exponent `1e-3` | нет |
| Float suffixes `f`, `l` | нет |
| Полные C escapes (`\x..`, octal, `\a`, `\b`, `\f`, `\v`, `\?`) | нет |
| Concatenation соседних string literals | нет |
| Wide/unicode literals | нет / optional |

Особенно опасно, что `010` сейчас воспринимается как decimal 10, а не octal 8.
Это silent semantic mismatch с C.

### 4.3. Объявления и область видимости

| Возможность | Состояние |
|---|---|
| Простые local/global declarations | есть |
| Multiple declarators `int a, b;` | нет |
| Function prototypes `int f(int);` без `extern` | нет |
| Корректное сосуществование declaration + definition в одном TU | нет |
| Top-level `static` functions/variables | нет; probe зависает |
| `int f(void)` как пустой parameter list | нет; `void` трактуется как параметр |
| Global arrays | нет |
| Local arrays с literal size | есть |
| Multidimensional arrays | нет |
| Array/aggregate initializer lists | нет |
| Designated initializers | нет |
| Flexible array members | нет |
| Block-scope `typedef`, type declarations | нет |
| `goto` и labels | нет |
| `register`, `auto`, `inline`, `restrict` | нет |
| `volatile` | нет; важен для MMIO |
| `_Static_assert`, `_Noreturn` | нет |

### 4.4. Типы и conversions

| Возможность | Состояние |
|---|---|
| `char`, `short`, `int`, `long`, `float`, `bool` | есть, 32-bit VM model |
| `unsigned` / `signed` | частично; порядок specifier ограничен |
| `double`, `long double` | нет |
| `long long` и 64-bit integer ops | нет |
| `_Bool` spelling | нет, есть только `bool` extension |
| `void *` implicit conversions | нет |
| Pointer ↔ integer casts | не подтверждены как C-compatible |
| Integer promotions | не реализованы полноценно |
| Usual arithmetic conversions | не реализованы полноценно |
| Signed/unsigned в type identity | `is_same_type()` не сравнивает `is_unsigned` |
| `const` в type identity | `is_same_type()` игнорирует const-поля |

Для stdlib и OS особенно важны `void *`, `size_t`, `intptr_t`, `uintptr_t`,
корректные pointer casts, integer promotion и предсказуемые conversions.

### 4.5. Struct / union / ABI

Базовые поля, member access и union существуют, но C ABI не завершён.

- Layout сейчас складывает поля подряд без C alignment/padding.
  Probe `struct P { char c; int i; short s; };` дал `sizeof == 7`;
  при 32-битных int/short типичный C layout требует 12.
- Нет bitfields.
- Нет array fields.
- Нет flexible array members.
- Нет forward declarations и incomplete aggregate types.
- `return struct` запрещён semantic analyzer.
- Передача struct by value проходит frontend probe, но ABI/codegen требует
  runtime-проверки: аргумент-агрегат в codegen представляется адресом,
  а generic call path рассчитан на 32-битные stack slots.
- Struct assignment проходит frontend probe, но generic assignment codegen
  использует `STORE_32`; копирование всего aggregate не подтверждено и,
  судя по коду, не реализовано.

Это **P0** для C stdlib: структуры, буферы, `div_t`, `FILE`-подобные объекты,
парсинг форматов и OS ABI без этого нормально не написать.

### 4.6. Функции и variadic ABI

- Function pointers и indirect calls есть.
- Variadic functions `...` и `va_list` отсутствуют.
- `__syscall` сейчас специальная форма с literal syscall id, а не общий C ABI.
- Нужны правила передачи аргументов, return values, aggregate returns,
  stack cleanup, caller/callee-saved state и преобразования типов.

Без variadic functions нельзя нормально реализовать `printf`-семейство
и многие C APIs.

### 4.7. Preprocessor

Есть: `#include`, `#pragma once`, object-like macros, include path resolution.

Нет:

- `#if`, `#ifdef`, `#ifndef`, `#elif`, `#else`, `#endif`;
- `defined(...)`;
- `#undef`;
- function-like macros;
- variadic macros;
- `#` stringification и `##` token pasting;
- predefined macros (`__FILE__`, `__LINE__`, `__STDC__`, version macros);
- нормального include guard workflow без `#ifndef`;
- диагностики неизвестных directives как fatal errors.

**P0/P1:** conditional directives и function-like macros нужны практически
любой переносимой C-библиотеке. Для OS stdlib также критичны `#ifdef`-конфиги.

### 4.8. VM и executable limits

- Stack slots и большинство операций 32-битные.
- Для `long long` нужен pair/memory representation и операции над ним.
- Для `double` нужны 64-битные load/store, arithmetic/compare/conversions.
- Нет bitwise/shift opcodes.
- `MAX_GLOBALS = 256`, `MAX_FRAMES = 1024`, `MAX_STACK = 65536` — нужно
  решить, достаточно ли этого для целевой ОС, и как сообщать о превышении.
- Новый `.app` format всё равно планируется; нельзя случайно закрепить
  текущий ad-hoc ABI как окончательный.
- Нужна reference C++ VM implementation, иначе compiler v1 нельзя нормально
  проверять в Linux/agent workflow.

### 4.9. Stdlib и toolchain

Текущий sysroot полезен, но это не завершённая C standard library:

- нет отдельного собранного `stdlib.cp`/archive, хотя comments ссылаются на него;
- нет `tools/make_api.py`;
- не хватает C-compatible `stdarg`, `float`, `stdalign`, `stdnoreturn`,
  частей `stdio`, `stdlib`, `string`, `math`;
- нет `printf`/`scanf`-семейства, allocation API, нормального `errno` linkage
  для всех режимов;
- для OS нужны compiler builtins/intrinsics: memory operations, direct
  memory access, syscall/hypercall wrapper, possibly atomics;
- для крупных проектов нужен library/archive flow, а не ручной список `.cpo`;
- LSP/semantic tokens/completion не блокируют v1 compiler, но diagnostics
  должны покрывать новый syntax.

## 5. Предлагаемый порядок работ

### Phase 0 — надёжный фундамент

1. Восстановить checked-in Windows build.
2. Добавить reference C++ VM backend и cross-platform CMake/CTest.
3. Прогнать существующие tests и записать реальный baseline.
4. Исправить propagation lexer/preprocessor errors.
5. Исправить top-level `static` hang и добавить negative/recovery tests.
6. Завести feature matrix: positive compile/run, negative diagnostics,
   linker tests, ABI layout tests.

### Phase 1 — базовый C syntax, необходимый каждый день

1. Bitwise/shift operators и assignments.
2. Hex/octal/binary literals, suffixes, exponent floats, escapes.
3. Unary `+`, comma operator.
4. Multiple declarators, normal prototypes, `int f(void)`.
5. Global/local arrays, initializer lists, multidimensional arrays.
6. `void *`, pointer conversions, `size_t`/`intptr_t` support.
7. `goto`/labels, `volatile`, `inline`, `restrict` parsing/semantics.

### Phase 2 — preprocessor для реальных библиотек

1. Conditional directives и `defined`.
2. `#undef`, predefined macros.
3. Function-like и variadic macros.
4. Stringification/token pasting.
5. Macro expansion tests: recursion, self-reference, commas, empty args,
   include guards, nested conditionals.

### Phase 3 — aggregates, ABI и variadic functions

1. Alignment/padding и проверяемый struct/union layout.
2. Array fields, flexible arrays, bitfields.
3. Struct assignment, pass-by-value и return-by-value.
4. Forward/incomplete types там, где они нужны.
5. Variadic functions и `stdarg` ABI.
6. Compound literals и designated initializers.

### Phase 4 — полная type system

1. Integer promotions и usual arithmetic conversions.
2. Signed/unsigned-aware type identity и diagnostics.
3. `long long`, 64-bit arithmetic/codegen.
4. `double`, `long double` policy, conversions и math support.
5. `_Alignof`, `_Static_assert`, `_Noreturn`, при необходимости `_Generic`.
6. `const`/`volatile` correctness.

### Phase 5 — stdlib и OS readiness

1. Собрать stdlib как отдельную библиотеку, а не только header-only набор.
2. Довести freestanding headers и C-compatible names.
3. Добавить compiler intrinsics/builtins и документированный syscall ABI.
4. Добавить archive/library linking для больших проектов.
5. Написать на C+ нетривиальную stdlib/OS userland часть и использовать её
   как integration test.
6. Обновить LSP diagnostics под новый syntax.

## 6. Definition of Done для compiler v1

v1 можно считать достигнутым, когда:

- nontrivial multi-file C11-style freestanding project компилируется и
  запускается без C++-конструкций;
- реализованы все P0/P1 пункты либо явно вынесены в optional часть;
- есть runtime tests на reference VM и Windows MASM VM;
- нет известных silent acceptance/miscompile случаев вроде `~`;
- нет известных compiler hangs на invalid input;
- struct layout, integer conversions, pointer conversions и varargs ABI
  покрыты отдельными tests;
- stdlib и пример OS userland собираются из исходников в репозитории;
- `NOW.md`, `BUILD.md` и test results обновлены по фактическим прогонам.

## 7. Что не делать сейчас

- Не начинать IR/optimizer до закрытия C feature gaps.
- Не добавлять классы/templates/OOP.
- Не переписывать tests на GoogleTest ради самой миграции.
- Не проектировать окончательный `.app` vNext одновременно с каждой мелкой
  language feature; сначала зафиксировать requirements.
- Не считать frontend-only probe доказательством runtime support.

## 8. Ближайший практический шаг

После восстановления build baseline — **Phase 0 + первый вертикальный срез
Phase 1**: reference VM/test runner, затем bitwise/shift operators со всеми
слоями и tests. Это даст быстрый видимый результат и проверит весь pipeline,
а не только parser.