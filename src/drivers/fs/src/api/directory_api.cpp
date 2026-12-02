#include "internal.h"

namespace fs {

    using namespace internal;

    bool mkdir(fs_handle_t handle, const char* path) {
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

        const int32_t new_block_id = ctx->block_bitmap.allocate();
        if (new_block_id < 0) {
            ctx->inode_bitmap.release(static_cast<uint32_t>(new_inode_id));
            return false;
        }

        Inode new_inode{};
        if (!initialize_inode(new_inode, InodeType::Directory, DEFAULT_DIRECTORY_PERMISSIONS)) {
            ctx->inode_bitmap.release(static_cast<uint32_t>(new_inode_id));
            ctx->block_bitmap.release(static_cast<uint32_t>(new_block_id));
            return false;
        }

        new_inode.direct[0] = static_cast<block_id_t>(new_block_id);

        if (!initialize_empty_directory_block(*ctx, static_cast<block_id_t>(new_block_id))) {
            ctx->inode_bitmap.release(static_cast<uint32_t>(new_inode_id));
            ctx->block_bitmap.release(static_cast<uint32_t>(new_block_id));
            return false;
        }

        if (!write_inode(ctx->device, static_cast<inode_id_t>(new_inode_id), new_inode)) {
            ctx->inode_bitmap.release(static_cast<uint32_t>(new_inode_id));
            ctx->block_bitmap.release(static_cast<uint32_t>(new_block_id));
            return false;
        }

        DirectoryEntry dir_entry{};
        if (!initialize_directory_entry(dir_entry, static_cast<inode_id_t>(new_inode_id), parts.name.c_str())) {
            ctx->inode_bitmap.release(static_cast<uint32_t>(new_inode_id));
            ctx->block_bitmap.release(static_cast<uint32_t>(new_block_id));
            return false;
        }

        if (!write_directory_entry(block.data(), static_cast<uint32_t>(free_slot), dir_entry)) {
            ctx->inode_bitmap.release(static_cast<uint32_t>(new_inode_id));
            ctx->block_bitmap.release(static_cast<uint32_t>(new_block_id));
            return false;
        }

        if (!ctx->device.write_block(parent_block, block.data())) {
            ctx->inode_bitmap.release(static_cast<uint32_t>(new_inode_id));
            ctx->block_bitmap.release(static_cast<uint32_t>(new_block_id));
            return false;
        }

        --ctx->superblock.free_inodes;
        --ctx->superblock.free_blocks;

        return flush(handle);
    }

    int32_t ls(fs_handle_t handle, const char* path, DirEntryInfo* entries, uint32_t max_entries) {
        FileSystemContext* ctx = context_from_handle(handle);
        if (ctx == nullptr || entries == nullptr || path == nullptr) {
            return -1;
        }

        inode_id_t dir_inode_id = ROOT_INODE_ID;
        if (!resolve_path(*ctx, path, dir_inode_id)) {
            return -1;
        }

        Inode dir_inode{};
        if (!read_inode(ctx->device, dir_inode_id, dir_inode)) {
            return -1;
        }

        if (dir_inode.type != InodeType::Directory) {
            return -1;
        }

        const block_id_t dir_block = dir_inode.direct[0];
        if (dir_block < DATA_START_BLOCK) {
            return -1;
        }

        std::array<uint8_t, BLOCK_SIZE> block = {};
        if (!ctx->device.read_block(dir_block, block.data())) {
            return -1;
        }

        uint32_t count = 0;

        for (uint32_t i = 0; i < DIRECTORY_ENTRIES_PER_BLOCK; ++i) {
            DirectoryEntry dir_entry{};
            if (!read_directory_entry(block.data(), i, dir_entry)) {
                return -1;
            }

            if (!is_directory_entry_used(dir_entry)) {
                continue;
            }

            if (count >= max_entries) {
                break;
            }

            Inode child_inode{};
            if (!read_inode(ctx->device, dir_entry.inode_id, child_inode)) {
                return -1;
            }

            DirEntryInfo info{};
            std::memcpy(info.name, dir_entry.name, sizeof(info.name));
            info.inode_id = dir_entry.inode_id;
            info.type = to_public_inode_type(child_inode.type);
            info.size = child_inode.size;

            entries[count] = info;
            ++count;
        }

        return static_cast<int32_t>(count);
    }

    bool rm(fs_handle_t handle, const char* path) {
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

        const int32_t entry_index = find_directory_entry(block.data(), parts.name.c_str());
        if (entry_index < 0) {
            return false;
        }

        DirectoryEntry dir_entry{};
        if (!read_directory_entry(block.data(), static_cast<uint32_t>(entry_index), dir_entry)) {
            return false;
        }

        const inode_id_t target_inode_id = dir_entry.inode_id;
        if (target_inode_id == ROOT_INODE_ID || target_inode_id >= MAX_INODES) {
            return false;
        }

        Inode target_inode{};
        if (!read_inode(ctx->device, target_inode_id, target_inode)) {
            return false;
        }

        if (target_inode.type == InodeType::Empty) {
            return false;
        }

        if (target_inode.type == InodeType::Directory) {
            if (!is_directory_inode_empty(*ctx, target_inode)) {
                return false;
            }
        }

        const uint32_t freed_blocks = count_inode_data_blocks(target_inode);

        DirectoryEntry empty_entry{};
        clear_directory_entry(empty_entry);

        if (!write_directory_entry(block.data(), static_cast<uint32_t>(entry_index), empty_entry)) {
            return false;
        }

        if (!ctx->device.write_block(parent_block, block.data())) {
            return false;
        }

        Inode empty_inode{};
        clear_inode(empty_inode);

        if (!write_inode(ctx->device, target_inode_id, empty_inode)) {
            return false;
        }

        if (!release_inode_data_blocks(*ctx, target_inode)) {
            return false;
        }

        if (!ctx->inode_bitmap.release(target_inode_id)) {
            return false;
        }

        ++ctx->superblock.free_inodes;
        ctx->superblock.free_blocks += freed_blocks;

        return flush(handle);
    }

} // namespace fs