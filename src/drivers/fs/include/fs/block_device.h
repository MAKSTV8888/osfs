#pragma once
#include "types.h"
#include <string>
#include <fstream>

namespace fs {

    // Low-level block device abstraction over a disk image file
    class BlockDevice {
    public:

        BlockDevice();
        ~BlockDevice();

        // Creates a new empty disk image of given size
        bool create(const std::string& path, uint64_t size_bytes);

        // Opens an existing disk image
        bool open(const std::string& path);

        // Closes the disk image and flushes all buffers
        void close();

        // Reads a single block into buffer
        bool read_block(block_id_t block_id, void* buffer);

        // Writes a single block from buffer
        bool write_block(block_id_t block_id, const void* buffer);

        // Returns true if image is open
        bool is_open() const;

        // Returns total number of blocks in the image
        uint32_t get_total_blocks() const;

    private:

        // File stream for reading and writing the image
        std::fstream m_file;

        // Total block count
        uint32_t m_total_blocks;

        // Is the image currently open
        bool m_is_open;
    };

} // namespace fs