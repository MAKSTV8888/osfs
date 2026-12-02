#include <user/memory.h>
#include <kernel/syscall.h>
#include <kernel/kernel.h>

namespace user::memory {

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

    vaddr_t alloc(uint32_t num_pages) {
        kernel::SyscallArgs args{};
        args.size = num_pages;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::AllocPages, args);

        if (r.status != kernel::Status::OK) {
            return INVALID_VADDR;
        }

        return static_cast<vaddr_t>(r.value);
    }

    Status free(vaddr_t vaddr) {
        kernel::SyscallArgs args{};
        args.vaddr = vaddr;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::FreePages, args);

        return from_kernel(r.status);
    }

    Status write(vaddr_t vaddr, const void* data, uint32_t size) {
        kernel::SyscallArgs args{};
        args.vaddr = vaddr;
        args.data = data;
        args.size = size;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::WriteMemory, args);

        return from_kernel(r.status);
    }

    Status read(vaddr_t vaddr, void* buffer, uint32_t size) {
        kernel::SyscallArgs args{};
        args.vaddr = vaddr;
        args.buffer = buffer;
        args.size = size;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::ReadMemory, args);

        return from_kernel(r.status);
    }

} // namespace user::memory