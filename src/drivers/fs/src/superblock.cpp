#include <fs/superblock.h>
#include <fs/block_device.h>

#include <array>
#include <cstring>

namespace fs {

    bool initialize_superblock(Superblock& sb, uint32_t total_blocks, const char* volume_label) {
        if (total_blocks == 0 || total_blocks > MAX_BLOCKS) {
            return false;
        }

        if (total_blocks <= DATA_START_BLOCK) {
            return false;
        }

        sb = {};

        sb.magic = FS_MAGIC;
        sb.version = FS_VERSION;
        sb.total_blocks = total_blocks;
        sb.free_blocks = total_blocks - DATA_START_BLOCK;
        sb.total_inodes = MAX_INODES;
        sb.free_inodes = MAX_INODES;
        sb.block_size = BLOCK_SIZE;
        sb.inode_table_block = INODE_TABLE_BLOCK;
        sb.data_start_block = DATA_START_BLOCK;

        if (volume_label != nullptr) {
            const size_t max_length = sizeof(sb.volume_label) - 1;
            size_t length = 0;

            while (length < max_length && volume_label[length] != '\0') {
                ++length;
            }

            std::memcpy(sb.volume_label, volume_label, length);
            sb.volume_label[length] = '\0';
        }

        return true;
    }

    bool validate_superblock(const Superblock& sb) {
        if (sb.magic != FS_MAGIC) {
            return false;
        }

        if (sb.version != FS_VERSION) {
            return false;
        }

        if (sb.block_size != BLOCK_SIZE) {
            return false;
        }

        if (sb.total_blocks == 0 || sb.total_blocks > MAX_BLOCKS) {
            return false;
        }

        if (sb.total_inodes != MAX_INODES) {
            return false;
        }

        if (sb.inode_table_block != INODE_TABLE_BLOCK) {
            return false;
        }

        if (sb.data_start_block != DATA_START_BLOCK) {
            return false;
        }

        if (sb.free_blocks > sb.total_blocks) {
            return false;
        }

        if (sb.free_inodes > sb.total_inodes) {
            return false;
        }

        return true;
    }

    bool read_superblock(BlockDevice& device, Superblock& sb) {
        if (!device.is_open()) {
            return false;
        }

        std::array<uint8_t, BLOCK_SIZE> block = {};
        if (!device.read_block(SUPERBLOCK_BLOCK, block.data())) {
            return false;
        }

        std::memcpy(&sb, block.data(), sizeof(Superblock));
        return true;
    }

    bool write_superblock(BlockDevice& device, const Superblock& sb) {
        if (!device.is_open()) {
            return false;
        }

        std::array<uint8_t, BLOCK_SIZE> block = {};
        std::memcpy(block.data(), &sb, sizeof(Superblock));

        return device.write_block(SUPERBLOCK_BLOCK, block.data());
    }

} // namespace fs