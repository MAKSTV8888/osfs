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

        // Parse and validate header
        shared::app::Header header{};
        std::memcpy(&header, buffer.data(), sizeof(header));

        if (!shared::app::validate_header(header)) {
            log::error("app", "invalid app header");
            return INVALID_PID;
        }

        // Find entry section
        const uint32_t sec_offset =
            sizeof(shared::app::Header) +
            header.entry_section * sizeof(shared::app::SectionHeader);

        if (sec_offset + sizeof(shared::app::SectionHeader) > file_size) {
            log::error("app", "section header out of bounds");
            return INVALID_PID;
        }

        shared::app::SectionHeader section{};
        std::memcpy(&section, buffer.data() + sec_offset, sizeof(section));

        if (section.type != static_cast<uint32_t>(shared::app::SectionType::Code)) {
            log::error("app", "entry section is not code");
            return INVALID_PID;
        }

        if (!shared::app::validate_section(section, file_size)) {
            log::error("app", "invalid code section");
            return INVALID_PID;
        }

        const uint8_t* code_data = buffer.data() + section.offset;
        const uint32_t code_size = section.size;

        if (code_size == 0) {
            log::error("app", "code section is empty");
            return INVALID_PID;
        }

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