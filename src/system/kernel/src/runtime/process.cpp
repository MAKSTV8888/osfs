#include <kernel/process.h>
#include <kernel/handle.h>
#include <kernel/memory.h>
#include <kernel/log.h>
#include <kernel/kernel.h>

#include <runtime/api.h>

#include <shared/app_format.h>

#include <vector>
#include <cstring>
#include <mutex>

#include <Windows.h>

namespace kernel {

    namespace {

        // ==================== INTERNAL PROCESS STRUCT ====================

        // Full process data, never exposed outside this file
        struct Process {
            bool            in_use;
            pid_t           pid;
            ProcessState    state;
            ProcessLevel    level;
            char            name[64];

            memory::vaddr_t stack_base;
            uint32_t        stack_pages;
            memory::vaddr_t stack_top;

            memory::vaddr_t code_base;
            uint32_t        code_pages;
            uint32_t        code_size;

            uint32_t        exit_code;

            memory::vaddr_t data_base;
            uint32_t        data_pages;

            HANDLE          thread_handle;
            DWORD           thread_id;
        };

        // ==================== STATE ====================

        Process    g_processes[MAX_PROCESSES]{};
        std::mutex g_process_mutex;

        // Each thread knows its own pid
        thread_local pid_t g_current_pid = INVALID_PID;

        // ==================== HELPERS ====================

        // Copies a name string safely into a fixed buffer
        void copy_name(char* dest, const char* src, size_t dest_size) {
            size_t len = 0;

            while (len < dest_size - 1 && src[len] != '\0') {
                ++len;
            }

            std::memcpy(dest, src, len);
            dest[len] = '\0';
        }

        // Resets a process slot to its default state
        void reset_process(Process& proc) {
            proc.in_use = false;
            proc.pid = INVALID_PID;
            proc.state = ProcessState::Empty;
            proc.level = ProcessLevel::User;
            proc.name[0] = '\0';
            proc.stack_base = memory::INVALID_VADDR;
            proc.stack_pages = 0;
            proc.stack_top = memory::INVALID_VADDR;
            proc.code_base = memory::INVALID_VADDR;
            proc.code_pages = 0;
            proc.exit_code = 0;
            proc.code_size = 0;
            proc.data_base = memory::INVALID_VADDR;
            proc.data_pages = 0;
            proc.thread_handle = NULL;
            proc.thread_id = 0;
        }

        // Fills a ProcessInfo from an internal Process
        void fill_process_info(const Process& proc, ProcessInfo& info) {
            info.pid = proc.pid;
            info.state = proc.state;
            info.level = proc.level;
            info.stack_base = proc.stack_base;
            info.stack_pages = proc.stack_pages;
            info.stack_top = proc.stack_top;
            info.code_base = proc.code_base;
            info.code_pages = proc.code_pages;
            info.code_size = proc.code_size;
            info.exit_code = proc.exit_code;
            info.data_base = proc.data_base;
            info.data_pages = proc.data_pages;

            std::memcpy(info.name, proc.name, sizeof(info.name));
        }

        // Returns a pointer to a process without locking
        // Must be called with g_process_mutex held
        Process* get_unlocked(pid_t pid) {
            if (pid >= MAX_PROCESSES) {
                return nullptr;
            }

            if (!g_processes[pid].in_use) {
                return nullptr;
            }

            return &g_processes[pid];
        }

        // VM syscall bridge
        int32_t vm_syscall_bridge(
            int32_t syscall_id,
            int32_t* args,
            uint32_t arg_count,
            void* user_data,
            uint8_t* memory_base,
            uint32_t memory_size
        ) {
            (void)user_data;

            switch (syscall_id) {
            case 1: { // print_string
                if (arg_count < 1 || args == nullptr) {
                    return -1;
                }

                const int32_t addr = args[0];

                if (addr < 0 || memory_base == nullptr) {
                    return -1;
                }

                if (static_cast<uint32_t>(addr) >= memory_size) {
                    return -1;
                }

                const char* str = reinterpret_cast<const char*>(memory_base + addr);
                return (kernel::console_write(str) == Status::OK) ? 0 : -1;
            }

            default:
                return -1;
            }
        }

        // Thread entry point for process execution
        DWORD WINAPI ProcessThread(LPVOID param);

    } // namespace

    // ==================== INITIALIZATION ====================

    void process_table_init() {
        std::lock_guard<std::mutex> lock(g_process_mutex);

        for (uint32_t i = 0; i < MAX_PROCESSES; ++i) {
            reset_process(g_processes[i]);
        }

        // Create kernel process at slot 0
        g_processes[0].in_use = true;
        g_processes[0].pid = KERNEL_PID;
        g_processes[0].state = ProcessState::Running;
        g_processes[0].level = ProcessLevel::Kernel;

        copy_name(g_processes[0].name, "kernel", sizeof(g_processes[0].name));

        g_current_pid = KERNEL_PID;

        log::info("process", "process table initialized");
    }

    // ==================== LIFECYCLE ====================

    pid_t process_create(const char* name, ProcessLevel level) {
        std::lock_guard<std::mutex> lock(g_process_mutex);

        if (name == nullptr) {
            return INVALID_PID;
        }

        for (uint32_t i = 1; i < MAX_PROCESSES; ++i) {
            if (!g_processes[i].in_use) {
                const pid_t pid = static_cast<pid_t>(i);

                // Allocate stack (outside lock would be better, but acceptable for now)
                memory::vaddr_t stack_base = memory::alloc(pid, DEFAULT_STACK_PAGES);

                if (stack_base == memory::INVALID_VADDR) {
                    log::error("process", "failed to allocate stack");
                    return INVALID_PID;
                }
                
                // Allocate default data/heap region for the process
                memory::vaddr_t data_base = memory::alloc(pid, DEFAULT_DATA_PAGES);

                if (data_base == memory::INVALID_VADDR) {
                    memory::free_all(pid);
                    log::error("process", "failed to allocate data region");
                    return INVALID_PID;
                }

                g_processes[i].in_use = true;
                g_processes[i].pid = pid;
                g_processes[i].state = ProcessState::Created;
                g_processes[i].level = level;
                g_processes[i].stack_base = stack_base;
                g_processes[i].stack_pages = DEFAULT_STACK_PAGES;
                g_processes[i].stack_top = stack_base + DEFAULT_STACK_PAGES * memory::PAGE_SIZE;
                g_processes[i].code_base = memory::INVALID_VADDR;
                g_processes[i].code_pages = 0;
                g_processes[i].code_size = 0;
                g_processes[i].exit_code = 0;
                g_processes[i].data_base = data_base;
                g_processes[i].data_pages = DEFAULT_DATA_PAGES;
                g_processes[i].thread_handle = NULL;
                g_processes[i].thread_id = 0;

                copy_name(g_processes[i].name, name, sizeof(g_processes[i].name));

                log::info("process", "process created");
                return pid;
            }
        }

        log::error("process", "process table full");
        return INVALID_PID;
    }

    bool process_kill(pid_t pid) {
        HANDLE thread_handle = NULL;

        // Mark as stopping and grab thread handle
        {
            std::lock_guard<std::mutex> lock(g_process_mutex);

            if (pid == KERNEL_PID || pid >= MAX_PROCESSES || !g_processes[pid].in_use) {
                return false;
            }

            g_processes[pid].state = ProcessState::Stopping;
            thread_handle = g_processes[pid].thread_handle;
        }

        // Wait for thread outside of lock
        if (thread_handle != NULL) {
            DWORD wait_result = WaitForSingleObject(thread_handle, 5000);

            if (wait_result == WAIT_TIMEOUT) {
                TerminateThread(thread_handle, 1);
                log::warn("process", "thread terminated forcefully");
            }

            CloseHandle(thread_handle);
        }

        // Clean up resources under lock
        {
            std::lock_guard<std::mutex> lock(g_process_mutex);

            handle_close_all_for_pid(pid);
            memory::free_all(pid);

            reset_process(g_processes[pid]);
        }

        log::info("process", "process killed");
        return true;
    }

    bool process_start(pid_t pid) {
        std::lock_guard<std::mutex> lock(g_process_mutex);

        Process* proc = get_unlocked(pid);

        if (proc == nullptr || proc->state != ProcessState::Created) {
            return false;
        }

        proc->state = ProcessState::Running;

        HANDLE thread_handle = CreateThread(
            NULL,
            0,
            ProcessThread,
            reinterpret_cast<LPVOID>(static_cast<uintptr_t>(pid)),
            0,
            &proc->thread_id
        );

        if (thread_handle == NULL) {
            proc->state = ProcessState::Stopped;
            log::error("process", "failed to create thread");
            return false;
        }

        proc->thread_handle = thread_handle;
        log::info("process", "process started");
        return true;
    }

    bool process_wait(pid_t pid, uint32_t& exit_code) {
        HANDLE thread_handle = NULL;

        // Get thread handle under lock
        {
            std::lock_guard<std::mutex> lock(g_process_mutex);

            Process* proc = get_unlocked(pid);
            if (proc == nullptr) {
                return false;
            }

            thread_handle = proc->thread_handle;
        }

        // Wait outside of lock
        if (thread_handle != NULL) {
            WaitForSingleObject(thread_handle, INFINITE);
            CloseHandle(thread_handle);

            std::lock_guard<std::mutex> lock(g_process_mutex);

            if (pid < MAX_PROCESSES) {
                g_processes[pid].thread_handle = NULL;
            }
        }

        // Read exit code
        {
            std::lock_guard<std::mutex> lock(g_process_mutex);

            Process* proc = get_unlocked(pid);
            if (proc == nullptr) {
                return false;
            }

            if (proc->state != ProcessState::Stopped) {
                return false;
            }

            exit_code = proc->exit_code;
        }

        process_kill(pid);
        return true;
    }

    Status process_load_code(pid_t pid, const void* code, uint32_t size) {
        if (code == nullptr || size == 0) {
            return Status::InvalidArg;
        }

        {
            std::lock_guard<std::mutex> lock(g_process_mutex);

            Process* proc = get_unlocked(pid);
            if (proc == nullptr) {
                return Status::NotFound;
            }

            if (proc->state != ProcessState::Created) {
                return Status::InvalidArg;
            }

            if (proc->code_base != memory::INVALID_VADDR || proc->code_pages != 0) {
                return Status::AlreadyExists;
            }
        }

        const uint32_t num_pages = (size + memory::PAGE_SIZE - 1) / memory::PAGE_SIZE;
        const memory::vaddr_t code_base = memory::alloc(pid, num_pages);

        if (code_base == memory::INVALID_VADDR) {
            log::error("process", "failed to allocate code pages");
            return Status::OutOfMemory;
        }

        if (memory::write(pid, code_base, code, size) != Status::OK) {
            memory::free_for_pid(pid, code_base);
            log::error("process", "failed to write code to process memory");
            return Status::IOError;
        }

        {
            std::lock_guard<std::mutex> lock(g_process_mutex);

            Process* proc = get_unlocked(pid);
            if (proc == nullptr) {
                memory::free_for_pid(pid, code_base);
                return Status::NotFound;
            }

            proc->code_base = code_base;
            proc->code_pages = num_pages;
            proc->code_size = size;
        }

        return Status::OK;
    }

    // ==================== QUERIES ====================

    pid_t process_current() {
        return g_current_pid;
    }

    void process_set_current(pid_t pid) {
        if (pid >= MAX_PROCESSES) {
            return;
        }

        std::lock_guard<std::mutex> lock(g_process_mutex);

        if (!g_processes[pid].in_use) {
            return;
        }

        g_current_pid = pid;
    }

    bool process_get_info(pid_t pid, ProcessInfo& out_info) {
        std::lock_guard<std::mutex> lock(g_process_mutex);

        const Process* proc = get_unlocked(pid);
        if (proc == nullptr) {
            return false;
        }

        fill_process_info(*proc, out_info);
        return true;
    }

    bool process_exists(pid_t pid) {
        std::lock_guard<std::mutex> lock(g_process_mutex);
        return get_unlocked(pid) != nullptr;
    }

    ProcessState process_get_state(pid_t pid) {
        std::lock_guard<std::mutex> lock(g_process_mutex);

        const Process* proc = get_unlocked(pid);
        if (proc == nullptr) {
            return ProcessState::Empty;
        }

        return proc->state;
    }

    // ==================== THREAD ENTRY ====================

    namespace {

        DWORD WINAPI ProcessThread(LPVOID param) {
            const pid_t pid = static_cast<pid_t>(reinterpret_cast<uintptr_t>(param));

            g_current_pid = pid;

            // Read process info under lock
            memory::vaddr_t code_base;
            uint32_t code_pages;
            uint32_t code_size;
            memory::vaddr_t data_base;
            uint32_t data_pages;

            {
                std::lock_guard<std::mutex> lock(g_process_mutex);

                const Process* proc = get_unlocked(pid);
                if (proc == nullptr) {
                    return 1;
                }

                code_base = proc->code_base;
                code_pages = proc->code_pages;
                code_size = proc->code_size;
                data_base = proc->data_base;
                data_pages = proc->data_pages;
            }

            // Read code image from process memory
            const uint32_t code_alloc_size = code_pages * memory::PAGE_SIZE;
            std::vector<uint8_t> code(code_alloc_size);

            if (memory::read(pid, code_base, code.data(), code_alloc_size) != Status::OK) {
                log::error("process", "cannot read code from memory");

                std::lock_guard<std::mutex> lock(g_process_mutex);
                g_processes[pid].exit_code = 1;
                g_processes[pid].state = ProcessState::Stopped;
                return 1;
            }

            if (code_size == 0) {
                log::error("process", "code is empty");

                std::lock_guard<std::mutex> lock(g_process_mutex);
                g_processes[pid].exit_code = 1;
                g_processes[pid].state = ProcessState::Stopped;
                return 1;
            }

            uint8_t* data_ptr = memory::get_ptr(pid, data_base);
            uint32_t data_size = data_pages * memory::PAGE_SIZE;

            // The process memory already contains runtime image bytes,
            // not the whole .app file.
            runtime::VMConfig vm_config = runtime::create_default_config();
            vm_config.syscall_handler = vm_syscall_bridge;
            vm_config.user_data = reinterpret_cast<void*>(static_cast<uintptr_t>(pid));
            vm_config.memory_base = data_ptr;
            vm_config.memory_size = data_size;

            runtime::ExecResult exec_result =
                runtime::execute_image(code.data(), code_size, vm_config);

            uint32_t result_exit_code = 0;

            if (exec_result.success) {
                result_exit_code = static_cast<uint32_t>(exec_result.exit_code);
                log::info("process", "process execution finished");
            }
            else {
                result_exit_code = static_cast<uint32_t>(exec_result.error_code);
                log::error("process", "vm execution failed");
            }

            {
                std::lock_guard<std::mutex> lock(g_process_mutex);

                Process* proc = get_unlocked(pid);
                if (proc != nullptr) {
                    proc->exit_code = result_exit_code;
                    proc->state = ProcessState::Stopped;
                }
            }

            return 0;
        }

    } // namespace

} // namespace kernel