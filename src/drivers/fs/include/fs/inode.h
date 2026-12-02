#pragma once
#include "types.h"

namespace fs {

    class BlockDevice;

    // File system node type
    enum class InodeType : uint8_t {
        Empty = 0,
        File = 1,
        Directory = 2,
    };

#pragma pack(push, 1)

    // Inode stores metadata for a single file or directory
    struct Inode {
        // Node type
        InodeType type;

        // Access permissions
        uint8_t permissions;

        // Hard link count
        uint16_t link_count;

        // File size in bytes
        uint32_t size;

        // Creation time as unix timestamp
        uint64_t created_at;

        // Last modification time as unix timestamp
        uint64_t modified_at;

        // v2 — owner and group
        uint32_t  owner_uid;
        uint32_t  group_gid;

        // Direct block pointers
        block_id_t direct[DIRECT_BLOCKS];

        // Single indirect block pointer
        block_id_t indirect;

        // Reserved space to make inode exactly 128 bytes
        uint8_t reserved[44];
    };

#pragma pack(pop)

    // Each inode must be exactly 128 bytes
    static_assert(sizeof(Inode) == INODE_SIZE, "Inode size must be 128 bytes");

    // Resets inode to an empty state
    void clear_inode(Inode& inode);

    // Initializes inode with basic metadata
    bool initialize_inode(Inode& inode, InodeType type, uint8_t permissions = 0);

    // Reads inode from inode table by inode id
    bool read_inode(BlockDevice& device, inode_id_t inode_id, Inode& inode);

    // Writes inode into inode table by inode id
    bool write_inode(BlockDevice& device, inode_id_t inode_id, const Inode& inode);

} // namespace fs