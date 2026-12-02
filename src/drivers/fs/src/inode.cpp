#include <fs/inode.h>
#include <fs/block_device.h>

#include <array>
#include <cstring>
#include <ctime>

namespace fs {

    namespace {

        bool is_valid_inode_id(inode_id_t inode_id) {
            return inode_id < MAX_INODES;
        }

        block_id_t get_inode_block_id(inode_id_t inode_id) {
            return INODE_TABLE_BLOCK + (inode_id / INODES_PER_BLOCK);
        }

        uint32_t get_inode_offset_in_block(inode_id_t inode_id) {
            return (inode_id % INODES_PER_BLOCK) * INODE_SIZE;
        }

    } // namespace

    void clear_inode(Inode& inode) {
        std::memset(&inode, 0, sizeof(Inode));
        inode.type = InodeType::Empty;

        inode.owner_uid = 0;
        inode.group_gid = 0;
    }

    bool initialize_inode(Inode& inode, InodeType type, uint8_t permissions) {
        if (type == InodeType::Empty) {
            return false;
        }

        clear_inode(inode);

        inode.type = type;
        inode.permissions = permissions;
        inode.link_count = 1;
        inode.size = 0;

        const uint64_t now = static_cast<uint64_t>(std::time(nullptr));
        inode.created_at = now;
        inode.modified_at = now;

        return true;
    }

    bool read_inode(BlockDevice& device, inode_id_t inode_id, Inode& inode) {
        if (!device.is_open()) {
            return false;
        }

        if (!is_valid_inode_id(inode_id)) {
            return false;
        }

        const block_id_t block_id = get_inode_block_id(inode_id);
        const uint32_t offset = get_inode_offset_in_block(inode_id);

        std::array<uint8_t, BLOCK_SIZE> block = {};
        if (!device.read_block(block_id, block.data())) {
            return false;
        }

        std::memcpy(&inode, block.data() + offset, sizeof(Inode));
        return true;
    }

    bool write_inode(BlockDevice& device, inode_id_t inode_id, const Inode& inode) {
        if (!device.is_open()) {
            return false;
        }

        if (!is_valid_inode_id(inode_id)) {
            return false;
        }

        const block_id_t block_id = get_inode_block_id(inode_id);
        const uint32_t offset = get_inode_offset_in_block(inode_id);

        std::array<uint8_t, BLOCK_SIZE> block = {};
        if (!device.read_block(block_id, block.data())) {
            return false;
        }

        std::memcpy(block.data() + offset, &inode, sizeof(Inode));
        return device.write_block(block_id, block.data());
    }

} // namespace fs