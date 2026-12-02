#pragma once
#include "types.h"

namespace fs {

    // Invalid inode identifier used for empty directory entries
    constexpr inode_id_t INVALID_INODE_ID = static_cast<inode_id_t>(0xFFFFFFFFu);

#pragma pack(push, 1)

    // Fixed-size directory entry stored inside directory data blocks
    struct DirectoryEntry {
        // Referenced inode id
        inode_id_t inode_id;

        // Null-terminated entry name
        char name[MAX_FILENAME + 1];
    };

#pragma pack(pop)

    // Directory entry must have a stable binary size
    static_assert(sizeof(DirectoryEntry) == 260, "DirectoryEntry size must be 260 bytes");

    // Number of directory entries that fit into one block
    constexpr uint32_t DIRECTORY_ENTRIES_PER_BLOCK = BLOCK_SIZE / sizeof(DirectoryEntry);

    // Resets a directory entry to an empty state
    void clear_directory_entry(DirectoryEntry& entry);

    // Returns true if the directory entry is in use
    bool is_directory_entry_used(const DirectoryEntry& entry);

    // Validates a directory entry name
    bool is_valid_directory_name(const char* name);

    // Initializes a directory entry with inode id and name
    bool initialize_directory_entry(DirectoryEntry& entry, inode_id_t inode_id, const char* name);

    // Reads a directory entry from a raw directory block buffer
    bool read_directory_entry(const void* block_data, uint32_t entry_index, DirectoryEntry& entry);

    // Writes a directory entry into a raw directory block buffer
    bool write_directory_entry(void* block_data, uint32_t entry_index, const DirectoryEntry& entry);

    // Finds an entry by name inside a raw directory block buffer
    int32_t find_directory_entry(const void* block_data, const char* name);

    // Finds the first free entry inside a raw directory block buffer
    int32_t find_free_directory_entry(const void* block_data);

} // namespace fs