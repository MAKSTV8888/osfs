#pragma once
#include "types.h"
#include <cstdint>
#include <vector>

namespace fs {

    class BlockDevice;

    // Generic bitmap manager for inode and block allocation
    class Bitmap {
    public:
        Bitmap();
        Bitmap(block_id_t start_block, uint32_t block_count, uint32_t bit_count);

        // Configures bitmap location and size
        void configure(block_id_t start_block, uint32_t block_count, uint32_t bit_count);

        // Loads bitmap data from disk image
        bool load(BlockDevice& device);

        // Writes bitmap data back to disk image
        bool flush(BlockDevice& device) const;

        // Returns true if the bit is set
        bool test(uint32_t index) const;

        // Sets a bit to 1
        bool set(uint32_t index);

        // Clears a bit to 0
        bool clear(uint32_t index);

        // Finds the first zero bit, returns -1 if full
        int32_t find_free() const;

        // Finds and sets the first free bit, returns -1 if full
        int32_t allocate();

        // Clears an allocated bit
        bool release(uint32_t index);

        // Fills the entire bitmap with zeros
        void reset();

        // Returns first block of bitmap region
        block_id_t start_block() const;

        // Returns number of blocks occupied by bitmap
        uint32_t block_count() const;

        // Returns number of valid bits in bitmap
        uint32_t bit_count() const;

    private:
        // First block where bitmap is stored
        block_id_t m_start_block;

        // Number of blocks used by this bitmap
        uint32_t m_block_count;

        // Number of valid bits in the bitmap
        uint32_t m_bit_count;

        // Raw bitmap bytes stored in memory
        std::vector<uint8_t> m_data;
    };

} // namespace fs