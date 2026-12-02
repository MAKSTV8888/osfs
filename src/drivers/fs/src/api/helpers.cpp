#include "internal.h"

namespace fs {
    namespace internal {

        bool split_path(const char* path, PathParts& parts) {
            if (path == nullptr) {
                return false;
            }

            std::string p = path;

            while (!p.empty() && p.back() == '/') {
                p.pop_back();
            }

            if (p.empty() || p == "/") {
                parts.parent_path = "/";
                parts.name.clear();
                return true;
            }

            if (p.front() != '/') {
                p = "/" + p;
            }

            const size_t last_slash = p.rfind('/');
            if (last_slash == std::string::npos) {
                return false;
            }

            if (last_slash == 0) {
                parts.parent_path = "/";
            }
            else {
                parts.parent_path = p.substr(0, last_slash);
            }

            parts.name = p.substr(last_slash + 1);
            return !parts.name.empty();
        }

        bool resolve_path(FileSystemContext& context, const char* path, inode_id_t& result_inode_id) {
            if (path == nullptr) {
                return false;
            }

            std::string p = path;

            while (!p.empty() && p.back() == '/') {
                p.pop_back();
            }

            if (p.empty() || p == "/") {
                result_inode_id = ROOT_INODE_ID;
                return true;
            }

            if (p.front() != '/') {
                p = "/" + p;
            }

            inode_id_t current_inode_id = ROOT_INODE_ID;
            size_t pos = 1;

            while (pos < p.size()) {
                size_t next_slash = p.find('/', pos);
                std::string component;

                if (next_slash == std::string::npos) {
                    component = p.substr(pos);
                    pos = p.size();
                }
                else {
                    component = p.substr(pos, next_slash - pos);
                    pos = next_slash + 1;
                }

                if (component.empty()) {
                    continue;
                }

                Inode current_inode{};
                if (!read_inode(context.device, current_inode_id, current_inode)) {
                    return false;
                }

                if (current_inode.type != InodeType::Directory) {
                    return false;
                }

                const block_id_t dir_block = current_inode.direct[0];
                if (dir_block < DATA_START_BLOCK) {
                    return false;
                }

                std::array<uint8_t, BLOCK_SIZE> block = {};
                if (!context.device.read_block(dir_block, block.data())) {
                    return false;
                }

                const int32_t entry_index = find_directory_entry(block.data(), component.c_str());
                if (entry_index < 0) {
                    return false;
                }

                DirectoryEntry entry{};
                if (!read_directory_entry(block.data(), static_cast<uint32_t>(entry_index), entry)) {
                    return false;
                }

                current_inode_id = entry.inode_id;
            }

            result_inode_id = current_inode_id;
            return true;
        }

        void configure_bitmaps(FileSystemContext& context, uint32_t total_blocks) {
            context.inode_bitmap.configure(
                INODE_BITMAP_BLOCK,
                INODE_BITMAP_BLOCKS,
                MAX_INODES
            );

            context.block_bitmap.configure(
                BLOCK_BITMAP_BLOCK,
                BLOCK_BITMAP_BLOCKS,
                total_blocks
            );
        }

        bool reserve_metadata_blocks(FileSystemContext& context) {
            for (uint32_t block = 0; block < DATA_START_BLOCK; ++block) {
                if (!context.block_bitmap.set(block)) {
                    return false;
                }
            }

            return true;
        }

        bool initialize_empty_directory_block(FileSystemContext& context, block_id_t block_id) {
            std::array<uint8_t, BLOCK_SIZE> block = {};

            for (uint32_t i = 0; i < DIRECTORY_ENTRIES_PER_BLOCK; ++i) {
                DirectoryEntry entry{};
                clear_directory_entry(entry);

                if (!write_directory_entry(block.data(), i, entry)) {
                    return false;
                }
            }

            return context.device.write_block(block_id, block.data());
        }

        bool read_root_inode(FileSystemContext& context, Inode& inode) {
            if (!read_inode(context.device, ROOT_INODE_ID, inode)) {
                return false;
            }

            if (inode.type != InodeType::Directory) {
                return false;
            }

            return true;
        }

        uint32_t to_public_inode_type(InodeType type) {
            switch (type) {
            case InodeType::File:
                return 1;

            case InodeType::Directory:
                return 2;

            case InodeType::Empty:
            default:
                return 0;
            }
        }

        uint32_t count_inode_data_blocks(const Inode& inode) {
            uint32_t count = 0;

            for (uint32_t i = 0; i < DIRECT_BLOCKS; ++i) {
                if (inode.direct[i] >= DATA_START_BLOCK) {
                    ++count;
                }
            }

            if (inode.indirect >= DATA_START_BLOCK) {
                ++count;
            }

            return count;
        }

        bool release_inode_data_blocks(FileSystemContext& context, const Inode& inode) {
            for (uint32_t i = 0; i < DIRECT_BLOCKS; ++i) {
                if (inode.direct[i] >= DATA_START_BLOCK) {
                    if (!context.block_bitmap.release(inode.direct[i])) {
                        return false;
                    }
                }
            }

            if (inode.indirect >= DATA_START_BLOCK) {
                if (!context.block_bitmap.release(inode.indirect)) {
                    return false;
                }
            }

            return true;
        }

        bool is_directory_inode_empty(FileSystemContext& context, const Inode& inode) {
            if (inode.type != InodeType::Directory) {
                return false;
            }

            const block_id_t dir_block = inode.direct[0];
            if (dir_block < DATA_START_BLOCK) {
                return true;
            }

            std::array<uint8_t, BLOCK_SIZE> block = {};
            if (!context.device.read_block(dir_block, block.data())) {
                return false;
            }

            for (uint32_t i = 0; i < DIRECTORY_ENTRIES_PER_BLOCK; ++i) {
                DirectoryEntry entry{};
                if (!read_directory_entry(block.data(), i, entry)) {
                    return false;
                }

                if (is_directory_entry_used(entry)) {
                    return false;
                }
            }

            return true;
        }

    } // namespace internal
} // namespace fs