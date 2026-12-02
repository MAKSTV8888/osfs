# DECISIONS — журнал решений

Status: ACTIVE
Last updated: 2026-12-02

Формат: дата, статус, контекст, решение, последствия. Новые решения добавляются
вниз. Отменённое решение не удаляется — оно получает статус `SUPERSEDED`
и ссылку на замену.

---

## D-0001 — 2026-12-02 — Документация как внешняя память

Status: ACCEPTED

**Контекст.** Проект разрабатывался через обычные чаты с ограниченным
контекстом. Старые INFO/STATUS документы смешивали код, планы разных поколений
и правила для ИИ. После перерыва восстановить актуальное состояние невозможно.

**Решение.**

- Разделить `NOW.md`, `VISION.md`, `DECISIONS.md`, `BUILD.md`, `STYLE.md`.
- Старые документы перенести в `archive/legacy-2026-12-02/`.
- У проверенных фактов указывать дату, commit и уровень проверки.
- Архитектурные повороты фиксировать отдельными записями, а не переписывать
  историю молча.

**Последствия.** Перед работой агент читает `docs/README.md` и `NOW.md`.
Планы нельзя считать реализованными без подтверждения кодом.

---

## D-0002 — 2026-12-02 — WAL/hardwire-концепция отменена

Status: SUPERSEDED
Superseded by: D-0003

**Контекст.** Схема `boot.exe + hardwire.dll + runtime.dll + oscc.exe`,
`wal.odl`, `.odl/.osl` возникла из неверного представления владельца о роли
Windows HAL. После изучения реальной задачи HAL архитектура была
переосмыслена.

**Решение.** Не реализовывать старую WAL/hardwire-схему и не использовать
её как обязательное правило для агента. Архивные упоминания сохраняются
только как история.

---

## D-0003 — 2026-12-02 — Тонкий Windows host, максимум логики ОС на C+

Status: ACCEPTED AS DIRECTION

**Контекст.** Владелец хочет использовать созданный язык C+ для самой ОС,
а не ограничиться приложениями поверх C++-ядра.

**Решение.** Новое направление: host предоставляет минимально необходимую
VM/Windows-инфраструктуру и speed-critical primitives; логика ОС по
возможности переносится внутрь guest и пишется на C+.

**Не решено.** Точный ABI, memory map, boot chain, disk format, process model,
MCP placement и судьба конкретных старых компонентов. Эти вопросы остаются
в `VISION.md` до отдельных решений.

---

## D-0004 — 2026-12-02 — MASM VM сохраняется, добавляется test backend

Status: ACCEPTED AS WORKING DECISION

**Контекст.** Скорость VM важна, поэтому основной interpreter написан на
x64 MASM. Но агент работает в Linux и не может запускать MASM tests.

**Решение.**

- Сохранить `execute.asm` как production/speed backend для Windows.
- Добавить переносимый C++ reference backend с тем же `execute_internal`
  контрактом для сборки и тестов на Linux.
- В перспективе сравнивать поведение ASM и reference backend одинаковыми
  VM/image тестами.

**Последствия.** Это не замена asm и не переписывание VM. Детали build-системы
выбираются при реализации.

---

## D-0005 — 2026-12-02 — Тесты пока не переписываются на GoogleTest

Status: ACCEPTED AS WORKING DECISION

**Контекст.** В `oscc` уже есть собственный набор end-to-end tests:
компиляция C+, запуск image и проверка результата. Проблема текущей проверки —
MASM-only runtime и отсутствие переносимой сборки, а не отсутствие gtest/gmock.

**Решение.**

- Сохранить существующий test harness и накопленные language tests.
- Сначала обеспечить их запуск через reference VM backend и CTest/CLI.
- Не делать сейчас массовую миграцию на GoogleTest или GoogleMock.
- GoogleTest можно позже добавить точечно для host-side unit tests,
  если появится конкретная польза.

---

## D-0006 — 2026-12-02 — Стиль определяется по compiler/language коду

Status: ACCEPTED

**Контекст.** Старый `drv_fs` был первым эталоном стиля, но OS-слой, скорее
всего, будет переписан. Наиболее актуальный и ценный код — компилятор, VM,
runtime и C+ sysroot.

**Решение.** `STYLE.md` строится по `src/tools/oscc`, `src/runtime`,
`src/sysroot` и связанному toolchain. Не проводить массовое переформатирование
старого OS-кода под этот документ.

---

## D-0007 — 2026-12-02 — `.app` будет перепроектирован; `.mod` не принят

Status: ACCEPTED AS DIRECTION

**Контекст.** Черновик Gemini предложил новые форматы и модульную систему,
но автор видел только часть этих идей и не подтвердил их.

**Решение.**

- Текущий `.app` остаётся фактом существующего кода, но целевой формат
  будет проектироваться заново.
- `.mod` и предложенная Gemini система драйверов/модулей отклонены как
  непроверенное дополнение, а не требование владельца.
- `.bin`, `bootmgr.bin`, 512-byte sectors и конкретная разметка дисков
  не считаются принятыми решениями.

---

## D-0008 — 2026-12-02 — Compiler v1 означает практическую замену C

Status: ACCEPTED AS DIRECTION

**Контекст.** Для написания stdlib и новой ОС на C+ текущего C-подобного
подмножества недостаточно. Старый roadmap v1 как «C без C++» остаётся
актуальным по смыслу, хотя детали старого плана устарели.

**Решение.**

- Ближайшая крупная цель — compiler v1 для практического freestanding C-style
  кода без C++ OOP/features.
- Сначала закрываются correctness bugs, затем операторы/объявления,
  preprocessor, aggregate/variadic ABI и полная type system.
- Конкретный gap analysis и порядок работ находятся в `COMPILER_V1.md`.
- Прежнее предложение ILP32 отменено и заменено 64-битным направлением
  по D-0009. Optional C11 части фиксируются отдельно.

**Последствия.** IR, optimizer, OOP и декоративные IDE-фичи не должны
обгонять базовую C-совместимость. Каждая новая возможность требует
compile/run tests, а не только успешного parser probe.

---

## D-0009 — 2026-12-02 — Только 64-битная система, без 32-bit compatibility

Status: ACCEPTED AS REQUIREMENT; LP64 — WORKING PROPOSAL

**Контекст.** Текущая VM, value stack, указатели и object/image structures
преимущественно 32-битные. Владелец не хочет повторять Windows-подход
с поддержкой 32-битного legacy.

**Решение.**

- Рабочее предложение data model — LP64: `int` 32 бита; `long`, `long long`, указатели,
  `size_t`, `intptr_t` — 64 бита; `double` — 64 бита.
- Никакого ILP32 mode, 32-bit syscall ABI или compatibility layer.
- VM value stack, globals, адреса, object sizes, calling convention,
  syscall ABI и форматы должны быть перепроектированы под LP64.
- Reference VM и MASM backend должны в итоге соблюдать один 64-битный
  контракт. Временные тесты текущего bytecode допустимы для проверки
  миграции; это не обязательство поддерживать старый формат в продукте.
- Совместимость со старыми 32-bit `.app`/`.cpo`/images не требуется.

**Последствия.** Текущую 32-битную VM нельзя считать целевой основой.
Это крупное архитектурное изменение Phase 0, а не поздняя добавка
`long long`.

---

## D-0010 — 2026-12-02 — `defer` входит в язык C+

Status: ACCEPTED AS REQUIREMENT; SEMANTICS PROPOSED

**Контекст.** `defer` отсутствует в C, но полезен для явного освобождения
ресурсов и не требует C++ RAII/exceptions.

**Решение.**

- Добавить `defer` как собственное расширение C+. Следующая семантика —
  рабочее предложение, точный синтаксис и ограничения ещё надо утвердить.
- Привязка к ближайшему lexical scope, выполнение LIFO при выходе из scope.
- Работает при normal fallthrough, `return`, `break`, `continue`, если они
  покидают scope.
- `return expression` вычисляется до выполнения defer'ов.
- Выражения deferred statement вычисляются в момент выхода из scope.
- В loop body defer выполняется на каждой итерации.
- `errdefer`, exceptions и VM-trap unwinding в базовую версию не входят.

**Последствия.** Нужны parser/AST/codegen/tests. Поведение при `goto`,
выходящем из scope, а также регистрация при условном выполнении,
допустимые deferred statements и переходы внутрь scope фиксируются до реализации.

---

## D-0011 — 2026-12-02 — Один канонический symbol mangling

Status: ACCEPTED AS REQUIREMENT; GRAMMAR OPEN

**Контекст.** В текущем `.cpo` используются plain symbol names. Владелец не
хочет получить два параллельных мира C mangling и C++ mangling, как это
сложилось в Windows/C++ toolchain.

**Решение.**

- У C+ будет одна версионируемая symbol/mangling scheme для compiler,
  linker, debugger и runtime.
- Никакого отдельного C-mode mangling рядом с C++-mode mangling.
- Схема должна исключать коллизии между translation units/internal symbols,
  быть детерминированной и пригодной для diagnostics.
- Точная grammar, участие type signature и правила export/import
  утверждаются отдельным решением до object/app format vNext.

**Последствия.** Текущие plain names не считаются стабильным ABI.

---

## Открытые решения

- Host/guest call ABI.
- 64-bit instruction encoding и LP64 calling convention.
- Точная grammar единого symbol mangling.
- Поведение `defer` при `goto` наружу из scope.
- Новый `.app` format и boot image format.
- Boot chain и memory map.
- Disk/partition format.
- MCP placement, transport и security model.
- Точный объём OS-кода, который будет выброшен или переписан.