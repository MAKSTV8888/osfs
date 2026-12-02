#include "internal.h"

namespace fs {

    using namespace internal;

    bool stat(fs_handle_t handle, const char* path, StatInfo& info) {
        FileSystemContext* ctx = context_from_handle(handle);
        if (ctx == nullptr || path == nullptr) {
            return false;
        }

        inode_id_t inode_id = 0;
        if (!resolve_path(*ctx, path, inode_id)) {
            return false;
        }

        Inode inode{};
        if (!read_inode(ctx->device, inode_id, inode)) {
            return false;
        }

        if (inode.type == InodeType::Empty) {
            return false;
        }

        uint32_t block_count = 0;
        for (uint32_t i = 0; i < DIRECT_BLOCKS; ++i) {
            if (inode.direct[i] >= DATA_START_BLOCK) {
                ++block_count;
            }
        }

        info.inode_id = inode_id;
        info.type = to_public_inode_type(inode.type);
        info.size = inode.size;
        info.blocks = block_count;
        info.created_at = inode.created_at;
        info.modified_at = inode.modified_at;

        // v2 — permissions / owner / group (defaults for now)
        info.permissions = 0;
        info.owner_uid = 0;
        info.group_gid = 0;

        return true;
    }

} // namespace fs