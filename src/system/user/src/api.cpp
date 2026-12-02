#include <user/api.h>
#include <kernel/syscall.h>
#include <kernel/kernel.h>

#include <cstring>

namespace user::system {

    namespace {

        Status from_kernel(kernel::Status ks) {
            switch (ks) {
            case kernel::Status::OK:             return Status::OK;
            case kernel::Status::NotInitialized: return Status::NotReady;
            case kernel::Status::NotFound:       return Status::NotFound;
            case kernel::Status::AlreadyExists:  return Status::AlreadyExists;
            case kernel::Status::AccessDenied:   return Status::AccessDenied;
            case kernel::Status::InvalidArg:     return Status::InvalidArg;
            case kernel::Status::IOError:        return Status::IOError;
            case kernel::Status::OutOfMemory:    return Status::DiskFull;
            default:                             return Status::Error;
            }
        }

    } // namespace

    bool is_ready() {
        kernel::BootInfo info{};
        kernel::SyscallArgs args{};
        args.buffer = &info;
        args.buffer_size = sizeof(info);

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::GetInfo, args);

        return r.status == kernel::Status::OK;
    }

    Status get_system_info(SystemInfo& info) {
        kernel::BootInfo boot_info{};
        kernel::SyscallArgs args{};
        args.buffer = &boot_info;
        args.buffer_size = sizeof(boot_info);

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::GetInfo, args);

        if (r.status != kernel::Status::OK) {
            return from_kernel(r.status);
        }

        info.fs_version = boot_info.fs_version;
        info.total_blocks = boot_info.total_blocks;
        info.free_blocks = boot_info.free_blocks;
        info.total_inodes = boot_info.total_inodes;
        info.free_inodes = boot_info.free_inodes;

        std::memcpy(info.volume_label, boot_info.volume_label, sizeof(info.volume_label));
        info.volume_label[31] = '\0';

        return Status::OK;
    }

} // namespace user::system