#pragma once
#include "types.h"

namespace fs {

    class BlockDevice;

    // Filesystem format version
    constexpr uint32_t FS_VERSION = 2;

#pragma pack(push, 1)

    // Superblock describes the entire filesystem
    struct Superblock {
        // Magic number used to identify OSFS
        uint32_t magic;

        // Filesystem format version
        uint32_t version;

        // Total number of blocks in the image
        uint32_t total_blocks;

        // Number of free blocks
        uint32_t free_blocks;

        // Total number of inodes
        uint32_t total_inodes;

        // Number of free inodes
        uint32_t free_inodes;

        // Block size in bytes
        uint32_t block_size;

        // First block of inode table
        uint32_t inode_table_block;

        // First block of data region
        uint32_t data_start_block;

        // Volume label
        char volume_label[32];

        // Reserved for future use
        uint8_t reserved[444];
    };

#pragma pack(pop)

    // Superblock must be exactly 512 bytes
    static_assert(sizeof(Superblock) == 512, "Superblock size must be 512 bytes");

    // Initializes a new superblock with default values
    bool initialize_superblock(Superblock& sb, uint32_t total_blocks, const char* volume_label);

    // Validates superblock fields
    bool validate_superblock(const Superblock& sb);

    // Reads superblock from block 0
    bool read_superblock(BlockDevice& device, Superblock& sb);

    // Writes superblock to block 0
    bool write_superblock(BlockDevice& device, const Superblock& sb);

} // namespace fs