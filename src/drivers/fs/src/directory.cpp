#include <fs/directory.h>

#include <cstring>

namespace fs {

    namespace {

        uint32_t safe_name_length(const char* name) {
            if (name == nullptr) {
                return MAX_FILENAME + 1;
            }

            uint32_t length = 0;
            while (length <= MAX_FILENAME && name[length] != '\0') {
                ++length;
            }

            return length;
        }

        bool has_null_terminator(const char* name, uint32_t capacity) {
            if (name == nullptr) {
                return false;
            }

            for (uint32_t i = 0; i < capacity; ++i) {
                if (name[i] == '\0') {
                    return true;
                }
            }

            return false;
        }

    } // namespace

    void clear_directory_entry(DirectoryEntry& entry) {
        std::memset(&entry, 0, sizeof(DirectoryEntry));
        entry.inode_id = INVALID_INODE_ID;
    }

    bool is_directory_entry_used(const DirectoryEntry& entry) {
        return entry.inode_id != INVALID_INODE_ID;
    }

    bool is_valid_directory_name(const char* name) {
        if (name == nullptr) {
            return false;
        }

        const uint32_t length = safe_name_length(name);
        if (length == 0 || length > MAX_FILENAME) {
            return false;
        }

        for (uint32_t i = 0; i < length; ++i) {
            const char ch = name[i];

            if (ch == '/' || ch == '\\') {
                return false;
            }

            if (static_cast<unsigned char>(ch) < 32) {
                return false;
            }
        }

        return true;
    }

    bool initialize_directory_entry(DirectoryEntry& entry, inode_id_t inode_id, const char* name) {
        if (inode_id == INVALID_INODE_ID) {
            return false;
        }

        if (!is_valid_directory_name(name)) {
            return false;
        }

        clear_directory_entry(entry);
        entry.inode_id = inode_id;

        size_t length = 0;
        while (length < MAX_FILENAME && name[length] != '\0') {
            ++length;
        }

        std::memcpy(entry.name, name, length);
        entry.name[length] = '\0';

        return true;
    }

    bool read_directory_entry(const void* block_data, uint32_t entry_index, DirectoryEntry& entry) {
        if (block_data == nullptr) {
            return false;
        }

        if (entry_index >= DIRECTORY_ENTRIES_PER_BLOCK) {
            return false;
        }

        const auto* bytes = static_cast<const uint8_t*>(block_data);
        const size_t offset = static_cast<size_t>(entry_index) * sizeof(DirectoryEntry);

        std::memcpy(&entry, bytes + offset, sizeof(DirectoryEntry));
        return true;
    }

    bool write_directory_entry(void* block_data, uint32_t entry_index, const DirectoryEntry& entry) {
        if (block_data == nullptr) {
            return false;
        }

        if (entry_index >= DIRECTORY_ENTRIES_PER_BLOCK) {
            return false;
        }

        const auto* source = reinterpret_cast<const uint8_t*>(&entry);
        auto* bytes = static_cast<uint8_t*>(block_data);
        const size_t offset = static_cast<size_t>(entry_index) * sizeof(DirectoryEntry);

        std::memcpy(bytes + offset, source, sizeof(DirectoryEntry));
        return true;
    }

    int32_t find_directory_entry(const void* block_data, const char* name) {
        if (block_data == nullptr || !is_valid_directory_name(name)) {
            return -1;
        }

        for (uint32_t i = 0; i < DIRECTORY_ENTRIES_PER_BLOCK; ++i) {
            DirectoryEntry entry{};
            if (!read_directory_entry(block_data, i, entry)) {
                return -1;
            }

            if (!is_directory_entry_used(entry)) {
                continue;
            }

            if (!has_null_terminator(entry.name, sizeof(entry.name))) {
                continue;
            }

            if (std::strcmp(entry.name, name) == 0) {
                return static_cast<int32_t>(i);
            }
        }

        return -1;
    }

    int32_t find_free_directory_entry(const void* block_data) {
        if (block_data == nullptr) {
            return -1;
        }

        for (uint32_t i = 0; i < DIRECTORY_ENTRIES_PER_BLOCK; ++i) {
            DirectoryEntry entry{};
            if (!read_directory_entry(block_data, i, entry)) {
                return -1;
            }

            if (!is_directory_entry_used(entry)) {
                return static_cast<int32_t>(i);
            }
        }

        return -1;
    }

} // namespace fs