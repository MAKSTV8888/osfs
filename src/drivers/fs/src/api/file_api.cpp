#include "internal.h"

namespace fs {

    using namespace internal;

    bool create_file(fs_handle_t handle, const char* path) {
        FileSystemContext* ctx = context_from_handle(handle);
        if (ctx == nullptr || path == nullptr) {
            return false;
        }

        PathParts parts{};
        if (!split_path(path, parts)) {
            return false;
        }

        inode_id_t parent_inode_id = ROOT_INODE_ID;
        if (parts.parent_path != "/") {
            if (!resolve_path(*ctx, parts.parent_path.c_str(), parent_inode_id)) {
                return false;
            }
        }

        Inode parent_inode{};
        if (!read_inode(ctx->device, parent_inode_id, parent_inode)) {
            return false;
        }

        if (parent_inode.type != InodeType::Directory) {
            return false;
        }

        const block_id_t parent_block = parent_inode.direct[0];
        if (parent_block < DATA_START_BLOCK) {
            return false;
        }

        std::array<uint8_t, BLOCK_SIZE> block = {};
        if (!ctx->device.read_block(parent_block, block.data())) {
            return false;
        }

        if (find_directory_entry(block.data(), parts.name.c_str()) >= 0) {
            return false;
        }

        const int32_t free_slot = find_free_directory_entry(block.data());
        if (free_slot < 0) {
            return false;
        }

        const int32_t new_inode_id = ctx->inode_bitmap.allocate();
        if (new_inode_id < 0) {
            return false;
        }

        Inode new_inode{};
        if (!initialize_inode(new_inode, InodeType::File, DEFAULT_DIRECTORY_PERMISSIONS)) {
            ctx->inode_bitmap.release(static_cast<uint32_t>(new_inode_id));
            return false;
        }

        if (!write_inode(ctx->device, static_cast<inode_id_t>(new_inode_id), new_inode)) {
            ctx->inode_bitmap.release(static_cast<uint32_t>(new_inode_id));
            return false;
        }

        DirectoryEntry dir_entry{};
        if (!initialize_directory_entry(dir_entry, static_cast<inode_id_t>(new_inode_id), parts.name.c_str())) {
            ctx->inode_bitmap.release(static_cast<uint32_t>(new_inode_id));
            return false;
        }

        if (!write_directory_entry(block.data(), static_cast<uint32_t>(free_slot), dir_entry)) {
            ctx->inode_bitmap.release(static_cast<uint32_t>(new_inode_id));
            return false;
        }

        if (!ctx->device.write_block(parent_block, block.data())) {
            ctx->inode_bitmap.release(static_cast<uint32_t>(new_inode_id));
            return false;
        }

        --ctx->superblock.free_inodes;

        return flush(handle);
    }

    bool write_file(fs_handle_t handle, const char* path, const void* data, uint32_t size) {
        FileSystemContext* ctx = context_from_handle(handle);
        if (ctx == nullptr || path == nullptr) {
            return false;
        }

        if (size > BLOCK_SIZE * DIRECT_BLOCKS) {
            return false;
        }

        inode_id_t file_inode_id = 0;
        if (!resolve_path(*ctx, path, file_inode_id)) {
            return false;
        }

        Inode file_inode{};
        if (!read_inode(ctx->device, file_inode_id, file_inode)) {
            return false;
        }

        if (file_inode.type != InodeType::File) {
            return false;
        }

        const uint32_t blocks_needed = (size == 0) ? 0 : (size + BLOCK_SIZE - 1) / BLOCK_SIZE;

        uint32_t blocks_allocated = 0;
        for (uint32_t i = 0; i < DIRECT_BLOCKS; ++i) {
            if (file_inode.direct[i] >= DATA_START_BLOCK) {
                ++blocks_allocated;
            }
        }

        if (blocks_allocated > blocks_needed) {
            for (uint32_t i = blocks_needed; i < blocks_allocated; ++i) {
                if (file_inode.direct[i] >= DATA_START_BLOCK) {
                    ctx->block_bitmap.release(file_inode.direct[i]);
                    ++ctx->superblock.free_blocks;
                    file_inode.direct[i] = 0;
                }
            }
        }

        if (blocks_needed > blocks_allocated) {
            for (uint32_t i = blocks_allocated; i < blocks_needed; ++i) {
                const int32_t new_block = ctx->block_bitmap.allocate();
                if (new_block < 0) {
                    return false;
                }

                file_inode.direct[i] = static_cast<block_id_t>(new_block);
                --ctx->superblock.free_blocks;
            }
        }

        if (size > 0 && data != nullptr) {
            const uint8_t* src = static_cast<const uint8_t*>(data);
            uint32_t remaining = size;

            for (uint32_t i = 0; i < blocks_needed; ++i) {
                std::array<uint8_t, BLOCK_SIZE> data_block = {};

                const uint32_t chunk = (remaining > BLOCK_SIZE) ? BLOCK_SIZE : remaining;
                std::memcpy(data_block.data(), src, chunk);

                if (!ctx->device.write_block(file_inode.direct[i], data_block.data())) {
                    return false;
                }

                src += chunk;
                remaining -= chunk;
            }
        }

        file_inode.size = size;

        if (!write_inode(ctx->device, file_inode_id, file_inode)) {
            return false;
        }

        return flush(handle);
    }

    int32_t read_file(fs_handle_t handle, const char* path, void* buffer, uint32_t buffer_size) {
        FileSystemContext* ctx = context_from_handle(handle);
        if (ctx == nullptr || path == nullptr || buffer == nullptr) {
            return -1;
        }

        inode_id_t file_inode_id = 0;
        if (!resolve_path(*ctx, path, file_inode_id)) {
            return -1;
        }

        Inode file_inode{};
        if (!read_inode(ctx->device, file_inode_id, file_inode)) {
            return -1;
        }

        if (file_inode.type != InodeType::File) {
            return -1;
        }

        const uint32_t file_size = file_inode.size;
        if (file_size > buffer_size) {
            return -1;
        }

        const uint32_t blocks_to_read = (file_size + BLOCK_SIZE - 1) / BLOCK_SIZE;

        uint8_t* dst = static_cast<uint8_t*>(buffer);
        uint32_t remaining = file_size;

        for (uint32_t i = 0; i < blocks_to_read; ++i) {
            if (file_inode.direct[i] < DATA_START_BLOCK) {
                return -1;
            }

            std::array<uint8_t, BLOCK_SIZE> data_block = {};
            if (!ctx->device.read_block(file_inode.direct[i], data_block.data())) {
                return -1;
            }

            const uint32_t chunk = (remaining > BLOCK_SIZE) ? BLOCK_SIZE : remaining;
            std::memcpy(dst, data_block.data(), chunk);

            dst += chunk;
            remaining -= chunk;
        }

        return static_cast<int32_t>(file_size);
    }

} // namespace fs