#include <user/filesystem.h>
#include <kernel/syscall.h>
#include <kernel/kernel.h>

#include <cstring>
#include <vector>

namespace user::filesystem {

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
            case kernel::Status::InvalidHandle:  return Status::Error;
            default:                             return Status::Error;
            }
        }

    } // namespace

    handle_t open(const char* path) {
        if (path == nullptr) {
            return INVALID_HANDLE;
        }

        kernel::SyscallArgs args{};
        args.path = path;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::OpenFile, args);

        if (r.status != kernel::Status::OK) {
            return INVALID_HANDLE;
        }

        return r.handle;
    }

    Status close(handle_t handle) {
        kernel::SyscallArgs args{};
        args.handle = handle;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::CloseHandle, args);

        return from_kernel(r.status);
    }

    Status read(handle_t handle, void* buffer, uint32_t buffer_size, uint32_t* bytes_read) {
        if (buffer == nullptr || bytes_read == nullptr) {
            return Status::InvalidArg;
        }

        kernel::SyscallArgs args{};
        args.handle = handle;
        args.buffer = buffer;
        args.buffer_size = buffer_size;
        args.out_bytes = bytes_read;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::ReadHandle, args);

        return from_kernel(r.status);
    }

    Status write(handle_t handle, const void* data, uint32_t size) {
        kernel::SyscallArgs args{};
        args.handle = handle;
        args.data = data;
        args.size = size;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::WriteHandle, args);

        return from_kernel(r.status);
    }

    Status list_dir(const char* path, DirEntry* entries, uint32_t max_entries, uint32_t* count) {
        if (path == nullptr || entries == nullptr || count == nullptr) {
            return Status::InvalidArg;
        }

        const uint32_t to_read = (max_entries < 256) ? max_entries : 256;
        std::vector<kernel::DirEntryInfo> kernel_entries(to_read);

        kernel::SyscallArgs args{};
        args.path = path;
        args.buffer = kernel_entries.data();
        args.buffer_size = to_read;
        args.out_count = count;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::ListDir, args);

        if (r.status != kernel::Status::OK) {
            return from_kernel(r.status);
        }

        for (uint32_t i = 0; i < *count; ++i) {
            std::memcpy(entries[i].name, kernel_entries[i].name, sizeof(entries[i].name));
            entries[i].name[255] = '\0';
            entries[i].type = static_cast<FileType>(kernel_entries[i].type);
            entries[i].size = kernel_entries[i].size;
        }

        return Status::OK;
    }

    Status create_dir(const char* path) {
        if (path == nullptr) {
            return Status::InvalidArg;
        }

        kernel::SyscallArgs args{};
        args.path = path;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::CreateDir, args);

        return from_kernel(r.status);
    }

    Status create_file(const char* path) {
        if (path == nullptr) {
            return Status::InvalidArg;
        }

        kernel::SyscallArgs args{};
        args.path = path;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::CreateFile, args);

        return from_kernel(r.status);
    }

    Status remove(const char* path) {
        if (path == nullptr) {
            return Status::InvalidArg;
        }

        kernel::SyscallArgs args{};
        args.path = path;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::Remove, args);

        return from_kernel(r.status);
    }

    Status rename(const char* old_path, const char* new_path) {
        if (old_path == nullptr || new_path == nullptr) {
            return Status::InvalidArg;
        }

        kernel::SyscallArgs args{};
        args.path = old_path;
        args.path2 = new_path;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::Rename, args);

        return from_kernel(r.status);
    }

    Status write_file(const char* path, const void* data, uint32_t size) {
        handle_t h = open(path);
        if (h == INVALID_HANDLE) {
            return Status::NotFound;
        }

        Status s = write(h, data, size);
        close(h);
        return s;
    }

    Status read_file(const char* path, void* buffer, uint32_t buffer_size, uint32_t* bytes_read) {
        handle_t h = open(path);
        if (h == INVALID_HANDLE) {
            return Status::NotFound;
        }

        Status s = read(h, buffer, buffer_size, bytes_read);
        close(h);
        return s;
    }

    Status import_file(const char* host_path, const char* image_path) {
        if (host_path == nullptr || image_path == nullptr) {
            return Status::InvalidArg;
        }

        kernel::SyscallArgs args{};
        args.path = host_path;
        args.path2 = image_path;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::ImportFile, args);

        return from_kernel(r.status);
    }

    Status export_file(const char* image_path, const char* host_path) {
        if (image_path == nullptr || host_path == nullptr) {
            return Status::InvalidArg;
        }

        kernel::SyscallArgs args{};
        args.path = image_path;
        args.path2 = host_path;

        kernel::SyscallResult r =
            kernel::syscall(kernel::SyscallId::ExportFile, args);

        return from_kernel(r.status);
    }
    
} // namespace user::filesystem