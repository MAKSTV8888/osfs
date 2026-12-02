#pragma once
#include "types.h"

#include <cstdint>

namespace user::filesystem {

    using handle_t = uint32_t;
    constexpr handle_t INVALID_HANDLE = 0xFFFFFFFFu;

    // Open / close
    USER_API handle_t open(const char* path);
    USER_API Status   close(handle_t handle);

    // Read / write through handle
    USER_API Status read(handle_t handle, void* buffer, uint32_t buffer_size, uint32_t* bytes_read);
    USER_API Status write(handle_t handle, const void* data, uint32_t size);

    // Path-based operations (don't need handles)
    USER_API Status list_dir(const char* path, DirEntry* entries, uint32_t max_entries, uint32_t* count);
    USER_API Status create_dir(const char* path);
    USER_API Status create_file(const char* path);
    USER_API Status remove(const char* path);
    USER_API Status rename(const char* old_path, const char* new_path);

    // Convenience path-based read/write (uses handle internally)
    USER_API Status write_file(const char* path, const void* data, uint32_t size);
    USER_API Status read_file(const char* path, void* buffer, uint32_t buffer_size, uint32_t* bytes_read);

    // Import / export between host and image
    USER_API Status import_file(const char* host_path, const char* image_path);
    USER_API Status export_file(const char* image_path, const char* host_path);


} // namespace user::filesystem