# BUILD — сборка и проверка

Status: ACTIVE
Last updated: 2026-12-02

## Уровни проверки

- `static` — состояние подтверждено чтением исходников.
- `build` — целевой компонент реально собран.
- `tests` — реально запущены тесты; нужны команда и результат.

Нельзя писать «всё работает», если выполнен только `static`.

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
в исключения `.gitignore`. Полная сборка solution после этого всё ещё
требует отдельной Windows-проверки.

## CMake: компилятор и frontend regression tests

Нужны CMake 3.20+, C++20 compiler и Python 3 (для CTest). Из корня:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

На Windows с Visual Studio generator вместо первого вызова использовать
`cmake -S . -B build -A x64`, а к двум следующим добавить `--config Debug`
для сборки и `-C Debug` для CTest соответственно. Этот Windows-путь пока
не проверен в данной среде.

Это **compiler-only** target: он собирает frontend, codegen и linker, но не
собирает VM или существующий `oscc --test`. Такой `oscc --test` сообщает об
отсутствии VM-тестов и возвращает ошибку; он не имитирует успешный прогон.
Для полноценного Windows `--test` по-прежнему используется `osfs.sln` с MASM.

Проверено на Linux с GCC 12.2 и CMake (2026-12-02): обе CTest-группы
успешны: 10 CLI regression cases и отдельный C++ test контракта
препроцессора. VM, Windows и выполнение образов не проверялись.

## Compiler CLI

Фактические режимы `oscc` по `main.cpp`:

```bat
oscc <input.cp> [-o output.app] [-v] [--sysroot path]
oscc -c <input.cp> [-o output.cpo] [-v] [--sysroot path]
oscc --link <a.cpo> <b.cpo> ... [-o output.app]
oscc --check <input.cp>
oscc --test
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

### Чего пока нет

На 2026-12-02 нет поддерживаемой одной команды, которая на Linux собирает
весь compiler + VM и запускает все тесты.

Запланированный путь по D-0004:

1. Добавить portable C++ reference implementation `execute_internal`.
2. Расширить имеющийся compiler-only CMake target до runtime/tests.
3. Запускать существующие tests на Linux без изменения их смысла.
4. Сохранить MSVC/MASM build как speed backend.
5. Добавить одинаковые прогоны для ASM и reference backend.

Не заменять существующие tests на GoogleTest только ради моды; причина
и критерии — в D-0005.

## Smoke check, выполненный 2026-12-02

Это временная проверка агента, не официальный build target:

- `g++ 12.2`, `-std=c++20`;
- собраны `src/tools/oscc/src`, кроме `tests/`;
- `run_all_tests()` заменён временной заглушкой;
- небольшой `.cp` успешно собран в `.app`;
- verbose codegen показал использование local opcodes.

Не проверялись: MASM VM, `oscc --test`, linker end-to-end, OS boot,
Windows DLL integration.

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