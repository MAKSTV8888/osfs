# STYLE — рабочий стиль кода

Status: ACTIVE
Last updated: 2026-12-02
Scope: новый и изменяемый код компилятора, VM/runtime, toolchain и C+ sysroot.

Стиль опирается на существующий код проекта. При форматировании сохранять
семантику, полезные комментарии и логику; учитывать соседний код и особенности
языка файла. Форматирование рекомендуется выделять в отдельные изменения.

## Эталонные файлы

- `src/drivers/fs/include/fs/api.h` и `src/drivers/fs/src/` — стиль файловой
  системы, структура и оформление функций.
- `src/tools/oscc/include/oscc/frontend/lexer.h` — header, комментарии,
  объявления методов, private state.
- `src/tools/oscc/src/frontend/lexer.cpp` — implementation style,
  constructor initializer lists, control flow.
- `src/tools/oscc/include/oscc/frontend/ast.h` — AST types и ownership.
- `src/tools/oscc/src/codegen/codegen_statements.cpp` — более сложная логика,
  `switch`, emission и локальные переменные.
- `src/runtime/include/runtime/exec_context.h` и `src/runtime/src/vm.cpp` —
  низкоуровневый layout и VM/host boundary.
- `src/sysroot/std/types.hp`, `string.hp`, `vector.hp` — стиль C+ sysroot.


## Общие правила

- C++20 для host/toolchain, C+ для sysroot и будущего guest-кода.
- Отступ — 4 пробела, без tabs.
- K&R braces: открывающая скобка на строке конструкции.
- `else` ставится на новой строке после закрывающей `}`.
- Имена файлов — `snake_case`: `.h`, `.cpp`, `.hp`.
- Код, идентификаторы и комментарии в коде — английские.
- Документация проекта может быть русской.
- Массовое форматирование не смешивать с функциональными изменениями; не
  переименовывать сущности и не менять поведение ради форматирования.

## C++ naming

- Классы, структуры, enum types — `PascalCase`: `BytecodeGenerator`,
  `CompileError`, `TypeKind`.
- Методы и функции — `snake_case`: `get_next_token`, `write_runtime_image`.
- Локальные переменные и параметры — `snake_case`.
- Private data members — `_snake_case`: `_source`, `_frame_size`.
- Compile-time constants — `UPPER_SNAKE_CASE`: `MAX_FRAMES`, `OBJECT_MAGIC`.
- Enum class values в существующем коде обычно `UPPER_SNAKE_CASE`.
- Не вводить венгерскую нотацию и префиксы `m_`, `s_`, `g_` без отдельного
  решения.

## Headers и includes

- Использовать `#pragma once`.
- В `.cpp` первым подключать собственный header, затем пустая строка,
  затем стандартные/системные headers.
- Проектные includes — через `<...>`, с полным путём от include root:
  `#include <oscc/frontend/lexer.h>`.
- Внутри C+ sysroot используются локальные includes через `"..."`.
- Не добавлять `using namespace` в production headers.
- Include только то, что действительно нужно файлу.

## Форматирование конструкций

- Аргументы длинного объявления/вызова переносить по одному на строку,
  закрывающую `);` — на отдельной строке, как в `lexer.h`/`lexer.cpp`.
- Constructor initializer list — по одному member на строку, с `:` на первом:

```cpp
Lexer::Lexer(
    std::string_view source_code,
    std::string file_name
)
    : _source(source_code),
    _file_name(std::move(file_name)),
    _position(0) {
}
```

- Для указателей/ссылок придерживаться существующего написания:
  `const std::string& name`, `uint8_t* memory`, `ExprPtr`.
- Использовать `nullptr`, `static_cast`, `const` locals там, где это
  соответствует текущему стилю.
- Не злоупотреблять `auto`: тип должен оставаться понятным из контекста.
- `switch`: `case` на одном уровне со `switch`, между case-блоками
  обычно пустая строка. Не прятать fallthrough — помечать явно.

## Комментарии

- Комментарий объясняет назначение, контракт или неочевидное ограничение,
  а не пересказывает каждую строку.
- Public declarations в headers обычно сопровождаются коротким комментарием.
- Для крупных секций использовать принятый разделитель:

```cpp
// ==================== TYPES ====================
```

- Сохранять важные объяснения ABI/layout/инвариантов.
- При изменении логики обновлять связанные комментарии в том же патче.
- Не оставлять закомментированный старый код и устаревшие TODO без причины.

## Владение и ошибки

- AST nodes принадлежат через `std::unique_ptr` (`ExprPtr`, `StmtPtr`).
- Raw pointers/references использовать для невладеющего доступа.
- Следовать существующей модели ошибок конкретного слоя:
  `CompileError`, `Status`, `ExecResult`, `bool + errno` в sysroot.
- Не вводить exceptions, новый глобальный error framework или новый ABI
  без отдельного решения.

## VM и ABI

- Layout `ExecContext`, `Frame`, `Function`, `Instruction` является общим
  контрактом C++ и MASM.
- При изменении layout обновлять C++-структуру, `static_assert`, asm offsets
  и документацию вместе.
- Opcode values нельзя переставлять или переиспользовать без версионирования
  формата и анализа совместимости.
- Скоростной ASM backend не удаляется ради переносимости; для agent/Linux
  используется reference backend по D-0004.

## C+ sysroot

- Функции — `snake_case`, структуры — `PascalCase`, поля — `snake_case`,
  макросы/константы — `UPPER_SNAKE_CASE`.
- Сохранять консервативный C+ subset: не использовать возможности,
  которые compiler/VM ещё не реализуют.
- Не полагаться на struct return-by-value, `void*`-конверсии, 64-битные
  типы или неопределённое поведение без отдельной проверки.
- Буферы и ownership описывать комментариями: кто владеет памятью,
  можно ли передавать `nullptr`, входит ли NUL/терминатор в capacity.
- Ошибки API оформлять последовательно с текущими headers:
  `bool`/`int` result и `errno`, без скрытого host runtime.

## Рефакторинг

Размер файла сам по себе не повод для переписывания. Выделять общую логику
или разделять файл, когда это помогает конкретной задаче, устраняет дублирование
или делает тестирование безопаснее. Не смешивать такой рефакторинг с массовым
переформатированием; сохранять поведение и проверять изменённые пути тестами.

## Проверка стиля

Перед патчем:

1. Прочитать целевой файл и соседние файлы слоя.
2. Повторить их локальные соглашения, если они не противоречат этому документу.
3. Держать патч маленьким и предметным.
4. Собрать/проверить изменённый путь, если окружение позволяет.
5. Явно сообщить, если проверка не запускалась.