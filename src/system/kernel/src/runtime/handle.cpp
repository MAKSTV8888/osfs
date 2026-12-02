#include <kernel/handle.h>

#include <cstring>
#include <mutex>

namespace kernel {

    namespace {

        HandleEntry g_handles[MAX_HANDLES]{};
        std::mutex  g_handle_mutex;

        // Copies a path string safely into a fixed-size buffer
        void copy_path(char* dest, const char* src, size_t dest_size) {
            size_t len = 0;

            while (len < dest_size - 1 && src[len] != '\0') {
                ++len;
            }

            std::memcpy(dest, src, len);
            dest[len] = '\0';
        }

        // Resets a handle entry to its default empty state
        void reset_entry(HandleEntry& entry) {
            entry.in_use = false;
            entry.type = HandleType::None;
            entry.level = AccessLevel::User;
            entry.flags = AccessFlags::None;
            entry.owner_pid = 0;
            entry.cursor = 0;
            entry.size = 0;
            entry.path[0] = '\0';
        }

        // Returns a pointer to a handle entry without acquiring the mutex
        // Must be called with g_handle_mutex held
        HandleEntry* get_unlocked(handle_t handle) {
            if (handle >= MAX_HANDLES) {
                return nullptr;
            }

            if (!g_handles[handle].in_use) {
                return nullptr;
            }

            return &g_handles[handle];
        }

        // Checks access without acquiring the mutex
        // Must be called with g_handle_mutex held
        bool can_access_unlocked(handle_t handle, AccessLevel caller_level, pid_t caller_pid) {
            const HandleEntry* entry = get_unlocked(handle);

            if (entry == nullptr) {
                return false;
            }

            // Kernel bypasses all access checks
            if (caller_level == AccessLevel::Kernel) {
                return true;
            }

            // Caller must have at least the same privilege level as the handle
            if (static_cast<uint32_t>(caller_level) < static_cast<uint32_t>(entry->level)) {
                return false;
            }

            // Only the owner can access the handle at user level
            if (entry->owner_pid != caller_pid) {
                if (caller_level != AccessLevel::System) {
                    return false;
                }
            }

            return true;
        }

    } // namespace

    void handle_table_init() {
        std::lock_guard<std::mutex> lock(g_handle_mutex);

        for (uint32_t i = 0; i < MAX_HANDLES; ++i) {
            reset_entry(g_handles[i]);
        }
    }

    handle_t handle_alloc(
        HandleType type,
        AccessLevel level,
        AccessFlags flags,
        pid_t owner,
        const char* path
    ) {
        std::lock_guard<std::mutex> lock(g_handle_mutex);

        if (type == HandleType::None) {
            return INVALID_HANDLE;
        }

        if (path == nullptr) {
            return INVALID_HANDLE;
        }

        for (uint32_t i = 0; i < MAX_HANDLES; ++i) {
            if (!g_handles[i].in_use) {
                g_handles[i].in_use = true;
                g_handles[i].type = type;
                g_handles[i].level = level;
                g_handles[i].flags = flags;
                g_handles[i].owner_pid = owner;
                g_handles[i].cursor = 0;
                g_handles[i].size = 0;

                copy_path(g_handles[i].path, path, sizeof(g_handles[i].path));

                return static_cast<handle_t>(i);
            }
        }

        return INVALID_HANDLE;
    }

    bool handle_close(handle_t handle, AccessLevel caller_level, pid_t caller_pid) {
        std::lock_guard<std::mutex> lock(g_handle_mutex);

        if (!can_access_unlocked(handle, caller_level, caller_pid)) {
            return false;
        }

        reset_entry(g_handles[handle]);
        return true;
    }

    uint32_t handle_close_all_for_pid(pid_t pid) {
        std::lock_guard<std::mutex> lock(g_handle_mutex);

        uint32_t closed = 0;

        for (uint32_t i = 0; i < MAX_HANDLES; ++i) {
            if (g_handles[i].in_use && g_handles[i].owner_pid == pid) {
                reset_entry(g_handles[i]);
                ++closed;
            }
        }

        return closed;
    }

    bool handle_get_info(handle_t handle, HandleInfo& out_info) {
        std::lock_guard<std::mutex> lock(g_handle_mutex);

        const HandleEntry* entry = get_unlocked(handle);

        if (entry == nullptr) {
            return false;
        }

        out_info.type = entry->type;
        out_info.level = entry->level;
        out_info.flags = entry->flags;
        out_info.owner_pid = entry->owner_pid;
        out_info.cursor = entry->cursor;
        out_info.size = entry->size;

        copy_path(out_info.path, entry->path, sizeof(out_info.path));

        return true;
    }

    bool handle_can_access(handle_t handle, AccessLevel caller_level, pid_t caller_pid) {
        std::lock_guard<std::mutex> lock(g_handle_mutex);
        return can_access_unlocked(handle, caller_level, caller_pid);
    }

    bool handle_has_flags(handle_t handle, AccessFlags required) {
        std::lock_guard<std::mutex> lock(g_handle_mutex);

        const HandleEntry* entry = get_unlocked(handle);

        if (entry == nullptr) {
            return false;
        }

        // Check that all required bits are set in entry flags
        const uint32_t required_bits = static_cast<uint32_t>(required);
        const uint32_t entry_bits = static_cast<uint32_t>(entry->flags);

        return (entry_bits & required_bits) == required_bits;
    }

    bool handle_set_cursor(
        handle_t handle,
        uint32_t new_cursor,
        AccessLevel caller_level,
        pid_t caller_pid
    ) {
        std::lock_guard<std::mutex> lock(g_handle_mutex);

        if (!can_access_unlocked(handle, caller_level, caller_pid)) {
            return false;
        }

        HandleEntry* entry = get_unlocked(handle);

        if (entry == nullptr) {
            return false;
        }

        entry->cursor = new_cursor;
        return true;
    }

    bool handle_set_size(
        handle_t handle,
        uint32_t new_size,
        AccessLevel caller_level,
        pid_t caller_pid
    ) {
        std::lock_guard<std::mutex> lock(g_handle_mutex);

        if (!can_access_unlocked(handle, caller_level, caller_pid)) {
            return false;
        }

        HandleEntry* entry = get_unlocked(handle);

        if (entry == nullptr) {
            return false;
        }

        entry->size = new_size;
        return true;
    }

} // namespace kernel