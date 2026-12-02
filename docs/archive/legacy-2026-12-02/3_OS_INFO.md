# 3. OS Info — операционная система Open System


> Файл «как устроено» по ОС **OSFS / Open System**.
> Стабильная информация. Часто меняющееся (статус, баги, планы) — в `5_OS_STATUS.md`.


---


## 3.1 Обзор


Open System — собственная ОС, которая работает **внутри Windows 10** как
hosted-среда, но архитектурно рассматривается как отдельная система со своими:
- микроядром;
- файловой системой (inode-based, образы `.osd`);
- виртуальной машиной (общая с компилятором, см. `2_COMPILER_INFO.md`);
- языком C+ и компилятором `oscc`;
- LSP-сервером и toolchain.


Версия ОС: **0.2.0** (`kernel/types.h`: major/minor/patch, build name `dev`).


Реализация: **C++20 / MSVC**, решение Visual Studio, x64.


---


## 3.2 Текущая архитектура (сейчас)


Снаружи ОС живут Windows-модули (проекты решения):


| Модуль | Назначение |
|---|---|
| `boot.exe` | host-загрузчик: `kernel::boot(disk, BootMode::Normal)` |
| `osdbg.exe` | host-отладчик/сервисный режим: грузит `kernel.dll`, вызывает `cmd.dll` |
| `kernel.dll` | микроядро |
| `user.dll` | user API поверх syscall |
| `cmd.dll` | встроенная оболочка |
| `runtime.dll` | виртуальная машина |
| `fs.dll`, `console.dll`, `display.dll`, `render.dll` | драйверы |
| `osgdi.dll` | оконный слой поверх render |
| `oscc.exe`, `oslsp.exe`, `formtool.exe`, `usertest.exe` | инструменты |


Слои: **Host** (boot/osdbg) → **Kernel** → **Drivers** → **User** → **Apps**.
Toolchain (oscc/runtime) стоит отдельно и обслуживает и ОС, и язык.


> ВАЖНО: это текущая кодовая база. Целевая архитектура находится в процессе
> глубокого пересмотра в сторону AI-native среды (см. раздел 3.9 и `5_OS_STATUS.md`).


---


## 3.3 Ядро (`kernel.dll`, `src/system/kernel`)


### Общее
- `BootMode`: `Service` (0, «Ring -1», без security-проверок) / `Normal` (1).
- `Status`: OK, NotInitialized, AlreadyRunning, DiskNotFound, DiskCorrupted,
  OutOfMemory, InvalidHandle, AccessDenied, NotFound, AlreadyExists, InvalidArg,
  IOError, InternalError.
- `State`: Offline → Booting → Running → Shutdown.
- Глобальный контекст `KernelContext` + mutex; консольные callbacks от host.


### Boot (`core/boot.cpp`)
1. открывает `.osd` через fs-драйвер, читает FSInfo;
2. инициализирует: memory → handle table → process table → trace;
3. создаёт system-процесс;
4. в `Normal`-режиме ищет `/system/init.app` и запускает его;
   при отсутствии/падении — лог `fatal` и «recovery mode» (TODO, см. 5).
5. C-экспорты для host: `kernel_boot_c`, `kernel_shutdown_c`,
   `kernel_log_set_enabled_c`, `kernel_set_console_callbacks`.


### Процессы (`runtime/process.cpp`)
- Таблица на **64** процесса; PID 0 = kernel-процесс.
- Процесс = **Win32-поток** (`CreateThread`), у каждого:
  stack (4 страницы), data/heap (16 страниц), code-сегмент;
  состояния: Empty/Created/Running/Stopping/Stopped; уровни User/Admin/System/Kernel.
- Жизненный цикл: `process_create`, `process_load_code`, `process_start`,
  `process_wait`, `process_kill`.
- VM-мост: `vm_syscall_bridge` — байткод `__syscall(1, addr)` печатает строку.


### Память (`runtime/memory.cpp`)
- Плоский heap `uint8_t[4 МБ]` = 1024 страницы × 4096 байт;
- vaddr = 0x10000 + offset; страницы с owner_pid + alloc_id;
- contiguous allocation; `alloc/free/free_all/write/read/get_ptr`.


### Хэндлы (`runtime/handle.cpp`)
- Таблица на **256** хэндлов; типы: None/File/Directory/Process/Console/Memory;
- флаги: Read/Write/ReadWrite; уровень: User/Admin/System/Kernel;
- владелец (pid), путь, курсор, размер; проверка доступа в `can_access`.


### Syscall (`core/syscall.cpp`) — два уровня ABI
1. **Байткод-уровень (VM)**: `__syscall(id, args...)`, аргументы на стеке,
   сверху `arg_count`. Сейчас в ядре реализован только
   `1 = print_string(char*)`.
2. **C++-уровень (kernel::syscall)**: `SyscallId` + `SyscallArgs` →
   `SyscallResult`. Набор:


| Группа | ID | Syscall |
|---|---|---|
| FS | 100–112 | OpenFile, CloseHandle, ReadHandle, WriteHandle, CreateFile, CreateDir, Remove, Rename, ListDir, ImportFile, ExportFile, SeekHandle, StatFile |
| Process | 200–206 | GetPid, Exit, CreateProcess, StartProcess, WaitProcess, TerminateProcess, GetProcessInfo |
| System | 300 | GetInfo |
| Memory | 400–403 | AllocPages, FreePages, ReadMemory, WriteMemory |
| Console | 500–503 | ConsoleWrite, ConsoleWriteLn, ConsoleRead, ConsoleClear |


### Логирование и трассировка
- `log`: ring buffer **2048** записей, уровни Debug/Info/Warn/Error/Fatal,
  цветной вывод, `init/set_level/set_enabled/get_entry/clear`.
- `trace`: ring buffer **1024** записей всех syscall (pid, id, status),
  `log_call/log_result/log_error`, формат `[pid=N] SyscallName -> StatusName`.


### Консоль ядра
`console_write/writeln/read/clear` — идёт в console-драйвер или в host-callbacks.


---


## 3.4 Файловая система (`fs.dll`, `src/drivers/fs`)


- inode-based, концептуально похожа на ext2; образ — `.osd`.
- `FS_MAGIC = "OSFS"` (0x4F534653), `FS_VERSION = 2`.
- `BLOCK_SIZE = 4096`, `MAX_BLOCKS = 65536`, `MAX_INODES = 4096`,
  `MAX_FILENAME = 255`, `INODE_SIZE = 128`, `DIRECT_BLOCKS = 12`.


### Layout диска
```
[superblock: 512 Б] [inode bitmap] [block bitmap] [inode table] [data ...]
```
- суперблок в блоке 0;
- inode: тип (Empty/File/Directory), permissions, link_count, size,
  created/modified (unix timestamp), owner_uid/group_gid (v2),
  12 прямых блоков + indirect, reserved;
- DirectoryEntry: 260 Б = inode_id + name[256]; `INVALID_INODE_ID = 0xFFFFFFFF`;
- пути абсолютные, `/` — корень (root inode = 0).


### API (`fs/api.h`)
`format/open/close/flush/get_info`, `mkdir/ls/rm`, `create_file/write_file/read_file`,
`stat`, `import_file/export_file`, `rename`.
Внутри: `BlockDevice` (fstream поверх файла-образа), `Bitmap` (inode/block),
`Superblock`, `Inode`, `DirectoryEntry`, path-хелперы (`api/internal.h`).
`fs_handle_t` — указатель на `FileSystemContext`.


### Ограничения (сейчас)
- файл до `BLOCK_SIZE × DIRECT_BLOCKS` = **48 КБ** (лимит import/записи);
- `write_file` перезаписывает файл целиком;
- в директориях используется только `direct[0]`.


---


## 3.5 Драйверы и графика


| Модуль | Технология | API |
|---|---|---|
| `console.dll` | Win32 консоль | `write/writeln/read/clear`, история строк |
| `display.dll` | **Direct3D 11** | `Init/Shutdown/GetHwnd/GetDevice/GetContext/BeginFrame/EndFrame/Clear` |
| `render.dll` | **Direct2D + DirectWrite** | `Init/Shutdown/DrawRect/DrawLine/DrawString` |
| `osgdi.dll` | поверх render | виртуальные окна (до 64), события `PollEvent`, примитивы |


> Заметка: сейчас ядро **не использует** display/render/osgdi — это задел
> под GUI (в коде osgdi планируется замена на Nuklear).


---


## 3.6 User API (`user.dll`)


Тонкая обёртка над `kernel::syscall`:
- `user::system` — `is_ready`, `get_system_info`;
- `user::filesystem` — open/close/read/write, list_dir/create_dir/create_file/
  remove/rename, write_file/read_file, import_file/export_file;
- `user::process` — get_pid/create/start/wait/terminate/exit;
- `user::memory` — alloc/free/write/read;
- `user::console` — write/writeln/readln/clear.


Статусы маппятся из `kernel::Status` (например `OutOfMemory` → `DiskFull`).


Стандартная библиотека языка (`sysroot/std/io.hp`) — пока минимальна:
`print(char*)` и `println(char*)` через `__syscall(1, ...)`.


---


## 3.7 Оболочка (`cmd.dll`)


`cmd_main()` — промпт `osfs>`. Команды:
`ls, mkdir, touch, write, read, rm, rename, stat, info, help, run, import, export, cls, exit`.
`run <file.app>` запускает приложение через `kernel::launch_app` + `process_wait`.


---


## 3.8 Инструменты


| Инструмент | Назначение |
|---|---|
| `formtool.exe` | `formtool <out.osd> <total_blocks> <volume_label>` — создание образа |
| `osdbg.exe` | host-отладчик: `osdbg [disk.osd] [--logs]`; сервисный режим + оболочка |
| `usertest.exe` | интеграционные тесты kernel/user: ФС, хэндлы, процессы, trace, память, консоль; `boot("disk.dat", Normal)` |
| `oscc.exe` | компилятор (см. `2_COMPILER_INFO.md`) |
| `oslsp.exe` | LSP-сервер (см. `2_COMPILER_INFO.md`) |
| `osmcp.exe` | *(план)* MCP-сервер (Model Context Protocol) для управления системой через ИИ |


> Известная особенность: для запуска все DLL временно лежат рядом с `.exe`
> (`src/shared/dll_paths.h` + `AddDllDirectory`). Это осознанное временное
> решение, переработка layout'а — в планах (см. `5_OS_STATUS.md`).


---


## 3.9 Целевая архитектура — концепция на пересмотре (AI-Native)


> **Внимание:** Старый план по разделению системы на 4 хостовых бинарника
> и WAL.odl заморожен. Архитектура ОС переосмысливается с прицелом на
> **AI-first среду** и глубокую интеграцию с протоколом **MCP**.


### Исторический черновой план (заморожен)
- Снаружи: `boot.exe`, `hardwire.dll`, `runtime.dll`, `oscc.exe`.
- Внутри образа: `boot.app`, `kernel.app`, `WAL.odl` (Windows Abstraction Layer).
- Ядро и драйверы компилируются в `.app`/`.odl`.


### Новые архитектурные ориентиры
1. **Нативная поддержка ИИ-агентов**: ОС и её компоненты проектируются так,
   чтобы ими мог бесшовно оперировать ИИ через стандартизированные протоколы.
2. **MCP-слой**: инструмент `osmcp.exe` становится первоклассным шлюзом
   к виртуальному диску `.osd`, компилятору `oscc` и исполнительной среде VM.
3. **Границы подсистем**: взаимодействие ядра, виртуальной машины и хоста
   будет уточнено по мере формулирования новых требований (см. `5_OS_STATUS.md`).


### Форматы файлов ОС
| Расширение | Расшифровка | Применение |
|---|---|---|
| `.app` | Application | исполняемый файл ОС (образ VM) |
| `.osd` | Open System Disk | образ диска FS |
| `.cp` | C Plus | исходник C+ |
| `.cpo` | C Plus Object | объектный файл (раздельная компиляция) |
| `.hp` | Header Plus | заголовок C+ |
| `.odl` | Open Dynamic Library | динамическая библиотека ОС (целевое) |
| `.osl` | Open Static Library | статическая библиотека ОС (целевое) |