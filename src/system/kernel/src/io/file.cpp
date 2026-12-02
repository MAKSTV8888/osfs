#include <kernel/kernel.h>
#include <kernel/process.h>
#include <kernel/handle.h>
#include <kernel/log.h>

#include <fs/api.h>

#include "../context.h"

#include <mutex>
#include <cstring>

namespace kernel {

    namespace {

        // Checks that kernel is running and FS is mounted
        bool check_fs_ready() {
            if (g_kernel.state != State::Running) {
                return false;
            }

            if (!g_kernel.fs_mounted || g_kernel.fs_handle == fs::INVALID_FS_HANDLE) {
                return false;
            }

            return true;
        }

    } // namespace

    // ==================== HANDLE OPERATIONS ====================

    handle_t open_file(const char* path, AccessLevel level, AccessFlags flags) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (!check_fs_ready() || path == nullptr) {
            return INVALID_HANDLE;
        }

        fs::StatInfo info{};
        if (!fs::stat(g_kernel.fs_handle, path, info)) {
            return INVALID_HANDLE;
        }

        if (info.type != 1) {
            return INVALID_HANDLE;
        }

        handle_t handle = handle_alloc(
            HandleType::File,
            level,
            flags,
            process_current(),
            path
        );

        if (handle != INVALID_HANDLE) {
            handle_set_size(handle, info.size, AccessLevel::Kernel, KERNEL_PID);
        }

        return handle;
    }

    handle_t open_dir(const char* path, AccessLevel level) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (!check_fs_ready() || path == nullptr) {
            return INVALID_HANDLE;
        }

        fs::StatInfo info{};
        if (!fs::stat(g_kernel.fs_handle, path, info)) {
            return INVALID_HANDLE;
        }

        if (info.type != 2) {
            return INVALID_HANDLE;
        }

        return handle_alloc(
            HandleType::Directory,
            level,
            AccessFlags::Read,
            process_current(),
            path
        );
    }

    Status close_handle(handle_t handle, AccessLevel caller_level, pid_t caller_pid) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (g_kernel.state != State::Running) {
            return Status::NotInitialized;
        }

        if (!handle_close(handle, caller_level, caller_pid)) {
            return Status::AccessDenied;
        }

        return Status::OK;
    }

    Status read_handle(
        handle_t handle,
        AccessLevel caller_level,
        pid_t caller_pid,
        void* buffer,
        uint32_t buffer_size,
        uint32_t* bytes_read
    ) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (!check_fs_ready()) {
            return Status::NotInitialized;
        }

        if (buffer == nullptr || bytes_read == nullptr || buffer_size == 0) {
            return Status::InvalidArg;
        }

        *bytes_read = 0;

        if (!handle_can_access(handle, caller_level, caller_pid)) {
            return Status::AccessDenied;
        }

        if (!handle_has_flags(handle, AccessFlags::Read)) {
            return Status::AccessDenied;
        }

        HandleInfo info{};
        if (!handle_get_info(handle, info)) {
            return Status::InvalidHandle;
        }

        if (info.type != HandleType::File) {
            return Status::InvalidArg;
        }

        // fs::read_file reads entire file, we return what fits in buffer
        const int32_t result = fs::read_file(
            g_kernel.fs_handle,
            info.path,
            buffer,
            buffer_size
        );

        if (result < 0) {
            return Status::IOError;
        }

        *bytes_read = static_cast<uint32_t>(result);

        // Update cursor position
        handle_set_cursor(
            handle,
            info.cursor + *bytes_read,
            AccessLevel::Kernel,
            KERNEL_PID
        );

        return Status::OK;
    }

    Status write_handle(
        handle_t handle,
        AccessLevel caller_level,
        pid_t caller_pid,
        const void* data,
        uint32_t size
    ) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (!check_fs_ready()) {
            return Status::NotInitialized;
        }

        if (data == nullptr || size == 0) {
            return Status::InvalidArg;
        }

        if (!handle_can_access(handle, caller_level, caller_pid)) {
            return Status::AccessDenied;
        }

        if (!handle_has_flags(handle, AccessFlags::Write)) {
            return Status::AccessDenied;
        }

        HandleInfo info{};
        if (!handle_get_info(handle, info)) {
            return Status::InvalidHandle;
        }

        if (info.type != HandleType::File) {
            return Status::InvalidArg;
        }

        // fs::write_file replaces entire file content
        if (!fs::write_file(g_kernel.fs_handle, info.path, data, size)) {
            return Status::IOError;
        }

        // Update cursor and size
        handle_set_cursor(
            handle,
            info.cursor + size,
            AccessLevel::Kernel,
            KERNEL_PID
        );

        handle_set_size(
            handle,
            size,
            AccessLevel::Kernel,
            KERNEL_PID
        );

        return Status::OK;
    }

    Status seek_handle(
        handle_t handle,
        AccessLevel caller_level,
        pid_t caller_pid,
        uint32_t position
    ) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (g_kernel.state != State::Running) {
            return Status::NotInitialized;
        }

        if (!handle_can_access(handle, caller_level, caller_pid)) {
            return Status::AccessDenied;
        }

        HandleInfo info{};
        if (!handle_get_info(handle, info)) {
            return Status::InvalidHandle;
        }

        if (info.type != HandleType::File) {
            return Status::InvalidArg;
        }

        if (!handle_set_cursor(handle, position, AccessLevel::Kernel, KERNEL_PID)) {
            return Status::InternalError;
        }

        return Status::OK;
    }

    // ==================== FILESYSTEM MANAGEMENT ====================

    Status create_file(const char* path) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (!check_fs_ready() || path == nullptr) {
            return Status::InvalidArg;
        }

        if (!fs::create_file(g_kernel.fs_handle, path)) {
            return Status::IOError;
        }

        return Status::OK;
    }

    Status create_dir(const char* path) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (!check_fs_ready() || path == nullptr) {
            return Status::InvalidArg;
        }

        if (!fs::mkdir(g_kernel.fs_handle, path)) {
            return Status::IOError;
        }

        return Status::OK;
    }

    Status remove(const char* path) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (!check_fs_ready() || path == nullptr) {
            return Status::InvalidArg;
        }

        if (!fs::rm(g_kernel.fs_handle, path)) {
            return Status::IOError;
        }

        return Status::OK;
    }

    Status rename(const char* old_path, const char* new_path) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (!check_fs_ready()) {
            return Status::NotInitialized;
        }

        if (old_path == nullptr || new_path == nullptr) {
            return Status::InvalidArg;
        }

        if (!fs::rename(g_kernel.fs_handle, old_path, new_path)) {
            return Status::IOError;
        }

        return Status::OK;
    }

    Status list_dir(
        const char* path,
        DirEntryInfo* entries,
        uint32_t max_entries,
        uint32_t* count
    ) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (!check_fs_ready()) {
            return Status::NotInitialized;
        }

        if (path == nullptr || entries == nullptr || count == nullptr || max_entries == 0) {
            return Status::InvalidArg;
        }

        *count = 0;

        fs::DirEntryInfo fs_entries[64]{};
        const uint32_t limit = (max_entries < 64) ? max_entries : 64;

        const int32_t result = fs::ls(g_kernel.fs_handle, path, fs_entries, limit);

        if (result < 0) {
            return Status::IOError;
        }

        const uint32_t entry_count = static_cast<uint32_t>(result);

        for (uint32_t i = 0; i < entry_count; ++i) {
            std::memcpy(entries[i].name, fs_entries[i].name, sizeof(entries[i].name) - 1);
            entries[i].name[sizeof(entries[i].name) - 1] = '\0';
            entries[i].type = fs_entries[i].type;
            entries[i].size = fs_entries[i].size;
        }

        *count = entry_count;
        return Status::OK;
    }

    Status stat_file(const char* path, StatInfo& info) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (!check_fs_ready() || path == nullptr) {
            return Status::InvalidArg;
        }

        fs::StatInfo fs_info{};
        if (!fs::stat(g_kernel.fs_handle, path, fs_info)) {
            return Status::NotFound;
        }

        info.inode_id = fs_info.inode_id;
        info.type = fs_info.type;
        info.size = fs_info.size;
        info.blocks = fs_info.blocks;
        info.created_at = fs_info.created_at;
        info.modified_at = fs_info.modified_at;

        return Status::OK;
    }

    // ==================== HOST TRANSFER ====================

    Status import_file(const char* host_path, const char* image_path) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (!check_fs_ready()) {
            return Status::NotInitialized;
        }

        if (host_path == nullptr || image_path == nullptr) {
            return Status::InvalidArg;
        }

        if (!fs::import_file(g_kernel.fs_handle, host_path, image_path)) {
            return Status::IOError;
        }

        return Status::OK;
    }

    Status export_file(const char* image_path, const char* host_path) {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (!check_fs_ready()) {
            return Status::NotInitialized;
        }

        if (image_path == nullptr || host_path == nullptr) {
            return Status::InvalidArg;
        }

        if (!fs::export_file(g_kernel.fs_handle, image_path, host_path)) {
            return Status::IOError;
        }

        return Status::OK;
    }

} // namespace kernel