#include <kernel/trace.h>

#include <cstdio>
#include <cstring>
#include <mutex>

namespace kernel::trace {

    namespace {

        // Ring buffer for trace entries
        TraceEntry g_entries[MAX_TRACE_ENTRIES]{};
        std::mutex g_trace_mutex;
        uint32_t   g_write_pos = 0;
        uint32_t   g_count = 0;

        const char* syscall_name(SyscallId id) {
            switch (id) {
            case SyscallId::OpenFile:        return "OpenFile";
            case SyscallId::CloseHandle:     return "CloseHandle";
            case SyscallId::ReadHandle:      return "ReadHandle";
            case SyscallId::WriteHandle:     return "WriteHandle";
            case SyscallId::CreateFile:      return "CreateFile";
            case SyscallId::CreateDir:       return "CreateDir";
            case SyscallId::Remove:          return "Remove";
            case SyscallId::Rename:          return "Rename";
            case SyscallId::ListDir:         return "ListDir";
            case SyscallId::SeekHandle:      return "SeekHandle";
            case SyscallId::StatFile:        return "StatFile";
            case SyscallId::GetPid:          return "GetPid";
            case SyscallId::Exit:            return "Exit";
            case SyscallId::CreateProcess:   return "CreateProcess";
            case SyscallId::StartProcess:    return "StartProcess";
            case SyscallId::WaitProcess:     return "WaitProcess";
            case SyscallId::TerminateProcess:return "TerminateProcess";
            case SyscallId::GetProcessInfo:  return "GetProcessInfo";
            case SyscallId::GetInfo:         return "GetInfo";
            case SyscallId::AllocPages:      return "AllocPages";
            case SyscallId::FreePages:       return "FreePages";
            case SyscallId::ReadMemory:      return "ReadMemory";
            case SyscallId::WriteMemory:     return "WriteMemory";
            case SyscallId::ConsoleWrite:    return "ConsoleWrite";
            case SyscallId::ConsoleWriteLn:  return "ConsoleWriteLn";
            case SyscallId::ConsoleRead:     return "ConsoleRead";
            case SyscallId::ConsoleClear:    return "ConsoleClear";
            case SyscallId::ImportFile:      return "ImportFile";
            case SyscallId::ExportFile:      return "ExportFile";
            default:                         return "Unknown";
            }
        }

        const char* status_name(Status s) {
            switch (s) {
            case Status::OK:             return "OK";
            case Status::NotInitialized: return "NotInitialized";
            case Status::AlreadyRunning: return "AlreadyRunning";
            case Status::DiskNotFound:   return "DiskNotFound";
            case Status::DiskCorrupted:  return "DiskCorrupted";
            case Status::OutOfMemory:    return "OutOfMemory";
            case Status::InvalidHandle:  return "InvalidHandle";
            case Status::AccessDenied:   return "AccessDenied";
            case Status::NotFound:       return "NotFound";
            case Status::AlreadyExists:  return "AlreadyExists";
            case Status::InvalidArg:     return "InvalidArg";
            case Status::IOError:        return "IOError";
            case Status::InternalError:  return "InternalError";
            default:                     return "Unknown";
            }
        }

        // Adds an entry to the ring buffer
        // Must be called with g_trace_mutex held
        void add_entry_unlocked(pid_t pid, SyscallId id, Status status, bool is_error) {
            g_entries[g_write_pos].in_use = true;
            g_entries[g_write_pos].pid = pid;
            g_entries[g_write_pos].syscall_id = id;
            g_entries[g_write_pos].status = status;

            g_write_pos = (g_write_pos + 1) % MAX_TRACE_ENTRIES;

            if (g_count < MAX_TRACE_ENTRIES) {
                ++g_count;
            }
        }

    } // namespace

    void init() {
        std::lock_guard<std::mutex> lock(g_trace_mutex);

        for (uint32_t i = 0; i < MAX_TRACE_ENTRIES; ++i) {
            g_entries[i] = {};
        }

        g_write_pos = 0;
        g_count = 0;
    }

    void log_call(pid_t pid, SyscallId id) {
        std::lock_guard<std::mutex> lock(g_trace_mutex);
        add_entry_unlocked(pid, id, Status::OK, false);
    }

    void log_result(pid_t pid, SyscallId id, Status status) {
        std::lock_guard<std::mutex> lock(g_trace_mutex);
        add_entry_unlocked(pid, id, status, false);
    }

    void log_error(pid_t pid, SyscallId id, Status status) {
        std::lock_guard<std::mutex> lock(g_trace_mutex);
        add_entry_unlocked(pid, id, status, true);
    }

    uint32_t get_trace_count() {
        std::lock_guard<std::mutex> lock(g_trace_mutex);
        return g_count;
    }

    bool get_trace_entry(uint32_t index, char* buffer, uint32_t buffer_size) {
        std::lock_guard<std::mutex> lock(g_trace_mutex);

        if (index >= g_count || buffer == nullptr || buffer_size == 0) {
            return false;
        }

        // Calculate real index in the ring buffer
        uint32_t start = 0;
        if (g_count >= MAX_TRACE_ENTRIES) {
            start = g_write_pos;
        }

        const uint32_t real_index = (start + index) % MAX_TRACE_ENTRIES;
        const TraceEntry& entry = g_entries[real_index];

        if (!entry.in_use) {
            return false;
        }

        std::snprintf(
            buffer,
            buffer_size,
            "[pid=%u] %s -> %s",
            entry.pid,
            syscall_name(entry.syscall_id),
            status_name(entry.status)
        );

        return true;
    }

    bool get_trace_entry_raw(uint32_t index, TraceEntry& out_entry) {
        std::lock_guard<std::mutex> lock(g_trace_mutex);

        if (index >= g_count) {
            return false;
        }

        uint32_t start = 0;
        if (g_count >= MAX_TRACE_ENTRIES) {
            start = g_write_pos;
        }

        const uint32_t real_index = (start + index) % MAX_TRACE_ENTRIES;
        const TraceEntry& entry = g_entries[real_index];

        if (!entry.in_use) {
            return false;
        }

        out_entry = entry;
        return true;
    }

    void clear() {
        std::lock_guard<std::mutex> lock(g_trace_mutex);

        for (uint32_t i = 0; i < MAX_TRACE_ENTRIES; ++i) {
            g_entries[i] = {};
        }

        g_write_pos = 0;
        g_count = 0;
    }

} // namespace kernel::trace