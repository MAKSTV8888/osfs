# COMPILER V1 — разрыв до практической замены C

> Это подробный аудит, а не утверждённая последовательность работ. Новая
> дорожная карта и текущий подход к задачам — в [ROADMAP.md](ROADMAP.md).
> Прежние Phase 0–5 ниже сохранены как материал, но их порядок и требования
> к промежуточной работоспособности не являются текущим планом.

Status: ACTIVE
Last updated: 2026-12-02
Baseline commit: `26b93de`
Verification: аудит baseline + Linux CMake/CTest и reference VM.
Пользователь сообщил успешный Windows/MASM прогон на `8e6a9df`;
текущие изменения там ещё не проверены. См. `BUILD.md`.

## 1. Цель

Ближайшая крупная цель проекта — **довести C+ как язык и `oscc` как компилятор
до практической замены C для написания stdlib и ОС**.

v1 не означает C++: классы, наследование, шаблоны, перегрузки, references,
exceptions и RAII в цель не входят. При этом `defer` — принятое собственное
расширение C+ и в v1 входит.

Цель — практическая freestanding C-style разработка с **типами MSVC x64**
по D-0012. Это 64-битная LLP64-модель, а не LP64: `long` остаётся
32-битным, указатели и размеры объектов — 64-битными. Совместимость с
32-битными программами не требуется. Расширения C+, включая `defer`,
не должны быть обязательными для обычного C-style кода.

Целевой размер и естественное выравнивание в байтах (MSVC x64, default):

| Тип | Размер | Выравнивание |
|---|---:|---:|
| `char`, `signed char`, `unsigned char`, `bool` | 1 | 1 |
| `short`, `unsigned short`, `wchar_t` | 2 | 2 |
| `int`, `unsigned int`, `long`, `unsigned long`, `float` | 4 | 4 |
| `long long`, `unsigned long long`, `double`, `long double` | 8 | 8 |
| обычные указатели, `size_t`, `intptr_t`, `uintptr_t` | 8 | 8 |

`char` по умолчанию signed, `wchar_t` беззнаковый 16-битный, `long double`
как `double`; целевые целые — two's complement, floating-point — MSVC x64
представление. Речь о заданных свойствах типов, не об обещании совместимого
native calling convention, Windows API или C++ ABI. Layout, promotions,
преобразования и крайние случаи надо проверять сравнительными тестами с MSVC.
Это target, а не описание уже реализованного поведения.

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
- Linux/reference VM: 369 тестовых проверок прошли, 0 failed (без benchmark).
  Пользователь сообщил 369/0 на Windows/MASM и benchmark; см. `BUILD.md`.

## 3. Критические ошибки корректности

### 3.1. Ошибки lexer/preprocessor терялись в pipeline — исправлено

В baseline `append_tokens_from_text()` записывал `ERROR_TOKEN`, но
`process()` мог вернуть `true`. Это приводило, например, к молчаливому
удалению `~` из программы. Теперь `process()` возвращает `false`, если
записана хотя бы одна ошибка, включая ошибки в include и macro replacement.
Для `--check`, `-c` и `.app` добавлены отрицательные CLI tests; `--check`
должен выдавать JSON diagnostics. Это не реализация bitwise NOT.

### 3.2. Top-level `static` мог подвешивать compiler — исправлено зависание

Recovery раньше не потреблял `static` в начале итерации. Добавлена гарантия
прогресса и tests с ограничением времени, включая проверку восстановления к
следующей функции. **Само top-level `static` пока не реализовано** и вызывает
диагностику, а не успешно компилируется.

### 3.3. Неверное размещение узких параметров — исправлено

Ранее VM записывала каждый аргумент в четырёхбайтовый slot, а кодогенератор
располагал `char` и `short` вплотную: `f(char, short, int)` могла получить
неверные значения. Сначала это исправили для четырёхбайтовых slots; теперь
при переходе на VM64 и runtime, и codegen используют восьмибайтовые slots.
Это переходная реализация, а не окончательно утверждённое соглашение вызова;
старые образы нужно пересобрать.

### 3.4. Оставшиеся риски

Эти tests не доказывают отсутствие других silent miscompile или зависаний.
Например, lexer пока не диагностирует незакрытый block comment. Нужны
дальнейшие негативные tests и проверка расхождений между VM backend.
Test harness использует значения-сентинелы для ошибок компиляции; кроме того,
`run_image()` возвращает `-error_code` при ошибке VM, что может совпасть с
настоящим exit code. Требуется разделить статус и значение результата, чтобы
исключить ложный PASS. В текущем Linux-прогоне VM errors не напечатаны.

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
| Top-level `static` functions/variables | нет; ранее зависал, теперь диагностика |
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
| `char`, `short`, `int`, `long`, `float`, `bool` | есть в текущей 32-bit VM; target — MSVC x64 |
| `unsigned` / `signed` | частично; порядок specifier ограничен |
| `double`, `long double` | нет |
| 64-bit `long long`, pointers, `size_t`, `intptr_t` | нет; target обязателен |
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

- Отдельный эксперимент `oscc/target_model/aggregate_layout.h` вычисляет layout
  непустых struct/union из готовых размеров/alignment, с проверкой overflow
  и тестами по MSVC x64. Он **не подключён** к compiler/ABI и не поддерживает
  bitfields, flexible arrays или explicit alignment. Отдельный тестовый мост
  `experiments/llp64/aggregate_resolver.*` разрешает представимые в AST
  поля и вложенные типы с default packing; циклы и неизвестные определения
  по значению, а также поля enum без модели underlying type отклоняются.
  Указатель на incomplete type не требует развёртывать pointed-to layout.
  Тест `vm64_compiler_subset` дополнительно сравнивает пять разобранных AST
  с нативными struct/union через `sizeof`, `alignof` и `offsetof` под MSVC x64;
  на остальных компиляторах этот oracle явно пропускается. Экспериментальный
  AST → VM64 lowerer использует этот resolver для ограниченного `sizeof` типов
  struct/union (подробности в `VM64_EXPERIMENT.md`), но не реализует объекты
  и операции над ними. Это не проверяет и не исправляет production layout.
- Production layout сейчас складывает поля подряд без C alignment/padding.
  Probe `struct P { char c; int i; short s; };` дал `sizeof == 7`;
  при 32-битных int/short типичный C layout требует 12.
- Нет bitfields.
- Нет array fields.
- Нет flexible array members.
- Нет forward declarations и incomplete aggregate types.
- `return struct` запрещён semantic analyzer.
- Передача struct by value проходит frontend probe, но ABI/codegen требует
  runtime-проверки: аргумент-агрегат в codegen представляется адресом,
  а generic call path теперь использует 64-битные ячейки, но не реализует
  полноценный ABI передачи aggregate по значению.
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

Основная VM переводится на 64 бита (типы MSVC x64 / LLP64). Стек и
глобальные слоты уже 64-битные и поддерживают первые 64-битные операции;
компилятор пока не генерирует их. Размер гостевой памяти, адреса и позиции
кадров/кучи в runtime стали 64-битными, но компилятор ещё не генерирует
64-битную адресную арифметику. Это не готовый `long long`, а поэтапная
переработка основы:

- pointer-sized values и адресная арифметика компилятора должны стать 64-битными;
- `size_t`, `intptr_t`, `uintptr_t`, адреса и object sizes — 64 бита;
- `int` и `long` — 32-битные, `long long` — 64-битный;
- stack slots, frame layout, calling convention, syscall ABI и structure layout
  должны быть спроектированы под MSVC x64 type model;
- текущая инструкция `opcode:u8 + operand:i32` не вмещает 64-битный immediate:
  нужен новый encoding, constant pool или отдельная схема materialization;
- image/object/app offsets и size fields нужно проверить на 64-битную
  пригодность, а не оставлять случайно 32-битными;
- 32-битный режим, запуск старых 32-bit images и compatibility layer
  не требуются;
- для `double` нужны 64-битные load/store, arithmetic/compare/conversions;
- нет bitwise/shift opcodes;
- `MAX_GLOBALS = 256`, `MAX_FRAMES = 1024`, `MAX_STACK = 65536` — нужно
  решить, достаточно ли этого для целевой ОС, и как сообщать о превышении;
- текущий C++ reference VM позволяет проверять старый bytecode на Linux,
  но ещё не реализует целевую 64-битную модель.

Reference VM сейчас является временным тестовым baseline для миграции.
Оба backend должны перейти на единый целевой 64-битный контракт; поддержки
старых 32-битных приложений в продукте не требуется.

### 4.9. `defer` — собственное расширение C+

`defer` входит в v1 как небольшое, но полезное расширение языка, а не как
C++ feature.

Предлагаемая базовая семантика (точный синтаксис и ограничения ещё открыты):

- `defer` со statement привязан к ближайшему lexical scope;
- выполняется при выходе из scope: normal fallthrough, `return`, `break`,
  `continue`, если они покидают этот scope;
- несколько `defer` выполняются в обратном порядке — LIFO;
- `return expression` сначала вычисляет expression, затем выполняет defer'ы,
  затем возвращает значение;
- выражения внутри deferred statement вычисляются в момент выхода из scope;
- в loop body defer срабатывает на каждой итерации;
- `errdefer`, exceptions и unwinding после VM trap в базовую версию не входят.

Нужны parser/AST/codegen/tests и чёткие diagnostics для недопустимых мест.
Регистрация только при выполнении `defer`, условные ветви, допустимые
deferred statements и взаимодействие с будущим `goto` должны быть точно
определены до реализации.

### 4.10. Один symbol mangling / ABI

В текущем `.cpo` символы хранятся как обычные имена; отдельной продуманной
mangling-схемы нет. Для v1 нужен **один канонический C+ symbol format**,
а не два мира «C mangling» и «C++ mangling».

Требования:

- одна схема для functions/globals/internal symbols во всех object files;
- никакого параллельного C-vs-C++ режима;
- детерминированность и версионируемый prefix;
- отсутствие коллизий между translation units/static/internal symbols;
- пригодность для linker diagnostics и будущего module/namespace design;
- type/signature information — если она включается, правила должны быть
  одинаковыми для compiler, linker и debugger;
- точная grammar фиксируется до `.cpo`/`.app` vNext, а не после.

До утверждения grammar текущие plain names нельзя считать стабильным ABI.

### 4.11. Stdlib и toolchain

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

### Phase 0 — 64-битный фундамент и надёжные tests

1. Восстановить checked-in Windows build (источники восстановлены;
   пользователь сообщил об успешной сборке, clean build не проверен).
2. Зафиксировать MSVC x64 / LLP64 data model, 64-bit VM value/address model,
   instruction encoding и базовый calling convention. Таблица scalar types
   есть в коде и покрыта tests; encoding и calling convention ещё открыты.
3. Добавить reference C++ VM backend и cross-platform CMake/CTest.
   CMake и reference VM для текущего bytecode добавлены; отдельно начат
   экспериментальный 64-битный core (`VM64_EXPERIMENT.md`), без compiler,
   image или MASM integration. Полный перенос и сравнение ещё впереди.
   Проверка текущего bytecode допустима как временный тест миграции,
   но не означает поддержку 32-битных приложений в целевой ОС.
4. Постепенно привести reference и MASM backend к одному 64-bit контракту;
   не поддерживать отдельный ILP32 execution mode.
5. Прогнать существующие tests на новой модели и записать реальный baseline.
6. Исправить propagation lexer/preprocessor errors (выполнено для
   зарегистрированных ошибок, требуются дополнительные lexer tests).
7. Исправить top-level `static` hang и добавить negative/recovery tests
   (выполнено для этого пути; сама поддержка `static` остаётся задачей).
8. Завести feature matrix: positive compile/run, negative diagnostics,
   linker tests, ABI layout tests.

### Phase 1 — базовый C syntax, необходимый каждый день

1. Bitwise/shift operators и assignments.
2. Hex/octal/binary literals, suffixes, exponent floats, escapes.
3. Unary `+`, comma operator.
4. Multiple declarators, normal prototypes, `int f(void)`.
5. Global/local arrays, initializer lists, multidimensional arrays.
6. `void *`, pointer conversions, `size_t`/`intptr_t` support.
7. `goto`/labels, `volatile`, `inline`, `restrict` parsing/semantics.
8. `defer` с LIFO/scope semantics и tests на все способы выхода из scope.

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
3. Завершить MSVC x64 / LLP64 arithmetic/codegen для `long`, `long long`, pointers,
   `size_t`, `intptr_t` поверх 64-битной VM из Phase 0.
4. MSVC x64 `double` / `long double`, conversions и math support.
5. `_Alignof`, `_Static_assert`, `_Noreturn`, при необходимости `_Generic`.
6. `const`/`volatile` correctness.

### Phase 5 — stdlib и OS readiness

1. Собрать stdlib как отдельную библиотеку, а не только header-only набор.
2. Довести freestanding headers и C-compatible names.
3. Спроектировать и реализовать объявляемые в C+ compiler intrinsics и
   типизированные host calls вместо неявного `__syscall` (направление D-0013;
   точные синтаксис, набор операций и host ABI ещё открыты).
4. Утвердить единый C+ symbol mangling до фиксации object/app format vNext.
5. Добавить archive/library linking для больших проектов.
6. Написать на C+ нетривиальную stdlib/OS userland часть и использовать её
   как integration test.
7. Обновить LSP diagnostics под новый syntax.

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
Phase 1**: определить 64-bit VM / MSVC x64 type contract, перенести reference
и MASM VM на него, затем добавить bitwise/shift operators во всех слоях с tests.
Это проверит весь pipeline, а не только parser.