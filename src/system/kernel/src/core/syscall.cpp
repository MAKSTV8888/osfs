#include <kernel/syscall.h>
#include <kernel/kernel.h>
#include <kernel/process.h>
#include <kernel/trace.h>

#include <cstring>

namespace kernel {

    namespace {

        AccessLevel process_level_to_access_level(ProcessLevel level) {
            switch (level) {
            case ProcessLevel::Kernel:
                return AccessLevel::Kernel;

            case ProcessLevel::System:
                return AccessLevel::System;

            default:
                return AccessLevel::User;
            }
        }

    } // namespace

    SyscallResult syscall(SyscallId id, const SyscallArgs& args) {
        SyscallResult result{};
        result.status = Status::OK;
        result.handle = INVALID_HANDLE;
        result.value = 0;
        result.exit_code = 0;

        const pid_t caller_pid = process_current();

        trace::log_call(caller_pid, id);

        ProcessInfo caller_info{};
        if (!process_get_info(caller_pid, caller_info)) {
            result.status = Status::AccessDenied;
            trace::log_error(caller_pid, id, result.status);
            return result;
        }

        const AccessLevel caller_level = process_level_to_access_level(caller_info.level);

        switch (id) {
            // ==================== FILESYSTEM ====================

        case SyscallId::OpenFile: {
            const handle_t handle = open_file(args.path, caller_level, args.access_flags);

            if (handle == INVALID_HANDLE) {
                result.status = Status::NotFound;
            }
            else {
                result.handle = handle;
            }

            break;
        }

        case SyscallId::CloseHandle: {
            result.status = close_handle(args.handle, caller_level, caller_pid);
            break;
        }

        case SyscallId::ReadHandle: {
            result.status = read_handle(
                args.handle,
                caller_level,
                caller_pid,
                args.buffer,
                args.buffer_size,
                args.out_bytes
            );
            break;
        }

        case SyscallId::WriteHandle: {
            result.status = write_handle(
                args.handle,
                caller_level,
                caller_pid,
                args.data,
                args.size
            );
            break;
        }

        case SyscallId::SeekHandle: {
            result.status = seek_handle(
                args.handle,
                caller_level,
                caller_pid,
                args.cursor
            );
            break;
        }

        case SyscallId::CreateFile: {
            result.status = create_file(args.path);
            break;
        }

        case SyscallId::CreateDir: {
            result.status = create_dir(args.path);
            break;
        }

        case SyscallId::Remove: {
            result.status = remove(args.path);
            break;
        }

        case SyscallId::Rename: {
            result.status = rename(args.path, args.path2);
            break;
        }

        case SyscallId::ListDir: {
            result.status = list_dir(
                args.path,
                static_cast<DirEntryInfo*>(args.buffer),
                args.buffer_size,
                args.out_count
            );
            break;
        }

        case SyscallId::StatFile: {
            if (args.buffer == nullptr || args.buffer_size < sizeof(StatInfo)) {
                result.status = Status::InvalidArg;
                break;
            }

            StatInfo info{};
            result.status = stat_file(args.path, info);

            if (result.status == Status::OK) {
                std::memcpy(args.buffer, &info, sizeof(StatInfo));
            }

            break;
        }

        case SyscallId::ImportFile: {
            result.status = import_file(args.path, args.path2);
            break;
        }

        case SyscallId::ExportFile: {
            result.status = export_file(args.path, args.path2);
            break;
        }

                                  // ==================== PROCESS ====================

        case SyscallId::GetPid: {
            result.value = caller_pid;
            break;
        }

        case SyscallId::Exit: {
            result.status = process_kill(caller_pid) ? Status::OK : Status::InternalError;
            break;
        }

        case SyscallId::CreateProcess: {
            const pid_t new_pid = launch_app(args.path);

            if (new_pid == INVALID_PID) {
                result.status = Status::IOError;
            }
            else {
                result.value = new_pid;
            }

            break;
        }

        case SyscallId::StartProcess: {
            const pid_t target_pid = static_cast<pid_t>(args.handle);

            if (!process_start(target_pid)) {
                result.status = Status::IOError;
            }

            break;
        }

        case SyscallId::WaitProcess: {
            const pid_t target_pid = static_cast<pid_t>(args.handle);
            uint32_t exit_code = 0;

            if (!process_wait(target_pid, exit_code)) {
                result.status = Status::IOError;
            }
            else {
                result.exit_code = exit_code;
            }

            break;
        }

        case SyscallId::TerminateProcess: {
            const pid_t target_pid = static_cast<pid_t>(args.handle);

            if (!process_kill(target_pid)) {
                result.status = Status::NotFound;
            }

            break;
        }

        case SyscallId::GetProcessInfo: {
            const pid_t target_pid = static_cast<pid_t>(args.handle);

            if (args.buffer == nullptr || args.buffer_size < sizeof(ProcessInfo)) {
                result.status = Status::InvalidArg;
                break;
            }

            ProcessInfo info{};
            if (!process_get_info(target_pid, info)) {
                result.status = Status::NotFound;
            }
            else {
                std::memcpy(args.buffer, &info, sizeof(ProcessInfo));
            }

            break;
        }

                                      // ==================== SYSTEM ====================

        case SyscallId::GetInfo: {
            if (args.buffer == nullptr || args.buffer_size < sizeof(BootInfo)) {
                result.status = Status::InvalidArg;
                break;
            }

            BootInfo info{};
            result.status = get_boot_info(info);

            if (result.status == Status::OK) {
                std::memcpy(args.buffer, &info, sizeof(BootInfo));
            }

            break;
        }

                               // ==================== MEMORY ====================

        case SyscallId::AllocPages: {
            const memory::vaddr_t vaddr = memory::alloc(caller_pid, args.num_pages);

            if (vaddr == memory::INVALID_VADDR) {
                result.status = Status::OutOfMemory;
            }
            else {
                result.value = vaddr;
            }

            break;
        }

        case SyscallId::FreePages: {
            result.status = memory::free_for_pid(caller_pid, args.vaddr);
            break;
        }

        case SyscallId::ReadMemory: {
            result.status = memory::read(caller_pid, args.vaddr, args.buffer, args.size);
            break;
        }

        case SyscallId::WriteMemory: {
            result.status = memory::write(caller_pid, args.vaddr, args.data, args.size);
            break;
        }

                                   // ==================== CONSOLE ====================

        case SyscallId::ConsoleWrite: {
            result.status = console_write(static_cast<const char*>(args.data));

            if (result.status == Status::OK && args.data != nullptr) {
                result.value = static_cast<uint32_t>(std::strlen(static_cast<const char*>(args.data)));
            }

            break;
        }

        case SyscallId::ConsoleWriteLn: {
            result.status = console_writeln(static_cast<const char*>(args.data));

            if (result.status == Status::OK && args.data != nullptr) {
                result.value = static_cast<uint32_t>(std::strlen(static_cast<const char*>(args.data)) + 1);
            }

            break;
        }

        case SyscallId::ConsoleRead: {
            uint32_t bytes_read = 0;

            result.status = console_read(
                static_cast<char*>(args.buffer),
                args.buffer_size,
                &bytes_read
            );

            if (result.status == Status::OK) {
                result.value = bytes_read;
            }

            break;
        }

        case SyscallId::ConsoleClear: {
            result.status = console_clear();
            break;
        }

        default: {
            result.status = Status::InvalidArg;
            break;
        }
        }

        if (result.status == Status::OK) {
            trace::log_result(caller_pid, id, result.status);
        }
        else {
            trace::log_error(caller_pid, id, result.status);
        }

        return result;
    }

} // namespace kernel