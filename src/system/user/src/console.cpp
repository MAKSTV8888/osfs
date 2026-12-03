#include <user/console.h>
#include <kernel/syscall.h>

namespace user::console {

    void writeln(const char* text) {
        if (text == nullptr) {
            return;
        }

        kernel::SyscallArgs args{};
        args.data = text;

        kernel::syscall(kernel::SyscallId::ConsoleWriteLn, args);
    }

    void write(const char* text) {
        if (text == nullptr) {
            return;
        }

        kernel::SyscallArgs args{};
        args.data = text;

        kernel::syscall(kernel::SyscallId::ConsoleWrite, args);
    }

    int readln(char* buffer, uint32_t size) {
        if (buffer == nullptr || size == 0) {
            return -1;
        }

        kernel::SyscallArgs args{};
        args.buffer = buffer;
        args.buffer_size = size;

        kernel::SyscallResult r = kernel::syscall(kernel::SyscallId::ConsoleRead, args);
        if (r.status != kernel::Status::OK) {
            return -1;
        }

        return static_cast<int>(r.value);
    }

    void clear() {
        kernel::SyscallArgs args{};
        kernel::syscall(kernel::SyscallId::ConsoleClear, args);
    }

} // namespace user::console