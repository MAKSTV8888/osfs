#include "internal.h"

namespace fs {

    using namespace internal;

    fs_handle_t format(const char* image_path, uint32_t total_blocks, const char* volume_label) {
        if (image_path == nullptr) {
            return INVALID_FS_HANDLE;
        }

        if (total_blocks == 0 || total_blocks > MAX_BLOCKS) {
            return INVALID_FS_HANDLE;
        }

        std::unique_ptr<FileSystemContext> context = std::make_unique<FileSystemContext>();

        const uint64_t size_bytes = static_cast<uint64_t>(total_blocks) * BLOCK_SIZE;
        if (!context->device.create(image_path, size_bytes)) {
            return INVALID_FS_HANDLE;
        }

        if (context->device.get_total_blocks() != total_blocks) {
            return INVALID_FS_HANDLE;
        }

        if (!initialize_superblock(context->superblock, total_blocks, volume_label)) {
            return INVALID_FS_HANDLE;
        }

        configure_bitmaps(*context, total_blocks);

        context->inode_bitmap.reset();
        context->block_bitmap.reset();

        if (!reserve_metadata_blocks(*context)) {
            return INVALID_FS_HANDLE;
        }

        // Initialize root inode
        Inode root_inode{};
        if (!initialize_inode(root_inode, InodeType::Directory, DEFAULT_DIRECTORY_PERMISSIONS)) {
            return INVALID_FS_HANDLE;
        }

        if (!context->inode_bitmap.set(ROOT_INODE_ID)) {
            return INVALID_FS_HANDLE;
        }

        const int32_t allocated_block = context->block_bitmap.allocate();
        if (allocated_block < 0) {
            return INVALID_FS_HANDLE;
        }

        const block_id_t root_block = static_cast<block_id_t>(allocated_block);
        if (root_block < DATA_START_BLOCK) {
            return INVALID_FS_HANDLE;
        }

        if (!initialize_empty_directory_block(*context, root_block)) {
            return INVALID_FS_HANDLE;
        }

        root_inode.direct[0] = root_block;
        root_inode.size = 0;

        if (!write_inode(context->device, ROOT_INODE_ID, root_inode)) {
            return INVALID_FS_HANDLE;
        }

        --context->superblock.free_blocks;
        context->superblock.free_inodes = MAX_INODES - 1;

        if (!context->inode_bitmap.flush(context->device)) {
            return INVALID_FS_HANDLE;
        }

        if (!context->block_bitmap.flush(context->device)) {
            return INVALID_FS_HANDLE;
        }

        if (!write_superblock(context->device, context->superblock)) {
            return INVALID_FS_HANDLE;
        }

        return handle_from_context(context.release());
    }

    fs_handle_t open(const char* image_path) {
        if (image_path == nullptr) {
            return INVALID_FS_HANDLE;
        }

        std::unique_ptr<FileSystemContext> context = std::make_unique<FileSystemContext>();

        if (!context->device.open(image_path)) {
            return INVALID_FS_HANDLE;
        }

        if (!read_superblock(context->device, context->superblock)) {
            return INVALID_FS_HANDLE;
        }

        if (!validate_superblock(context->superblock)) {
            return INVALID_FS_HANDLE;
        }

        if (context->superblock.total_blocks != context->device.get_total_blocks()) {
            return INVALID_FS_HANDLE;
        }

        configure_bitmaps(*context, context->superblock.total_blocks);

        if (!context->inode_bitmap.load(context->device)) {
            return INVALID_FS_HANDLE;
        }

        if (!context->block_bitmap.load(context->device)) {
            return INVALID_FS_HANDLE;
        }

        return handle_from_context(context.release());
    }

    void close(fs_handle_t handle) {
        FileSystemContext* ctx = context_from_handle(handle);
        if (ctx == nullptr) {
            return;
        }

        flush(handle);
        delete ctx;
    }

    bool flush(fs_handle_t handle) {
        FileSystemContext* ctx = context_from_handle(handle);
        if (ctx == nullptr) {
            return false;
        }

        if (!ctx->device.is_open()) {
            return false;
        }

        if (!ctx->inode_bitmap.flush(ctx->device)) {
            return false;
        }

        if (!ctx->block_bitmap.flush(ctx->device)) {
            return false;
        }

        if (!write_superblock(ctx->device, ctx->superblock)) {
            return false;
        }

        return true;
    }

    bool get_info(fs_handle_t handle, FSInfo& info) {
        FileSystemContext* ctx = context_from_handle(handle);
        if (ctx == nullptr) {
            return false;
        }

        const Superblock& sb = ctx->superblock;

        info.version = sb.version;
        info.total_blocks = sb.total_blocks;
        info.free_blocks = sb.free_blocks;
        info.total_inodes = sb.total_inodes;
        info.free_inodes = sb.free_inodes;
        info.block_size = sb.block_size;
        info.inode_table_block = sb.inode_table_block;
        info.data_start_block = sb.data_start_block;

        std::memcpy(info.volume_label, sb.volume_label, sizeof(info.volume_label));
        return true;
    }

} // namespace fs