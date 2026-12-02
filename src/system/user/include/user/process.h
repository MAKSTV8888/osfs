#pragma once
#include "types.h"
#include <kernel/process.h>

namespace user::process {

    USER_API kernel::pid_t get_pid();
    USER_API kernel::pid_t create_process(const char* path);
    USER_API bool          start_process(kernel::pid_t pid);
    USER_API bool          wait_process(kernel::pid_t pid, uint32_t& exit_code);
    USER_API bool          terminate_process(kernel::pid_t pid);
    USER_API void          exit();

}