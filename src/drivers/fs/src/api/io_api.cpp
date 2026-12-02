#include "internal.h"

#include <fstream>
#include <vector>

namespace fs {

    using namespace internal;

    bool import_file(fs_handle_t handle, const char* host_path, const char* image_path) {
        FileSystemContext* ctx = context_from_handle(handle);
        if (ctx == nullptr || host_path == nullptr || image_path == nullptr) {
            return false;
        }

        // Read host file
        std::ifstream input(host_path, std::ios::binary | std::ios::ate);
        if (!input.is_open()) {
            return false;
        }

        const std::streamoff file_size = input.tellg();
        if (file_size < 0) {
            return false;
        }

        const uint32_t size = static_cast<uint32_t>(file_size);
        if (size > BLOCK_SIZE * DIRECT_BLOCKS) {
            return false;
        }

        input.seekg(0, std::ios::beg);

        std::vector<uint8_t> buffer(size);
        if (size > 0) {
            input.read(reinterpret_cast<char*>(buffer.data()), size);
            if (!input.good()) {
                return false;
            }
        }

        input.close();

        // Resolve parent and check if file already exists
        PathParts parts{};
        if (!split_path(image_path, parts)) {
            return false;
        }

        inode_id_t parent_inode_id = ROOT_INODE_ID;
        if (parts.parent_path != "/") {
            if (!resolve_path(*ctx, parts.parent_path.c_str(), parent_inode_id)) {
                return false;
            }
        }

        // Check if file already exists
        inode_id_t existing_inode_id = 0;
        bool file_exists = resolve_path(*ctx, image_path, existing_inode_id);

        if (!file_exists) {
            // Create the file first
            if (!create_file(handle, image_path)) {
                return false;
            }
        }

        // Write data
        if (size > 0) {
            return write_file(handle, image_path, buffer.data(), size);
        }

        return true;
    }

    bool export_file(fs_handle_t handle, const char* image_path, const char* host_path) {
        FileSystemContext* ctx = context_from_handle(handle);
        if (ctx == nullptr || image_path == nullptr || host_path == nullptr) {
            return false;
        }

        // Resolve file in image
        inode_id_t file_inode_id = 0;
        if (!resolve_path(*ctx, image_path, file_inode_id)) {
            return false;
        }

        Inode file_inode{};
        if (!read_inode(ctx->device, file_inode_id, file_inode)) {
            return false;
        }

        if (file_inode.type != InodeType::File) {
            return false;
        }

        const uint32_t file_size = file_inode.size;

        // Read file data from image
        std::vector<uint8_t> buffer(file_size);

        if (file_size > 0) {
            const int32_t bytes_read = read_file(handle, image_path, buffer.data(), file_size);
            if (bytes_read < 0 || static_cast<uint32_t>(bytes_read) != file_size) {
                return false;
            }
        }

        // Write to host file
        std::ofstream output(host_path, std::ios::binary | std::ios::trunc);
        if (!output.is_open()) {
            return false;
        }

        if (file_size > 0) {
            output.write(reinterpret_cast<const char*>(buffer.data()), file_size);
            if (!output.good()) {
                return false;
            }
        }

        output.close();
        return true;
    }

} // namespace fs