#include <kernel/kernel.h>
#include <console/api.h>

#include "../context.h"

#include <cstring>

namespace kernel {

    Status console_write(const char* text) {
        if (text == nullptr) {
            return Status::InvalidArg;
        }

        if (g_console_print != nullptr) {
            g_console_print(text);
            return Status::OK;
        }

        return (console::write(text) >= 0) ? Status::OK : Status::IOError;
    }

    Status console_writeln(const char* text) {
        if (text == nullptr) {
            return Status::InvalidArg;
        }

        if (g_console_println != nullptr) {
            g_console_println(text);
            return Status::OK;
        }

        return (console::writeln(text) >= 0) ? Status::OK : Status::IOError;
    }

    Status console_read(char* buffer, uint32_t buffer_size, uint32_t* bytes_read) {
        if (buffer == nullptr || buffer_size == 0 || bytes_read == nullptr) {
            return Status::InvalidArg;
        }

        *bytes_read = 0;

        int result = -1;

        if (g_console_read != nullptr) {
            result = g_console_read(buffer, buffer_size);
        }
        else {
            result = console::read(buffer, buffer_size);
        }

        if (result < 0) {
            return Status::IOError;
        }

        *bytes_read = static_cast<uint32_t>(result);
        return Status::OK;
    }

    Status console_clear() {
        if (g_console_clear != nullptr) {
            g_console_clear();
            return Status::OK;
        }

        console::clear();
        return Status::OK;
    }

} // namespace kernel