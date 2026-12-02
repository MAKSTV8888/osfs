#pragma once

#include "types.h"

#ifdef FS_EXPORTS
#define FS_API __declspec(dllexport)
#else
#define FS_API __declspec(dllimport)
#endif

namespace fs {

    // Opaque handle to a mounted filesystem image
    typedef void* fs_handle_t;

    // Invalid filesystem handle
    constexpr fs_handle_t INVALID_FS_HANDLE = nullptr;

    // Filesystem metadata
    struct FSInfo {
        uint32_t version;
        uint32_t total_blocks;
        uint32_t free_blocks;
        uint32_t total_inodes;
        uint32_t free_inodes;
        uint32_t block_size;
        uint32_t inode_table_block;
        uint32_t data_start_block;
        char volume_label[32];
    };

    static_assert(sizeof(FSInfo) == 64, "FSInfo size must be 64 bytes");

    // Directory entry information
    struct DirEntryInfo {
        char name[MAX_FILENAME + 1];
        uint32_t inode_id;
        uint32_t type;
        uint32_t size;
    };

    // File/directory metadata
    struct StatInfo {
        uint32_t inode_id;
        uint32_t type;
        uint32_t size;
        uint32_t blocks;
        uint64_t created_at;
        uint64_t modified_at;
        uint32_t permissions;
        uint32_t owner_uid;
        uint32_t group_gid;
    };

    // ==================== IMAGE MANAGEMENT ====================

    // Creates and formats a new filesystem image
    FS_API fs_handle_t format(const char* image_path, uint32_t total_blocks, const char* volume_label);

    // Opens an existing filesystem image
    FS_API fs_handle_t open(const char* image_path);

    // Closes a mounted filesystem image
    FS_API void close(fs_handle_t handle);

    // Flushes pending writes to disk
    FS_API bool flush(fs_handle_t handle);

    // Retrieves filesystem metadata
    FS_API bool get_info(fs_handle_t handle, FSInfo& info);

    // ==================== DIRECTORY OPERATIONS ====================

    // Creates a directory at the given path
    FS_API bool mkdir(fs_handle_t handle, const char* path);

    // Lists entries in a directory
    FS_API int32_t ls(fs_handle_t handle, const char* path, DirEntryInfo* entries, uint32_t max_entries);

    // Removes a file or empty directory
    FS_API bool rm(fs_handle_t handle, const char* path);

    // ==================== FILE OPERATIONS ====================

    // Creates an empty file at the given path
    FS_API bool create_file(fs_handle_t handle, const char* path);

    // Writes data to a file (replaces entire content)
    FS_API bool write_file(fs_handle_t handle, const char* path, const void* data, uint32_t size);

    // Reads entire file content into buffer
    FS_API int32_t read_file(fs_handle_t handle, const char* path, void* buffer, uint32_t buffer_size);

    // ==================== METADATA ====================

    // Retrieves metadata about a file or directory
    FS_API bool stat(fs_handle_t handle, const char* path, StatInfo& info);

    // ==================== HOST TRANSFER ====================

    // Imports a file from the host filesystem into the image
    FS_API bool import_file(fs_handle_t handle, const char* host_path, const char* image_path);

    // Exports a file from the image to the host filesystem
    FS_API bool export_file(fs_handle_t handle, const char* image_path, const char* host_path);

    // ==================== FILE MANAGEMENT ====================

    // Renames or moves a file or directory
    FS_API bool rename(fs_handle_t handle, const char* old_path, const char* new_path);

} // namespace fs