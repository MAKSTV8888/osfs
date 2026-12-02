# 2. Compiler Info — компилятор C+ и виртуальная машина

> Файл «как устроено» по компилятору (`oscc`), языку C+, форматам и VM.
> Стабильная информация. Часто меняющееся (версии, тесты, планы) — в `4_COMPILER_STATUS.md`.

---

## 2.1 Обзор

**C+** — собственный системный язык, вдохновлённый C/C++.
**oscc.exe** — его компилятор. Работает на хосте (Windows) и **остаётся снаружи ОС**:
ОС будет вызывать его через WAL как внешний сервис (см. раздел 2.10).

Реализация компилятора — **C++20 / MSVC**, проект `src/tools/oscc` в решении Visual Studio.
Компилятор использует общие заголовки `src/shared` (opcode) и `src/runtime` (VM, image-формат).

Пути к исходникам: `src/tools/oscc/include/oscc/...` (заголовки),
`src/tools/oscc/src/...` (реализация), `src/shared/include/shared/opcode.h`,
`src/runtime` (VM), `src/sysroot` (стандартная библиотека).

---

## 2.2 Язык C+ — что поддерживается (сейчас)

### Типы
`int`, `char`, `void`, `bool`, `float`, `short`, `long`, `unsigned`, `signed`,
указатели, function pointers, массивы, `struct`, `union`, `enum`, `enum class`,
`typedef`, `nullptr`, `const` (включая pointee-const).

### Конструкции
- глобальные и локальные переменные, `static local`, `extern`;
- функции, рекурсия;
- function pointers (включая typedef-алиасы и косвенные вызовы);
- арифметика, сравнения, логика, `sizeof`;
- member access `.` и `->`, индексирование `[]`, pointer arithmetic;
- assignment, compound assignment, prefix/postfix `++`/`--`;
- ternary `?:`, C-style cast;
- `if/else`, `while`, `do-while`, `for`, `break`, `continue`, `return`;
- `switch/case/default`;
- `__syscall`;
- `#include`, `#pragma once`, `#define` (object-like);
- `EnumName::VALUE` (scoped access);
- `struct`/`enum`/`union` как ключевые слова в объявлениях переменных.

### Чего нет (пока)
`double`, `long long`, возврат struct по значению, variadic-функции,
многомерные массивы, IR, оптимизатор, перегрузки функций, классы/наследование/
виртуальные методы, шаблоны, `constexpr`, `auto`, `defer`.

---

## 2.3 Архитектура компилятора

### Pipeline (три сценария)

1. **Прямая сборка**: `.cp/.hp` → Preprocessor → Lexer → Parser → Semantic →
   BytecodeGen → ImageWriter → AppWriter → `.app`.
2. **Раздельная компиляция**: `.cp/.hp` → ... → BytecodeGen → ObjectWriter → `.cpo`.
3. **Линковка**: `.cpo × n` → Linker (резолв символов, патчинг CALL/LOAD_GLOBAL/
   STORE_GLOBAL) → runtime image → AppWriter → `.app`.

### Frontend (`src/tools/oscc/src/frontend`)
- **Preprocessor** — `#include`, `#pragma once`, object-like `#define`;
  умеет собирать несколько ошибок; sysroot для системных заголовков.
- **Lexer** — токены с source mapping: file / line / column.
- **Parser** — разбит на 4 файла: `parser.cpp`, `parser_declaration.cpp`,
  `parser_statement.cpp`, `parser_expression.cpp`. Умеет восстанавливаться
  после ошибок (top-level, лишние `}`), собирает несколько ошибок.
- **Единая модель ошибок**: `CompileError { message, file, line, column }` —
  используется всеми стадиями frontend.

### Semantic (`src/tools/oscc/src/semantic`)
Многофайловый анализатор: валидирует типы и символы, собирает несколько ошибок,
поддерживает `extern` и раздельную компиляцию.

### Codegen (`src/tools/oscc/src/codegen`)
Прямая генерация байткода из AST (без IR). Внутри:
- `bytecode_generator` + `codegen_expressions/statements/helpers/symbols`;
- вычисление layout'ов struct/union, frame size в байтах;
- string table;
- скрытая функция `@init` модуля для глобальных инициализаторов;
- writers: `ImageWriter` (runtime image), `ObjectWriter` (`.cpo`), `AppWriter` (`.app`).

### Linker (`src/tools/oscc/src/linker`)
- Читает `.cpo`-файлы, собирает EXPORT-символы, резолвит IMPORT;
- требует определённый `main`;
- патчит операнды `CALL`, `LOAD_GLOBAL`, `STORE_GLOBAL`;
- собирает синтетический entry `invoke_main`: вызывает скрытые `@init` всех
  модулей (результат — `POP`), затем `main`, затем `RET`.

---

## 2.4 Форматы файлов

| Расширение | Название | Назначение |
|---|---|---|
| `.cp` | C Plus | исходник языка |
| `.hp` | Header Plus | заголовочный файл языка |
| `.cpo` | C Plus Object | объектный файл (раздельная компиляция) |
| `.app` | Application | исполняемый файл ОС |
| `.osd` | Open System Disk | образ диска (см. `3_OS_INFO.md`) |
| `.odl` / `.osl` | Open Dynamic/Static Library | целевые библиотеки ОС (план) |

### `.cpo` (object, `src/tools/oscc/include/oscc/codegen/object_format.h`)
- магия `"CPOB"` (0x424F5043), версия **3**;
- header + symbol table + function table + instruction blob + string blob + names blob;
- символы: binding `LOCAL / EXPORT / IMPORT`, kind `FUNCTION / GLOBAL`;
- в header — `init_function_payload_index` (скрытый `@init` модуля).

### Runtime image (`src/runtime/include/runtime/image.h`)
- магия `"OSVM"` (0x4D56534F), версия **2**;
- ImageHeader → FunctionHeader[] → инструкции → string blob `[len][chars]...`;
- инструкция — packed 5 байт: `opcode: u8` + `operand: i32`;
- при загрузке строки копируются в линейную память процесса, `heap_start`
  выравнивается после них.

### `.app` (`src/shared/include/shared/app_format.h`)
- магия `"OSAP"` (0x5041534F), версия **2**;
- Header + до 16 секций (`Code`, `Data`, `Debug`, `FunctionTable`);
- фактически AppWriter кладёт 1 секцию `Code`, внутри — runtime image;
- `FunctionEntry`: имя, code_offset, instruction_count, parameter_count, local_count.

---

## 2.5 Виртуальная машина (`runtime.dll`)

### Модель
- **Стековая VM**; слоты стека — `int32_t`.
- `float` хранится как IEEE-754 битовый паттерн в int32-слоте.
- Линейная память: `BP` (база кадра) / `SP`; heap растёт вверх от `heap_start`,
  call stack — вниз от `memory_size`. Локальные переменные — `BP + offset`.
- Лимиты: `MAX_STACK = 65536`, `MAX_FRAMES = 1024`, `MAX_GLOBALS = 256`.

### Интерпретатор
- Горячий цикл — **x64 ассемблер** (`src/runtime/src/execute.asm`, MASM),
  jump-table dispatch.
- `ExecContext` — layout зафиксирован `static_assert` в `vm.cpp` и обязан
  совпадать с asm-константами.
- SYSCALL делегируется C++-мосту `syscall_bridge`.
- Ошибки: `ErrorCode` — InvalidBytecode, StackOverflow, StackUnderflow,
  InvalidLocalIndex, InvalidJump, InvalidFunction, DivisionByZero,
  InvalidOpcode, SyscallFailed.

### Набор опкодов (58 шт., `src/shared/include/shared/opcode.h`)

| Группа | Опкоды |
|---|---|
| Стек | `PUSH_CONST, POP, DUP, SWAP` |
| Глобалы | `LOAD_GLOBAL, STORE_GLOBAL` |
| Арифметика | `ADD, SUB, MUL, DIV, MOD, NEG` |
| Signed-сравнения | `CMP_EQ..CMP_GE` |
| Unsigned | `UDIV, UMOD, UCMP_LT..UCMP_GE` |
| Логика | `NOT` |
| Переходы | `JMP, JMP_IF_FALSE, JMP_IF_TRUE` |
| Вызовы | `CALL, CALL_INDIRECT, RET` |
| Система | `SYSCALL, HALT` |
| Память | `LOAD_8, LOAD_32, STORE_8, STORE_32, STORE_16, LOAD_I8/U8/I16/U16, ALLOCA, LOAD_LOCAL_ADDR` |
| Строки | `LOAD_STRING` |
| Float | `FADD, FSUB, FMUL, FDIV, FCMP_*, I2F, F2I, FNEG` |

> ВАЖНО: `LOAD_LOCAL_ADDR` есть, а запланированных hot-opcodes
> `LOAD_LOCAL_32` / `STORE_LOCAL_32` / `INC_LOCAL` пока **нет** — это цели
> производительности (см. `4_COMPILER_STATUS.md`).

---

## 2.6 CLI `oscc.exe`

```
oscc <input.cp> [-o output.app] [-v] [--sysroot path]     # прямая сборка
oscc -c <input.cp> [-o output.cpo] [-v] [--sysroot path]  # объектный файл
oscc --link <a.cpo> <b.cpo> ... [-o output.app]           # линковка
oscc --check <input.cp>                                   # диагностика (JSON)
oscc --test                                               # прогон всех тестов
```

- `-v` — печать AST, статусов стадий и байткода.
- `--sysroot` — путь к системным заголовкам (по умолчанию `sysroot`).
- `--check` возвращает machine-readable JSON-массив `CompileError`
  (используется LSP-сервером).

---

## 2.7 Диагностика

- Единая структура `CompileError { message, file, line, column }`.
- Multi-error: preprocessor, parser (с recovery), semantic analyzer.
- `oscc --check` — JSON для LSP:
  `[{"file": "...", "line": N, "column": N, "message": "..."}]`.

---

## 2.8 LSP и VS Code

- **oslsp.exe** — LSP-сервер языка C+: JSON-RPC через stdin/stdout (binary),
  `nlohmann/json`, отдельный transport-слой (`lsp_transport`).
- Диагностика: пишет временный файл, вызывает `oscc --check`, парсит JSON,
  публикует `textDocument/publishDiagnostics`.
- Капабилити сейчас минимальные: `textDocumentSync = 1` (full sync) +
  диагностика. **Нет** hover, autocomplete, go-to-definition, semantic tokens.
- VS Code расширение `cplus-lang`: язык `cplus`, расширения `.cp`/`.hp`,
  TextMate-грамматика `source.cplus`, запускает `server/oslsp.exe`.
  Сборка/установка: `install.bat` (копирует `oslsp.exe`/`oscc.exe` в `server\`,
  `tsc`, `vsce package`, установка `.vsix`).
- Лог LSP: `%TEMP%\oslsp.log`.

---

## 2.9 Тесты компилятора

- Запуск: `oscc --test` (все тесты) или отдельные test units.
- Набор: basic, comparisons, loops, functions, globals, strings, arrays,
  pointers, types, structs, enums, control, preprocessor, parser, extern,
  linker, function pointers, long + speed benchmarks (`speed_tests.cpp`,
  Sieve of Eratosthenes, медиана по 15 прогонам).
- Интеграционные тесты ОС — отдельный проект `usertest.exe` (см. `3_OS_INFO.md`).
- Актуальные цифры и статус — в `4_COMPILER_STATUS.md`.

---

## 2.10 Целевое взаимодействие с ОС

Компилятор **не переносится внутрь ОС** (сознательное решение):
- ОС при запросе компиляции через **WAL** (`wal.odl`) обращается к внешнему
  `oscc.exe`;
- `oscc` компилирует и отдаёт готовый файл (`.app`);
- то есть ОС использует компилятор как внешний сервис через мост
  `hardwire.dll` — простая и надёжная схема.

Детали WAL/hardwire — в `3_OS_INFO.md`, этапы — в `5_OS_STATUS.md`.
