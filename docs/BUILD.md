# BUILD — сборка и проверка

Status: ACTIVE
Last updated: 2026-12-02

## Уровни проверки

- `static` — состояние подтверждено чтением исходников.
- `build` — целевой компонент реально собран.
- `tests` — реально запущены тесты; нужны команда и результат.

Нельзя писать «всё работает», если выполнен только `static`.

## Автоматическая проверка

`.github/workflows/compiler-tests.yml` запускает CMake/CTest на Linux, а на
Windows — полную Debug x64 Visual Studio solution с MASM, `oscc --test
--no-bench`, frontend CLI regressions и отдельную CMake/CTest сборку MSVC с
reference VM, экспериментальным VM64 core и тестовым мостом компилятора. Workflow также можно запустить
вручную через Actions. Это не performance benchmark и не полное сравнение
MASM с reference VM на одинаковых image. Результат нового workflow нужно
смотреть в Actions: наличие файла само по себе не доказывает успех.

На commit `8394c7b` GitHub Actions сообщил success для Linux reference и
Windows: чистая сборка solution/MSVC/MASM, `oscc --test --no-bench`, CLI
regressions и CMake/CTest на MSVC, включая TV64, VM64 core и тестовый мост
компилятора. Подробный лог задания в этой среде не загрузился; отдельные
цифры Windows и факт выделения sparse mapping выше 4 ГиБ не утверждаем
(этот тест допускает SKIP). MASM выполняет только старый OSVM v2, а не VM64.
Более свежие commits должны проходить собственные workflow runs.

## Windows / Visual Studio

Основной checked-in build path:

- Visual Studio 2022 или Build Tools с MSVC v143;
- компонент Desktop development with C++;
- Windows SDK;
- MASM для проекта `runtime`;
- конфигурация x64.

Открыть `osfs.sln`. Output directory проектов настроен как:

```text
bin\<Configuration>\
```

Промежуточные файлы:

```text
bin\intermediate\<Project>\<Configuration>\
```

`oscc.vcxproj` имеет post-build step, копирующий `src/sysroot` в output
catalogue как `sysroot`.

### Восстановленный blocker baseline

В исходном снимке `kernel.vcxproj` ссылался на отсутствующие:

```text
src/system/kernel/src/debug/log.cpp
src/system/kernel/src/debug/trace.cpp
```

Причиной был шаблонный `.gitignore`: он игнорировал каталоги `debug/`.
В коммите `67a34a0` оба файла восстановлены, а source directory добавлена
в исключения `.gitignore`. Пользователь сообщил о сборке solution на
Windows; чистая сборка solution также прошла в GitHub Actions.

## CMake: compiler и reference VM tests

Нужны CMake 3.20+, C++20 compiler и Python 3 (для CTest). Из корня:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

На Windows с Visual Studio generator вместо первого вызова использовать
`cmake -S . -B build -A x64`, а к двум следующим добавить `--config Debug`
для сборки и `-C Debug` для CTest соответственно. Этот путь проверяется
в GitHub Actions на Windows/MSVC.

CMake собирает `oscc` с переносимым C++ reference interpreter для текущего
OSVM v2. Это временный инструмент миграции и тестирования, а не обещание
поддерживать 32-битные приложения в будущей ОС. В Visual Studio solution
по-прежнему используется MASM; `execute.asm` не менялся.

Проверено 2026-12-02 на Linux, GCC 12.2, Debug и Release: девять CTest-групп;
`oscc --test --no-bench` — **405 passed, 0 failed**, 22 CLI regressions (case-sensitive and hard-link cases may skip where unavailable),
18 проверок старой reference VM, контракт препроцессора, проверки LLP64/memory
helpers, VM64 core (**135 проверок**, включая 8192 арифметических и 6656 побитовых
property checks, а также 16384 conversion round trips), 50 проверок TV64 при доступном sparse mapping,
включая 5000 мутаций, и 130 проверок тестового AST → VM64 моста. Девять групп также
прошли ASan/UBSan. На Linux реально выделен sparse mapping и проверен доступ
выше 4 ГиБ; тест явно печатает SKIP, если mapping недоступен. Подробности и
ограничения моста — `VM64_EXPERIMENT.md`.

CTest пропускает speed benchmark; `oscc --test` без `--no-bench` сохраняет
его. Harness создаёт отдельный каталог в системном temporary directory для
каждого процесса и удаляет его при обычном завершении. Существующая папка
`__test_tmp` больше не затрагивается; параллельные запуски проверяются CTest.
При аварийном завершении временный каталог может остаться.

## Windows / MASM: результат пользователя

Пользователь сообщил, что собрал solution в Visual Studio и запустил
`oscc --test` из `bin\Debug` на ветке `arena/92beed93-osfs`, commit
`8e6a9df`: **369 passed, 0 failed**. Данные из присланного вывода; полный
лог сборки, CPU, Windows version и фактические compiler flags не присланы.
Этот прогон с историческим OSVM v2 не означает готовности 64-битной модели.

Speed test: sieve, 100 раундов, медиана 15 запусков. Пользовательский
результат: native C++ **4.65 ms**, текущая VM **133.71 ms**, отношение
**28.7x**. Исходники содержат жёстко записанные исторические результаты;
они не измеряются повторно при запуске и без сведений об условиях не
являются строгим сравнением. В этом старом прогоне benchmark проверял только
первый запуск и не учитывал ошибки в summary. Теперь проверяется каждый запуск,
ошибка влияет на summary и exit status, а история выделена отдельно.

## Compiler CLI

Фактические режимы `oscc` по `main.cpp`:

```bat
oscc <input.cp> [-o output.app] [-v] [--sysroot path]
oscc -c <input.cp> [-o output.cpo] [-v] [--sysroot path]
oscc --link <a.cpo> <b.cpo> ... [-o output.app]
oscc --check <input.cp>
oscc --test [--no-bench]
```

Особенности:

- default sysroot для обычной сборки — `sysroot` относительно рабочего
  каталога, если не передан `--sysroot`;
- `--check` сейчас не разбирает `--sysroot` и использует жёстко заданный
  относительный путь `sysroot`;
- `-v` печатает AST/стадии/bytecode там, где это реализовано;
- успешная компиляция примера не означает успешный запуск на VM.

## Tests

Текущий набор `oscc --test` использует собственный C++ test harness.
Он компилирует C+-фрагменты, строит runtime image, запускает её через
`runtime::execute_image` и проверяет exit code/output/errors.

На Windows этот путь зависит от `runtime.dll` и MASM `execute.asm`.

### Что ещё не сделано

- Старая reference VM и MASM следуют 32-битной value/address model; пробный
  VM64 не подключён к production compiler/image/MASM и не определяет ABI;
  отдельный AST → VM64 мост и TV64 являются только тестовыми прототипами.
- Оба старых backend прошли по 369 проверок на разных компьютерах; детального
  сравнения одинаковых изображений и ошибочных случаев ещё нет. Reference
  намеренно ограничивает неверные memory/global accesses и переполнение
  деления, где MASM может аварийно завершиться.
- Harness теперь отделяет status от exit code; lexer, compilation и VM errors
  не должны совпадать с результатом успешной программы. Нужны дальнейшие
  regression tests и расширение проверок на Windows.
- Нужны ABI/layout tests и перенос обоих backend на согласованный контракт.

Отчёт пользователя не заменяет clean build с сохранённым логом. GoogleTest
ради миграции не вводится (D-0005).

## Smoke check, выполненный 2026-12-02

Это историческая временная проверка до появления CMake/reference VM:

- `g++ 12.2`, `-std=c++20`;
- собраны `src/tools/oscc/src`, кроме `tests/`;
- `run_all_tests()` заменён временной заглушкой;
- небольшой `.cp` успешно собран в `.app`;
- verbose codegen показал использование local opcodes.

В том smoke check не проверялись MASM VM, `oscc --test`, linker end-to-end,
OS boot и Windows DLL integration. Более свежий результат — выше.

## Минимальный отчёт о проверке

После сборки или теста фиксировать:

```text
Date:
Commit:
OS / compiler:
Command:
Result:
Passed / failed:
Not checked:
```