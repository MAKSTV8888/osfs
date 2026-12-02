#include <kernel/memory.h>

#include <cstring>
#include <mutex>

namespace kernel::memory {

    namespace {

        uint8_t    g_heap[TOTAL_MEMORY]{};
        PageEntry  g_pages[MAX_PAGES]{};
        uint32_t   g_next_alloc_id = 1;
        std::mutex g_memory_mutex;

        // Converts a virtual address to a heap byte offset
        bool vaddr_to_offset(vaddr_t vaddr, uint32_t& offset) {
            if (vaddr < VADDR_BASE) {
                return false;
            }

            offset = vaddr - VADDR_BASE;

            if (offset >= TOTAL_MEMORY) {
                return false;
            }

            return true;
        }

        // Converts a virtual address to a page index
        // Returns MAX_PAGES if the address is out of range
        uint32_t vaddr_to_page(vaddr_t vaddr) {
            if (vaddr < VADDR_BASE) {
                return MAX_PAGES;
            }

            return (vaddr - VADDR_BASE) / PAGE_SIZE;
        }

        // Checks that all pages in the range are owned by the given process
        bool check_access(pid_t pid, vaddr_t vaddr, uint32_t size) {
            if (size == 0) {
                return false;
            }

            const uint32_t start_page = vaddr_to_page(vaddr);
            const uint32_t end_page = vaddr_to_page(vaddr + size - 1);

            if (start_page >= MAX_PAGES || end_page >= MAX_PAGES) {
                return false;
            }

            for (uint32_t i = start_page; i <= end_page; ++i) {
                if (!g_pages[i].in_use) {
                    return false;
                }

                if (g_pages[i].owner_pid != pid) {
                    return false;
                }
            }

            return true;
        }

        // Frees all pages that share the same alloc_id as the given address
        // Must be called with g_memory_mutex held
        bool free_unlocked(vaddr_t vaddr) {
            const uint32_t page = vaddr_to_page(vaddr);

            if (page >= MAX_PAGES) {
                return false;
            }

            if (!g_pages[page].in_use) {
                return false;
            }

            const uint32_t alloc_id = g_pages[page].alloc_id;

            if (alloc_id == 0) {
                return false;
            }

            for (uint32_t i = page; i < MAX_PAGES; ++i) {
                if (!g_pages[i].in_use || g_pages[i].alloc_id != alloc_id) {
                    break;
                }

                g_pages[i].in_use = false;
                g_pages[i].owner_pid = 0;
                g_pages[i].alloc_id = 0;
            }

            return true;
        }

        // Returns the number of free pages without acquiring the mutex
        uint32_t get_free_pages_unlocked() {
            uint32_t count = 0;

            for (uint32_t i = 0; i < MAX_PAGES; ++i) {
                if (!g_pages[i].in_use) {
                    ++count;
                }
            }

            return count;
        }

    } // namespace

    void init() {
        std::lock_guard<std::mutex> lock(g_memory_mutex);

        std::memset(g_heap, 0, sizeof(g_heap));

        for (uint32_t i = 0; i < MAX_PAGES; ++i) {
            g_pages[i].in_use = false;
            g_pages[i].owner_pid = 0;
            g_pages[i].alloc_id = 0;
        }

        g_next_alloc_id = 1;
    }

    vaddr_t alloc(pid_t pid, uint32_t num_pages) {
        std::lock_guard<std::mutex> lock(g_memory_mutex);

        if (num_pages == 0 || num_pages > MAX_PAGES) {
            return INVALID_VADDR;
        }

        uint32_t start = 0;
        uint32_t count = 0;

        for (uint32_t i = 0; i < MAX_PAGES; ++i) {
            if (!g_pages[i].in_use) {
                if (count == 0) {
                    start = i;
                }

                ++count;

                if (count == num_pages) {
                    uint32_t alloc_id = g_next_alloc_id++;

                    // Wrap around, skip zero (reserved for "no alloc")
                    if (g_next_alloc_id == 0) {
                        g_next_alloc_id = 1;
                    }

                    for (uint32_t j = start; j < start + num_pages; ++j) {
                        g_pages[j].in_use = true;
                        g_pages[j].owner_pid = pid;
                        g_pages[j].alloc_id = alloc_id;
                    }

                    return VADDR_BASE + start * PAGE_SIZE;
                }
            }
            else {
                count = 0;
            }
        }

        return INVALID_VADDR;
    }

    bool free(vaddr_t vaddr) {
        std::lock_guard<std::mutex> lock(g_memory_mutex);
        return free_unlocked(vaddr);
    }

    uint32_t free_all(pid_t pid) {
        std::lock_guard<std::mutex> lock(g_memory_mutex);

        uint32_t freed = 0;

        for (uint32_t i = 0; i < MAX_PAGES; ++i) {
            if (g_pages[i].in_use && g_pages[i].owner_pid == pid) {
                g_pages[i].in_use = false;
                g_pages[i].owner_pid = 0;
                g_pages[i].alloc_id = 0;
                ++freed;
            }
        }

        return freed;
    }

    Status free_for_pid(pid_t pid, vaddr_t vaddr) {
        std::lock_guard<std::mutex> lock(g_memory_mutex);

        const uint32_t page = vaddr_to_page(vaddr);

        if (page >= MAX_PAGES) {
            return Status::InvalidArg;
        }

        if (!g_pages[page].in_use) {
            return Status::InvalidArg;
        }

        if (g_pages[page].owner_pid != pid) {
            return Status::AccessDenied;
        }

        if (!free_unlocked(vaddr)) {
            return Status::InvalidArg;
        }

        return Status::OK;
    }

    Status write(pid_t pid, vaddr_t vaddr, const void* data, uint32_t size) {
        std::lock_guard<std::mutex> lock(g_memory_mutex);

        if (data == nullptr || size == 0) {
            return Status::InvalidArg;
        }

        if (!check_access(pid, vaddr, size)) {
            return Status::AccessDenied;
        }

        uint32_t offset = 0;
        if (!vaddr_to_offset(vaddr, offset)) {
            return Status::InvalidArg;
        }

        std::memcpy(g_heap + offset, data, size);
        return Status::OK;
    }

    Status read(pid_t pid, vaddr_t vaddr, void* buffer, uint32_t size) {
        std::lock_guard<std::mutex> lock(g_memory_mutex);

        if (buffer == nullptr || size == 0) {
            return Status::InvalidArg;
        }

        if (!check_access(pid, vaddr, size)) {
            return Status::AccessDenied;
        }

        uint32_t offset = 0;
        if (!vaddr_to_offset(vaddr, offset)) {
            return Status::InvalidArg;
        }

        std::memcpy(buffer, g_heap + offset, size);
        return Status::OK;
    }

    uint32_t get_total_pages() {
        // No lock needed: MAX_PAGES is a compile-time constant
        return MAX_PAGES;
    }

    uint32_t get_free_pages() {
        std::lock_guard<std::mutex> lock(g_memory_mutex);
        return get_free_pages_unlocked();
    }

    uint32_t get_used_pages() {
        std::lock_guard<std::mutex> lock(g_memory_mutex);
        return MAX_PAGES - get_free_pages_unlocked();
    }

    uint32_t get_pages_for_pid(pid_t pid) {
        std::lock_guard<std::mutex> lock(g_memory_mutex);

        uint32_t count = 0;

        for (uint32_t i = 0; i < MAX_PAGES; ++i) {
            if (g_pages[i].in_use && g_pages[i].owner_pid == pid) {
                ++count;
            }
        }

        return count;
    }

    uint8_t* get_ptr(pid_t pid, vaddr_t vaddr) {
        std::lock_guard<std::mutex> lock(g_memory_mutex);

        const uint32_t page = vaddr_to_page(vaddr);

        if (page >= MAX_PAGES) {
            return nullptr;
        }

        if (!g_pages[page].in_use || g_pages[page].owner_pid != pid) {
            return nullptr;
        }

        uint32_t offset = 0;
        if (!vaddr_to_offset(vaddr, offset)) {
            return nullptr;
        }

        return g_heap + offset;
    }

} // namespace kernel::memory