#include <fs/bitmap.h>
#include <fs/block_device.h>

#include <algorithm>

namespace fs {

    Bitmap::Bitmap()
        : m_start_block(0),
        m_block_count(0),
        m_bit_count(0) {
    }

    Bitmap::Bitmap(block_id_t start_block, uint32_t block_count, uint32_t bit_count)
        : m_start_block(start_block),
        m_block_count(block_count),
        m_bit_count(bit_count),
        m_data(static_cast<size_t>(block_count)* BLOCK_SIZE, 0) {
    }

    void Bitmap::configure(block_id_t start_block, uint32_t block_count, uint32_t bit_count) {
        m_start_block = start_block;
        m_block_count = block_count;
        m_bit_count = bit_count;
        m_data.assign(static_cast<size_t>(block_count) * BLOCK_SIZE, 0);
    }

    bool Bitmap::load(BlockDevice& device) {
        if (!device.is_open()) {
            return false;
        }

        if (m_block_count == 0 || m_data.size() != static_cast<size_t>(m_block_count) * BLOCK_SIZE) {
            return false;
        }

        for (uint32_t i = 0; i < m_block_count; ++i) {
            if (!device.read_block(m_start_block + i, m_data.data() + static_cast<size_t>(i) * BLOCK_SIZE)) {
                return false;
            }
        }

        return true;
    }

    bool Bitmap::flush(BlockDevice& device) const {
        if (!device.is_open()) {
            return false;
        }

        if (m_block_count == 0 || m_data.size() != static_cast<size_t>(m_block_count) * BLOCK_SIZE) {
            return false;
        }

        for (uint32_t i = 0; i < m_block_count; ++i) {
            if (!device.write_block(m_start_block + i, m_data.data() + static_cast<size_t>(i) * BLOCK_SIZE)) {
                return false;
            }
        }

        return true;
    }

    bool Bitmap::test(uint32_t index) const {
        if (index >= m_bit_count) {
            return false;
        }

        const uint32_t byte_index = index / 8;
        const uint32_t bit_index = index % 8;

        return (m_data[byte_index] & (1u << bit_index)) != 0;
    }

    bool Bitmap::set(uint32_t index) {
        if (index >= m_bit_count) {
            return false;
        }

        const uint32_t byte_index = index / 8;
        const uint32_t bit_index = index % 8;

        m_data[byte_index] |= static_cast<uint8_t>(1u << bit_index);
        return true;
    }

    bool Bitmap::clear(uint32_t index) {
        if (index >= m_bit_count) {
            return false;
        }

        const uint32_t byte_index = index / 8;
        const uint32_t bit_index = index % 8;

        m_data[byte_index] &= static_cast<uint8_t>(~(1u << bit_index));
        return true;
    }

    int32_t Bitmap::find_free() const {
        for (uint32_t i = 0; i < m_bit_count; ++i) {
            if (!test(i)) {
                return static_cast<int32_t>(i);
            }
        }

        return -1;
    }

    int32_t Bitmap::allocate() {
        const int32_t index = find_free();
        if (index < 0) {
            return -1;
        }

        if (!set(static_cast<uint32_t>(index))) {
            return -1;
        }

        return index;
    }

    bool Bitmap::release(uint32_t index) {
        return clear(index);
    }

    void Bitmap::reset() {
        std::fill(m_data.begin(), m_data.end(), 0);
    }

    block_id_t Bitmap::start_block() const {
        return m_start_block;
    }

    uint32_t Bitmap::block_count() const {
        return m_block_count;
    }

    uint32_t Bitmap::bit_count() const {
        return m_bit_count;
    }

} // namespace fs