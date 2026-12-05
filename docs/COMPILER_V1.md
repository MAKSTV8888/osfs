# COMPILER V1 — разрыв до практической замены C

> Это подробный аудит, а не утверждённая последовательность работ. Новая
> дорожная карта и текущий подход к задачам — в [ROADMAP.md](ROADMAP.md).
> Прежние Phase 0–5 ниже сохранены как материал, но их порядок и требования
> к промежуточной работоспособности не являются текущим планом. Многие разделы
> описывают исходный baseline и устарели; актуальный статус — в NOW и ROADMAP.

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
exceptions и RAII в цель не входят. Идея собственного расширения `defer`
отложена; обязательность для v1 и семантика пока не определены.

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
| `&`, `|`, `^`, `~` | есть, целые 32/64-bit | — |
| `<<`, `>>` | есть, включая знаковый и беззнаковый right shift | — |
| `&=`, `|=`, `^=`, `<<=`, `>>=` | есть, lvalue вычисляется один раз | — |
| unary `+` | есть | — |
| comma operator | нет | P1 |
| compound literals `(T){...}` | нет | P1 |
| `_Generic` | нет | P2 / optional |
| `_Alignof` | нет | P1 |

Bitwise/shift операции поддержаны в lexer, parser, semantic, codegen и обоих
production VM. Сдвиг с отрицательным count или count >= разрядности приводит к
ошибке VM. Левый сдвиг вычисляется по битам с усечением результата, знаковый
right shift арифметический. Экспериментальный VM64 новые операции отклоняет.

### 4.2. Литералы

| Возможность | Состояние |
|---|---|
| Decimal integer | есть |
| Hex `0x...`, octal, binary `0b...` | есть |
| Integer suffixes `u`, `l`, `ll` | есть, выбор типа LLP64 |
| Float exponent `1e-3` и hex float `0x1.5p5` | есть |
| Float suffixes `f`, `l` | есть; `long double` использует double |
| Byte escapes (`\x..`, octal, `\a`, `\b`, `\f`, `\v`, `\?`) | есть; неизвестные и не помещающиеся в байт диагностируются |
| Concatenation соседних string literals | есть |
| Wide/unicode literals | нет / optional |

`010` теперь означает octal 8; `08` и некорректные/переполненные literals
диагностируются. Hex escapes ограничены одним байтом, wide/unicode literals
и backslash-newline splicing ещё не реализованы.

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
| `volatile` | поддерживается в представленных типах; аппаратный MMIO и синхронизация не гарантируются |
| `_Static_assert`, `_Noreturn` | нет |

### 4.4. Типы и conversions

| Возможность | Состояние |
|---|---|
| `char`, `short`, `int`, `long`, `float`, `bool` | есть в текущей 32-bit VM; target — MSVC x64 |
| `unsigned` / `signed` | частично; порядок specifier ограничен |
| `double`, `long double` | начальная поддержка 64-битных scalar operations, conversions, памяти и вызовов; ещё проверяется |
| 64-bit `long long`, pointers, `size_t`, `intptr_t` | основной скалярный путь реализуется в v0.9.3; см. ограничения и тесты в журнале |
| `_Bool` spelling | нет, есть только `bool` extension |
| `void *` implicit conversions | между `void *` и указателями на объекты с сохранением квалификаторов; не между указателями на функции |
| Pointer ↔ integer casts | не подтверждены как C-compatible |
| Integer promotions | поддерживаемые целочисленные типы и bit-fields; не полная C-совместимость |
| Usual arithmetic conversions | реализованы для поддерживаемых scalar типов LLP64; не полная C-совместимость |
| Signed/unsigned в type identity | сравнивается в идентичности типа; полная совместимость указателей и promotions ещё не закончены |
| `const` в type identity | `is_same_type()` игнорирует const-поля |

Для stdlib и OS особенно важны `void *`, `size_t`, `intptr_t`, `uintptr_t`,
корректные pointer casts, integer promotion и предсказуемые conversions.

### 4.5. Struct / union / ABI

Базовые поля, member access и union существуют, но C ABI не завершён.

- Production использует проверяемый default MSVC x64 layout для непустых
  struct/union с моделируемыми скалярными и вложенными полями: alignment,
  offsets и завершающий padding. Неполные поля по значению, рекурсия и
  переполнение диагностируются. Указатель на incomplete type не разворачивает
  тип. Тесты проверяют размеры и реальные адреса полей и массивов; native
  MSVC x64 oracle включён в Windows. Это не полная реализация aggregate ABI.
- Экспериментальный VM64 имеет свой отдельный тестовый AST resolver и не
  реализует aggregate objects; изменения его backend не входят в эту работу.
- Битовые поля поддерживают MSVC-style storage units, знаковое расширение,
  запись, обновления и списки инициализации. Ширина допускает ограниченное
  подмножество integer constant expressions; `&` и `sizeof` поля запрещены.
- Фиксированные многомерные поля-массивы поддерживают положительные literal
  bounds, layout, indexing/decay, `sizeof(member)`, копирование и внутренний
  VM ABI, включая квалифицированные элементы-указатели. VLA и произвольные
  constant expressions в array bounds не реализованы.
- Нет flexible array members.
- Вложение incomplete aggregate по значению запрещено; указатель на
  incomplete type не требует его размещения.
- Production поддерживает копирование и передачу/возврат представимых агрегатов
  по значению через собственный VM ABI и caller/callee copies. Это не нативный
  MSVC x64 calling convention и не полный C ABI.

Это **P0** для C stdlib: структуры, буферы, `div_t`, `FILE`-подобные объекты,
парсинг форматов и OS ABI без этого нормально не написать.

### 4.6. Функции и variadic ABI

- Function pointers и indirect calls есть.
- Variadic functions `...` и внутренний VM ABI реализованы; публичный
  `va_list` и `stdarg` отложены на библиотечный этап.
- `__syscall` сейчас специальная форма с literal syscall id, а не общий C ABI.
- Нужны правила передачи аргументов, return values, aggregate returns,
  stack cleanup, caller/callee-saved state и преобразования типов.

Без variadic functions нельзя нормально реализовать `printf`-семейство
и многие C APIs.

### 4.7. Preprocessor

В v0.9.6 реализованы условные директивы и include guards, function-like и
variadic macros, `#`, `##`, `__VA_OPT__`, `__FILE__`, `__LINE__`,
`__has_include`, `#elifdef`/`#elifndef` и переносы через backslash-newline.
Условия вычисляются по 64-битной модели; для рекурсивных includes и развёртки
заданы лимиты. Подробнее о проверках и ограничениях — в [VERSIONS.md](VERSIONS.md).

Не заявлена полная совместимость со стандартным препроцессором C/C++. По
решению владельца `#line` и `_Pragma` не входят в язык. Trigraphs/digraphs и
часть универсальных символов уже поддержаны; standard predefined macros
(`__STDC__`, `__cplusplus`, дата/время) не реализованы. Версии языка и
компилятора нужно согласовать до введения version macros.

### 4.8. VM и executable limits

Основная VM содержит 64-битные scalar операции, а в v0.9.2 основной формат
стал `opcode:u8 + operand:i64` с версионированными image/object/app. В v0.9.3
компилятор начал генерировать 64-битные операции для `long long`, `double` и
указателей. Подробнее о покрытии и проверках — [VERSIONS.md](VERSIONS.md).

Адреса глобальных/static агрегатов и массивов поддержаны в пределах 256
глобальных слотов; списки инициализации и нативный MSVC aggregate ABI ещё не реализованы.
Пока не завершены: широкие размеры файлов/кадров сквозь все реализации, полные правила C-like
promotions/conversions и полная поддержка aggregate ABI. Структурная валидация файлов не
является bytecode verifier. Старый syscall bridge остаётся 32-битным; новые
host calls отложены. Битовые операторы и расширенные форматы литералов —
следующий этап. Пределы VM: `MAX_GLOBALS = 256`, `MAX_FRAMES = 1024`,
`MAX_STACK = 65536`, с возможностью задать меньшие лимиты.

### 4.9. `defer` — собственное расширение C+

`defer` — идея расширения C+, которую владелец пока отложил. В v0.9.8
она не реализуется; её этап и семантика ещё не утверждены.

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
8. Отложенная идея `defer`: перед реализацией отдельно согласовать семантику и этап.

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
### Механизм v0.9.7

В рабочем дереве реализуются variadic вызовы с default promotions и скрытым
указателем на область восьмибайтовых слотов вызывающего кадра. Агрегаты размером
1, 2, 4 или 8 байт хранятся непосредственно, остальные — через адрес отдельной
копии; время жизни области ограничено активным вызовом. Поддерживаются прямые,
непрямые и межмодульные вызовы; это внутренний ABI VM, не native MSVC ABI.
Для начала списка используется объявляемый `__builtin_va_start` (D-0013).
Публичный `stdarg` и его макросы отложены на библиотечный этап.

Рабочие изменения также включают MSVC-style битовые поля и `#pragma pack`,
учёт вложенных квалификаторов `const`/`volatile` и CPOB v12. Выражения ширины
битового поля ограничены реализованным подмножеством integer constant
expressions (без unsigned literals и с вычислением в signed 64-битной модели,
не полностью по правилам C); VLA и flexible arrays по-прежнему исключены. Поддержка `volatile` сохраняет квалификацию и выполняет обращения в текущем
неоптимизирующем codegen; аппаратная семантика MMIO и межпоточная синхронизация
этим не гарантируются.
