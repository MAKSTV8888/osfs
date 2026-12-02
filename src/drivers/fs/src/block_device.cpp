#include <fs/block_device.h>

#include <fstream>

namespace fs {

    BlockDevice::BlockDevice()
        : m_total_blocks(0),
        m_is_open(false) {
    }

    BlockDevice::~BlockDevice() {
        close();
    }

    bool BlockDevice::create(const std::string& path, uint64_t size_bytes) {
        close();

        if (size_bytes == 0) {
            return false;
        }

        const uint64_t aligned_size =
            ((size_bytes + BLOCK_SIZE - 1) / BLOCK_SIZE) * BLOCK_SIZE;

        const uint64_t total_blocks = aligned_size / BLOCK_SIZE;
        if (total_blocks == 0 || total_blocks > MAX_BLOCKS) {
            return false;
        }

        {
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            if (!out.is_open()) {
                return false;
            }

            out.seekp(static_cast<std::streamoff>(aligned_size - 1), std::ios::beg);
            if (!out.good()) {
                return false;
            }

            const char zero = 0;
            out.write(&zero, 1);
            if (!out.good()) {
                return false;
            }
        }

        return open(path);
    }

    bool BlockDevice::open(const std::string& path) {
        close();

        m_file.open(path, std::ios::binary | std::ios::in | std::ios::out);
        if (!m_file.is_open()) {
            return false;
        }

        m_file.seekg(0, std::ios::end);
        if (!m_file.good()) {
            close();
            return false;
        }

        const std::streamoff file_size = m_file.tellg();
        if (file_size <= 0) {
            close();
            return false;
        }

        if ((file_size % BLOCK_SIZE) != 0) {
            close();
            return false;
        }

        const uint64_t total_blocks = static_cast<uint64_t>(file_size) / BLOCK_SIZE;
        if (total_blocks == 0 || total_blocks > MAX_BLOCKS) {
            close();
            return false;
        }

        m_file.clear();
        m_file.seekg(0, std::ios::beg);
        m_file.seekp(0, std::ios::beg);

        m_total_blocks = static_cast<uint32_t>(total_blocks);
        m_is_open = true;
        return true;
    }

    void BlockDevice::close() {
        if (m_file.is_open()) {
            m_file.close();
        }

        m_total_blocks = 0;
        m_is_open = false;
    }

    bool BlockDevice::read_block(block_id_t block_id, void* buffer) {
        if (!m_is_open || buffer == nullptr) {
            return false;
        }

        if (block_id >= m_total_blocks) {
            return false;
        }

        const std::streamoff offset = static_cast<std::streamoff>(block_id) * BLOCK_SIZE;

        m_file.clear();
        m_file.seekg(offset, std::ios::beg);
        if (!m_file.good()) {
            return false;
        }

        m_file.read(static_cast<char*>(buffer), BLOCK_SIZE);
        return m_file.good();
    }

    bool BlockDevice::write_block(block_id_t block_id, const void* buffer) {
        if (!m_is_open || buffer == nullptr) {
            return false;
        }

        if (block_id >= m_total_blocks) {
            return false;
        }

        const std::streamoff offset = static_cast<std::streamoff>(block_id) * BLOCK_SIZE;

        m_file.clear();
        m_file.seekp(offset, std::ios::beg);
        if (!m_file.good()) {
            return false;
        }

        m_file.write(static_cast<const char*>(buffer), BLOCK_SIZE);
        if (!m_file.good()) {
            return false;
        }

        m_file.flush();
        return m_file.good();
    }

    bool BlockDevice::is_open() const {
        return m_is_open;
    }

    uint32_t BlockDevice::get_total_blocks() const {
        return m_total_blocks;
    }

} // namespace fs