# NOW — подтверждённое состояние проекта

Status: ACTIVE
Last verified: 2026-12-02
Commit: `67a34a0` (документационный baseline начат с `26b93de`)
Verification: static inspection + ограниченный Linux smoke build.
Полная Windows-сборка и тесты в этой сессии не запускались.

## 1. Что это за снимок

OSFS — репозиторий собственной C+-toolchain/VM и экспериментальной hosted OS
внутри Windows. Решение Visual Studio содержит 15 проектов, код в основном
C++20 / MSVC v143, x64.

Снимок содержит код разной степени актуальности. Наличие компонента в `src/`
означает только наличие реализации, но не подтверждает исправность всей
системы или соответствие новому видению.

## 2. Компилятор и язык

Подтверждено по исходникам:

- `oscc` реализует pipeline Preprocessor → Lexer → Parser → Semantic →
  BytecodeGen → Image/App/Object writers.
- Есть прямая сборка `.app`, раздельная сборка `.cpo` и линковка нескольких
  `.cpo` через `--link`.
- Форматы: `.app` / `OSAP` v2, runtime image `OSVM` v2, object `CPOB` v3.
- В `opcode.h` и MASM VM присутствуют 61 opcode (`0..60`), включая
  `LOAD_LOCAL_32`, `STORE_LOCAL_32`, `INC_LOCAL`. Эти три opcode уже
  используются codegen, а не являются только планом.
- VM исполняет bytecode через x64 MASM `src/runtime/src/execute.asm`.
  C++-части VM находятся в `src/runtime/src/vm.cpp`. Текущая value model
  32-битная; целевая система — только 64-bit, LP64 предлагается в D-0009.
- `oslsp` реализует JSON-RPC/LSP transport, full document sync и диагностику
  через `oscc --check`. Hover/completion/definition/semantic tokens в
  `initialize` не объявлены.
- `src/sysroot/std` содержит 18 `.hp`-файлов: от базовых типов и строк до
  `math`, `algorithm`, `arena`, `vector`, `builder`.
- В sysroot описаны два режима: header-only через `all.hp` и отдельная
  компиляция через `api.hp`. При этом `src/stdlib.cp` и
  `tools/make_api.py`, упомянутые в комментариях sysroot, в репозитории
  отсутствуют. Поэтому второй режим нельзя считать готовым.

## 3. Hosted OS в текущем коде

Подтверждено по исходникам:

- Host/loader: `boot.exe`, отладочный host `osdbg.exe`.
- Основные DLL: `kernel.dll`, `user.dll`, `cmd.dll`, `runtime.dll`, `fs.dll`,
  `console.dll`, `display.dll`, `render.dll`, `osgdi.dll`.
- Версия ядра в заголовках: `0.2.0`, build name `dev`.
- Ядро содержит boot sequence, процессы на Win32 threads, плоскую память,
  таблицу handles, syscall dispatch, logging/trace API и запуск `.app`.
- FS `OSFS` v2: блоки 4096 байт, inode-based layout, до 12 direct blocks.
  Прямой лимит данных файла без indirect blocks — 48 КиБ.
- `boot.exe` содержит заглушку вместо ожидания пользовательской сессии;
  интерактивный сценарий исторически шёл через `osdbg.exe`.
- Графические компоненты существуют отдельно; их связь с ядром не
  подтверждалась.

Это описание существующего снимка, а не одобрение старой архитектуры.
Значительная часть OS может быть переписана на C+.

## 4. Состояние сборки и тестов

### Подтверждённые проблемы снимка

- В исходном снимке `kernel.vcxproj` ссылался на отсутствующие `log.cpp` и
  `trace.cpp`. Причина найдена: шаблонный `.gitignore` игнорировал любой
  каталог `debug/`, включая source directory. В `67a34a0` файлы восстановлены,
  а для `src/system/kernel/src/debug/` добавлено исключение. Полная сборка
  solution после восстановления пока не запускалась.
- `oscc --check` создаёт `Preprocessor` с жёстко заданным путём `sysroot`;
  отдельный разбор `--sysroot` для этого режима в `main.cpp` отсутствует.
- Lexer/preprocessor errors не всегда проваливают компиляцию: `process()`
  может вернуть `true`, а `main.cpp` не проверяет `has_errors()`. Из-за этого
  `~` может быть молча потерян, а неизвестные директивы — проигнорированы.
- Probe top-level `static int f() {...}` не завершился за 5 секунд и был убит;
  требуется исправление parser/recovery.
- Актуального подтверждённого результата `oscc --test` нет. В test sources
  есть 367 вызовов `check(...)`, но это количество проверок, а не результат
  прогона. Старое `367 passed` без даты и коммита фактом не считается.
- Подробный разбор C feature gaps — в `COMPILER_V1.md`.

### Linux smoke build, 2026-12-02

Временным `g++ 12.2` были собраны исходники `oscc` без каталога `tests`
и с временной заглушкой `run_all_tests()`. Затем был скомпилирован небольшой
C+-пример с циклом и `int`-локалами:

- прямая сборка `.app` прошла;
- `-c` и semantic/codegen прошли;
- в verbose bytecode видны `LOAD_LOCAL_32` и другие новые local opcodes.

Это **не** поддерживаемая build-система и не запуск тестового набора.
Полный `oscc --test` на Linux сейчас упирается в отсутствие реализации
`execute_internal`: она находится в Windows x64 MASM `execute.asm`.

## 5. Что считать неизвестным

- Проходит ли сейчас полная сборка `osfs.sln` после восстановления
  отсутствующих файлов.
- Проходят ли все compiler/linker/VM tests.
- Работает ли загрузка ОС end-to-end на актуальном наборе бинарников.
- Какой процент старой OS переживёт переход на новую архитектуру.

Эти пункты нельзя закрывать предположениями — нужна отдельная проверка.