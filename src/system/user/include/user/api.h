#pragma once
#include "types.h"

namespace user::system {

    USER_API bool is_ready();
    USER_API Status get_system_info(SystemInfo& info);

} // namespace user::system