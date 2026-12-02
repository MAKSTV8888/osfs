#pragma once

#include <windows.h>

#include <string>

namespace shared {

    inline void setup_dll_search_paths() {
        char exe_path[MAX_PATH]{};
        GetModuleFileNameA(nullptr, exe_path, MAX_PATH);

        std::string exe_dir = exe_path;
        const size_t last_sep = exe_dir.find_last_of("\\/");
        if (last_sep != std::string::npos) {
            exe_dir.resize(last_sep);
        }

        const std::string system_dir = exe_dir + "\\system";
        const std::string drivers_dir = exe_dir + "\\drivers";

        std::wstring system_dir_wide(system_dir.begin(), system_dir.end());
        std::wstring drivers_dir_wide(drivers_dir.begin(), drivers_dir.end());

        SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_SEARCH_USER_DIRS);
        AddDllDirectory(system_dir_wide.c_str());
        AddDllDirectory(drivers_dir_wide.c_str());
    }

} // namespace shared