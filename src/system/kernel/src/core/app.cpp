#include <kernel/kernel.h>
#include <kernel/process.h>
#include <kernel/log.h>

#include "../context.h"

#include <fs/api.h>

#include <shared/app_format.h>

#include <vector>
#include <cstring>
#include <mutex>

namespace kernel {

    pid_t launch_app(const char* path) {
        if (path == nullptr) {
            return INVALID_PID;
        }

        // Stat the file
        StatInfo info{};
        if (stat_file(path, info) != Status::OK) {
            log::error("app", "cannot stat app file");
            return INVALID_PID;
        }

        if (info.type != 1) {
            log::error("app", "path is not a file");
            return INVALID_PID;
        }

        const uint32_t file_size = info.size;
        const uint32_t min_size =
            sizeof(shared::app::Header) + sizeof(shared::app::SectionHeader);

        if (file_size < min_size) {
            log::error("app", "file too small to be a valid app");
            return INVALID_PID;
        }

        // Read file through handle
        handle_t file_handle = open_file(
            path,
            AccessLevel::Kernel,
            AccessFlags::Read
        );

        if (file_handle == INVALID_HANDLE) {
            log::error("app", "cannot open app file");
            return INVALID_PID;
        }

        std::vector<uint8_t> buffer(file_size);
        uint32_t bytes_read = 0;

        Status read_status = read_handle(
            file_handle,
            AccessLevel::Kernel,
            KERNEL_PID,
            buffer.data(),
            file_size,
            &bytes_read
        );

        close_handle(file_handle, AccessLevel::Kernel, KERNEL_PID);

        if (read_status != Status::OK || bytes_read != file_size) {
            log::error("app", "cannot read app file");
            return INVALID_PID;
        }

        // Validate the complete section table and reject wrapping or
        // overlapping ranges before reading the entry code section.
        shared::app::CodeRange code{};
        if (!shared::app::find_code(buffer.data(), buffer.size(), code)) {
            log::error("app", "invalid app header or section table");
            return INVALID_PID;
        }
        // The process loader still uses a 32-bit code size. Reject rather than truncate.
        if (code.size > UINT32_MAX) {
            log::error("app", "code section exceeds process loader limit");
            return INVALID_PID;
        }
        const uint8_t* code_data = buffer.data() + static_cast<size_t>(code.offset);
        const uint32_t code_size = static_cast<uint32_t>(code.size);

        // Create process
        pid_t pid = process_create("app", ProcessLevel::User);
        if (pid == INVALID_PID) {
            log::error("app", "cannot create process");
            return INVALID_PID;
        }

        // Load code into process memory
        Status load_status = process_load_code(pid, code_data, code_size);
        if (load_status != Status::OK) {
            log::error("app", "cannot load code into process");
            process_kill(pid);
            return INVALID_PID;
        }

        // Start process
        if (!process_start(pid)) {
            log::error("app", "cannot start process");
            process_kill(pid);
            return INVALID_PID;
        }

        return pid;
    }

} // namespace kernel