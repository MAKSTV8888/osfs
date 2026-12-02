#include <user/process.h>
#include <kernel/syscall.h>

namespace user::process {

    kernel::pid_t get_pid() {
        kernel::SyscallArgs args{};
        kernel::SyscallResult r = kernel::syscall(kernel::SyscallId::GetPid, args);
        return static_cast<kernel::pid_t>(r.value);
    }

    kernel::pid_t create_process(const char* path) {
        if (path == nullptr) {
            return kernel::INVALID_PID;
        }

        kernel::SyscallArgs args{};
        args.path = path;

        kernel::SyscallResult r = kernel::syscall(kernel::SyscallId::CreateProcess, args);
        if (r.status != kernel::Status::OK) {
            return kernel::INVALID_PID;
        }

        return static_cast<kernel::pid_t>(r.value);
    }

    bool start_process(kernel::pid_t pid) {
        kernel::SyscallArgs args{};
        args.handle = pid;

        kernel::SyscallResult r = kernel::syscall(kernel::SyscallId::StartProcess, args);
        return r.status == kernel::Status::OK;
    }

    bool wait_process(kernel::pid_t pid, uint32_t& exit_code) {
        kernel::SyscallArgs args{};
        args.handle = pid;

        kernel::SyscallResult r = kernel::syscall(kernel::SyscallId::WaitProcess, args);
        if (r.status != kernel::Status::OK) {
            return false;
        }

        exit_code = r.exit_code;
        return true;
    }

    bool terminate_process(kernel::pid_t pid) {
        kernel::SyscallArgs args{};
        args.handle = pid;

        kernel::SyscallResult r = kernel::syscall(kernel::SyscallId::TerminateProcess, args);
        return r.status == kernel::Status::OK;
    }

    void exit() {
        kernel::pid_t pid = get_pid();
        terminate_process(pid);
    }

}