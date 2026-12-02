#pragma once
#include <cstdint>

namespace fs {

    // Filesystem magic number ("OSFS" in ASCII)
    constexpr uint32_t FS_MAGIC = 0x4F534653;

    // Block size in bytes
    constexpr uint32_t BLOCK_SIZE = 4096;

    // Maximum number of blocks in the image
    constexpr uint32_t MAX_BLOCKS = 65536;

    // Maximum number of inodes (files + directories)
    constexpr uint32_t MAX_INODES = 4096;

    // Maximum filename length
    constexpr uint32_t MAX_FILENAME = 255;

    // Number of direct block pointers per inode
    constexpr uint32_t DIRECT_BLOCKS = 12;

    // Inode size in bytes
    constexpr uint32_t INODE_SIZE = 128;

    // Number of inodes that fit into one block
    constexpr uint32_t INODES_PER_BLOCK = BLOCK_SIZE / INODE_SIZE;

    // Number of bits that fit into one bitmap block
    constexpr uint32_t BITS_PER_BLOCK = BLOCK_SIZE * 8;

    // Reserved layout positions
    constexpr uint32_t SUPERBLOCK_BLOCK = 0;

    // Start block of inode bitmap region
    constexpr uint32_t INODE_BITMAP_BLOCK = 1;

    // Number of blocks occupied by inode bitmap
    constexpr uint32_t INODE_BITMAP_BLOCKS = (MAX_INODES + BITS_PER_BLOCK - 1) / BITS_PER_BLOCK;

    // Start block of block bitmap region
    constexpr uint32_t BLOCK_BITMAP_BLOCK = INODE_BITMAP_BLOCK + INODE_BITMAP_BLOCKS;

    // Number of blocks occupied by block bitmap
    constexpr uint32_t BLOCK_BITMAP_BLOCKS = (MAX_BLOCKS + BITS_PER_BLOCK - 1) / BITS_PER_BLOCK;

    // Start block of inode table region
    constexpr uint32_t INODE_TABLE_BLOCK = BLOCK_BITMAP_BLOCK + BLOCK_BITMAP_BLOCKS;

    // Number of blocks occupied by inode table
    constexpr uint32_t INODE_TABLE_BLOCKS = (MAX_INODES * INODE_SIZE + BLOCK_SIZE - 1) / BLOCK_SIZE;

    // Start block of data region
    constexpr uint32_t DATA_START_BLOCK = INODE_TABLE_BLOCK + INODE_TABLE_BLOCKS;

    // Type aliases
    using block_id_t = uint32_t;
    using inode_id_t = uint32_t;

} // namespace fs