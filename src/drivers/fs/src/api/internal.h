#pragma once

#include <fs/api.h>
#include <fs/block_device.h>
#include <fs/bitmap.h>
#include <fs/superblock.h>
#include <fs/inode.h>
#include <fs/directory.h>

#include <array>
#include <string>
#include <cstring>
#include <memory>

namespace fs {
    namespace internal {

        // Internal filesystem context
        // Later this will live inside a handle registry
        struct FileSystemContext {
            BlockDevice device;
            Superblock superblock{};
            Bitmap inode_bitmap;
            Bitmap block_bitmap;
        };

        constexpr inode_id_t ROOT_INODE_ID = 0;
        constexpr uint8_t DEFAULT_DIRECTORY_PERMISSIONS = 0x07;

        // Handle conversion helpers
        // When we switch to descriptor table, only these two functions change
        inline FileSystemContext* context_from_handle(fs_handle_t handle) {
            return static_cast<FileSystemContext*>(handle);
        }

        inline fs_handle_t handle_from_context(FileSystemContext* ctx) {
            return static_cast<fs_handle_t>(ctx);
        }

        // Path utilities
        struct PathParts {
            std::string parent_path;
            std::string name;
        };

        bool split_path(const char* path, PathParts& parts);
        bool resolve_path(FileSystemContext& context, const char* path, inode_id_t& result_inode_id);

        // Bitmap configuration
        void configure_bitmaps(FileSystemContext& context, uint32_t total_blocks);

        // Metadata block reservation
        bool reserve_metadata_blocks(FileSystemContext& context);

        // Directory block initialization
        bool initialize_empty_directory_block(FileSystemContext& context, block_id_t block_id);

        // Root inode reader
        bool read_root_inode(FileSystemContext& context, Inode& inode);

        // Inode type conversion
        uint32_t to_public_inode_type(InodeType type);

        // Inode data block helpers
        uint32_t count_inode_data_blocks(const Inode& inode);
        bool release_inode_data_blocks(FileSystemContext& context, const Inode& inode);
        bool is_directory_inode_empty(FileSystemContext& context, const Inode& inode);

    } // namespace internal
} // namespace fs