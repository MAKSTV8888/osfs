#pragma once
#include "types.h"

#include <cstdint>

namespace user::memory {

    using vaddr_t = uint32_t;
    constexpr vaddr_t INVALID_VADDR = 0xFFFFFFFFu;

    USER_API vaddr_t alloc(uint32_t num_pages);
    USER_API Status  free(vaddr_t vaddr);
    USER_API Status  write(vaddr_t vaddr, const void* data, uint32_t size);
    USER_API Status  read(vaddr_t vaddr, void* buffer, uint32_t size);

} // namespace user::memory