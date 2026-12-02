#pragma once
#include <cstdint>

namespace user {

#ifdef USER_EXPORTS
#define USER_API __declspec(dllexport)
#else
#define USER_API __declspec(dllimport)
#endif

    enum class Status : uint32_t {
        OK = 0,
        NotReady = 1,
        NotFound = 2,
        AlreadyExists = 3,
        AccessDenied = 4,
        InvalidArg = 5,
        IOError = 6,
        BufferTooSmall = 7,
        DiskFull = 8,
        Error = 99,
    };

    enum class FileType : uint32_t {
        Unknown = 0,
        File = 1,
        Directory = 2,
    };

    struct SystemInfo {
        uint32_t fs_version;
        uint32_t total_blocks;
        uint32_t free_blocks;
        uint32_t total_inodes;
        uint32_t free_inodes;
        char volume_label[32];
    };

    struct DirEntry {
        char name[256];
        FileType type;
        uint32_t size;
    };

} // namespace user