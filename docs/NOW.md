# NOW — подтверждённое состояние проекта

Status: ACTIVE
Last verified: 2026-12-02
Baseline: `26b93de`; актуальную ревизию и изменения см. в `git log`.
Verification: Linux CMake/reference VM, Windows MSVC/MASM и CMake/CTest
в GitHub Actions. См. `BUILD.md` и `VM64_EXPERIMENT.md`.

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
- Форматы: `.app` / `OSAP` v2, runtime image `OSVM` v2, object `CPOB` v4.
  В v4 адреса функций в `.cpo` помечаются для переназначения linker; старые
  v3 `.cpo` нужно пересобрать. Это исправление текущего 32-битного пути,
  а не новый 64-битный production format.
- В `opcode.h` и MASM VM присутствуют 61 opcode (`0..60`), включая
  `LOAD_LOCAL_32`, `STORE_LOCAL_32`, `INC_LOCAL`. Эти три opcode уже
  используются codegen, а не являются только планом.
- Windows VM использует x64 MASM `src/runtime/src/execute.asm`. Для CMake
  tests добавлен C++ reference interpreter `src/runtime/src/execute_reference.cpp`.
  Оба пока работают с текущей 32-битной value/address model; целевая система
  — только 64-bit, типы как MSVC x64 (D-0012).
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
  а для `src/system/kernel/src/debug/` добавлено исключение. Пользователь
  сообщил о сборке solution на Windows; clean build также проверен в CI.
- `oscc --check` создаёт `Preprocessor` с жёстко заданным путём `sysroot`;
  отдельный разбор `--sysroot` для этого режима в `main.cpp` отсутствует.
- Исправлен возврат ошибок lexer/preprocessor через `process()` и зависание
  recovery на top-level `static`. Это проверено CLI-тестами; поддержка
  top-level `static` ещё не реализована. Незакрытые block comments теперь
  диагностируются; директивы внутри комментариев игнорируются. Незакрытые и
  пересекающие физическую строку string literals отклоняются; backslash-newline
  splicing пока не реализован. Embedded NUL в исходнике отклоняется вместо
  молчаливого обрезания текста. Другие ошибки lexer/recovery остаются возможны.
- Пути препроцессора сохраняют регистр для открытия файлов; `#pragma once`
  и отслеживание циклов учитывают идентичность файла без смешения разных имён
  на регистрозависимой файловой системе. Проверены mixed-case пути и hard links;
  поиск алиасов имеет линейный fallback по отслеживаемым файлам.
- Исправлены размещение узких параметров (`char`, `short`), нормализация
  узких присваиваний/обновлений, области видимости `for` и присваивание
  локальным переменным, скрывающим глобальные, в текущем компиляторе.
- В общем loader текущей VM проверяются переполнение и усечение string section,
  границы гостевой памяти и отсутствие памяти для строк; `execute.asm` не менялся.
  Kernel loader использует общую проверку OSAP v2: секции не должны выходить за
  файл, пересекать заголовки или друг друга; writer проверяет размер до
  сужения в 32 бита. Это не полноценный verifier текущего bytecode и не
  законченный новый формат `.app`.
- Экспериментальный Windows x64 MASM VM64 умеет выполнять ограниченную
  однофункциональную программу с локальным кадром, гостевой памятью,
  арифметикой, сравнениями и переходами. Неподдерживаемые инструкции явно
  отклоняются. Тесты сравнивают этот subset с reference; вызовов функций,
  float и многих инструкций ещё нет. Старый production MASM не заменён.
- GitHub Actions проверяет Visual Studio solution, текущую MASM VM и
  экспериментальный VM64 MASM subset, а также MSVC/CTest. Это не подтверждает
  равенство backend за пределами покрытого набора или запуск ОС end-to-end.
- Подробный разбор C feature gaps — в `COMPILER_V1.md`.

### Linux compiler + reference VM, 2026-12-02

CMake/CTest: 10 групп passed в Debug, Release и ASan/UBSan, включая
существующий compile → VM → result harness, frontend, старую reference VM,
отдельный VM64 core, тестовый формат TV64 и тестовый AST → VM64 мост.
Проверки включают sparse mapping выше 4 ГиБ; при невозможности
резервирования соответствующие проверки пропускаются.
Команды и ограничения — в `BUILD.md`. Старая reference VM предназначена
только для миграционных tests на текущем bytecode. Экспериментальный мост
работает только с ограниченным подмножеством; явные `--experimental-vm64-*`
команды `oscc` компилируют в TV64 и выполняют его на reference VM либо на
раннем Windows MASM subset. Обычные production compiler/image/MASM ещё не переведены. Это не поддержка полных
64-битных C+ программ. См. `VM64_EXPERIMENT.md`.

## 5. Что считать неизвестным

- Подробный лог всех Windows-проверок и факт успешного sparse mapping на
  Windows: CI допускает явный пропуск при невозможности резервирования.
- Совпадает ли поведение backend за пределами прошедших проверок.
- Работает ли загрузка ОС end-to-end на актуальном наборе бинарников.
- Какой процент старой OS переживёт переход на новую архитектуру.

Эти пункты нельзя закрывать предположениями — нужна отдельная проверка.