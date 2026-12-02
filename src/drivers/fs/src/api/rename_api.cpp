#include "internal.h"

namespace fs {

    using namespace internal;

    bool rename(fs_handle_t handle, const char* old_path, const char* new_path) {
        FileSystemContext* ctx = context_from_handle(handle);
        if (ctx == nullptr || old_path == nullptr || new_path == nullptr) {
            return false;
        }

        // Split old path
        PathParts old_parts{};
        if (!split_path(old_path, old_parts)) {
            return false;
        }

        // Split new path
        PathParts new_parts{};
        if (!split_path(new_path, new_parts)) {
            return false;
        }

        // Resolve old parent
        inode_id_t old_parent_id = ROOT_INODE_ID;
        if (old_parts.parent_path != "/") {
            if (!resolve_path(*ctx, old_parts.parent_path.c_str(), old_parent_id)) {
                return false;
            }
        }

        Inode old_parent_inode{};
        if (!read_inode(ctx->device, old_parent_id, old_parent_inode)) {
            return false;
        }

        if (old_parent_inode.type != InodeType::Directory) {
            return false;
        }

        const block_id_t old_parent_block = old_parent_inode.direct[0];
        if (old_parent_block < DATA_START_BLOCK) {
            return false;
        }

        // Read old parent directory block
        std::array<uint8_t, BLOCK_SIZE> old_block = {};
        if (!ctx->device.read_block(old_parent_block, old_block.data())) {
            return false;
        }

        // Find old entry
        const int32_t old_entry_index = find_directory_entry(old_block.data(), old_parts.name.c_str());
        if (old_entry_index < 0) {
            return false;
        }

        DirectoryEntry old_entry{};
        if (!read_directory_entry(old_block.data(), static_cast<uint32_t>(old_entry_index), old_entry)) {
            return false;
        }

        const inode_id_t target_inode_id = old_entry.inode_id;

        // Resolve new parent
        inode_id_t new_parent_id = ROOT_INODE_ID;
        if (new_parts.parent_path != "/") {
            if (!resolve_path(*ctx, new_parts.parent_path.c_str(), new_parent_id)) {
                return false;
            }
        }

        Inode new_parent_inode{};
        if (!read_inode(ctx->device, new_parent_id, new_parent_inode)) {
            return false;
        }

        if (new_parent_inode.type != InodeType::Directory) {
            return false;
        }

        const block_id_t new_parent_block = new_parent_inode.direct[0];
        if (new_parent_block < DATA_START_BLOCK) {
            return false;
        }

        // Same parent directory — simple rename
        bool same_parent = (old_parent_id == new_parent_id);

        if (same_parent) {
            // Check new name doesn't already exist
            if (find_directory_entry(old_block.data(), new_parts.name.c_str()) >= 0) {
                return false;
            }

            // Clear old entry
            DirectoryEntry empty{};
            clear_directory_entry(empty);
            if (!write_directory_entry(old_block.data(), static_cast<uint32_t>(old_entry_index), empty)) {
                return false;
            }

            // Find free slot (could be the one we just cleared)
            const int32_t free_slot = find_free_directory_entry(old_block.data());
            if (free_slot < 0) {
                return false;
            }

            // Write new entry
            DirectoryEntry new_entry{};
            if (!initialize_directory_entry(new_entry, target_inode_id, new_parts.name.c_str())) {
                return false;
            }

            if (!write_directory_entry(old_block.data(), static_cast<uint32_t>(free_slot), new_entry)) {
                return false;
            }

            if (!ctx->device.write_block(old_parent_block, old_block.data())) {
                return false;
            }
        }
        else {
            // Different parent — move between directories

            // Read new parent block
            std::array<uint8_t, BLOCK_SIZE> new_block = {};
            if (!ctx->device.read_block(new_parent_block, new_block.data())) {
                return false;
            }

            // Check new name doesn't exist in new parent
            if (find_directory_entry(new_block.data(), new_parts.name.c_str()) >= 0) {
                return false;
            }

            // Find free slot in new parent
            const int32_t free_slot = find_free_directory_entry(new_block.data());
            if (free_slot < 0) {
                return false;
            }

            // Add entry to new parent
            DirectoryEntry new_entry{};
            if (!initialize_directory_entry(new_entry, target_inode_id, new_parts.name.c_str())) {
                return false;
            }

            if (!write_directory_entry(new_block.data(), static_cast<uint32_t>(free_slot), new_entry)) {
                return false;
            }

            if (!ctx->device.write_block(new_parent_block, new_block.data())) {
                return false;
            }

            // Remove entry from old parent
            DirectoryEntry empty{};
            clear_directory_entry(empty);
            if (!write_directory_entry(old_block.data(), static_cast<uint32_t>(old_entry_index), empty)) {
                return false;
            }

            if (!ctx->device.write_block(old_parent_block, old_block.data())) {
                return false;
            }
        }

        return flush(handle);
    }

} // namespace fs