#include <user/api.h>
#include <user/filesystem.h>
#include <user/process.h>

#include <kernel/kernel.h>

#include <iostream>
#include <string>
#include <sstream>
#include <vector>
#include <windows.h>

namespace {

    std::vector<std::string> split(const std::string& line) {
        std::vector<std::string> tokens;
        std::istringstream stream(line);
        std::string token;

        while (stream >> token) {
            tokens.push_back(token);
        }

        return tokens;
    }

    const char* type_str(user::FileType type) {
        switch (type) {
        case user::FileType::File:
            return "FILE";
        case user::FileType::Directory:
            return "DIR ";
        default:
            return "??? ";
        }
    }

    void cmd_ls(const std::vector<std::string>& args) {
        const char* path = (args.size() >= 2) ? args[1].c_str() : "/";

        user::DirEntry entries[64]{};
        uint32_t count = 0;

        if (user::filesystem::list_dir(path, entries, 64, &count) != user::Status::OK) {
            std::cout << "ls: failed\n";
            return;
        }

        if (count == 0) {
            std::cout << "(empty)\n";
            return;
        }

        for (uint32_t i = 0; i < count; ++i) {
            std::cout << type_str(entries[i].type) << "  " << entries[i].size << "\t" << entries[i].name
                      << "\n";
        }
    }

    void cmd_mkdir(const std::vector<std::string>& args) {
        if (args.size() < 2) {
            std::cout << "usage: mkdir <path>\n";
            return;
        }
        if (user::filesystem::create_dir(args[1].c_str()) != user::Status::OK) {
            std::cout << "mkdir: failed\n";
        }
    }

    void cmd_touch(const std::vector<std::string>& args) {
        if (args.size() < 2) {
            std::cout << "usage: touch <path>\n";
            return;
        }
        if (user::filesystem::create_file(args[1].c_str()) != user::Status::OK) {
            std::cout << "touch: failed\n";
        }
    }

    void cmd_write(const std::vector<std::string>& args) {
        if (args.size() < 3) {
            std::cout << "usage: write <path> <text>\n";
            return;
        }
        std::string text;
        for (size_t i = 2; i < args.size(); ++i) {
            if (i > 2) {
                text += " ";
            }
            text += args[i];
        }
        if (user::filesystem::write_file(args[1].c_str(), text.c_str(), static_cast<uint32_t>(text.size())) !=
            user::Status::OK) {
            std::cout << "write: failed\n";
        }
    }

    void cmd_read(const std::vector<std::string>& args) {
        if (args.size() < 2) {
            std::cout << "usage: read <path>\n";
            return;
        }
        char buffer[49152]{};
        uint32_t bytes_read = 0;
        if (user::filesystem::read_file(args[1].c_str(), buffer, sizeof(buffer) - 1, &bytes_read) !=
            user::Status::OK) {
            std::cout << "read: failed\n";
            return;
        }
        buffer[bytes_read] = '\0';
        std::cout << buffer << "\n";
    }

    void cmd_rm(const std::vector<std::string>& args) {
        if (args.size() < 2) {
            std::cout << "usage: rm <path>\n";
            return;
        }
        if (user::filesystem::remove(args[1].c_str()) != user::Status::OK) {
            std::cout << "rm: failed\n";
        }
    }

    void cmd_rename(const std::vector<std::string>& args) {
        if (args.size() < 3) {
            std::cout << "usage: rename <old> <new>\n";
            return;
        }
        if (user::filesystem::rename(args[1].c_str(), args[2].c_str()) != user::Status::OK) {
            std::cout << "rename: failed\n";
        }
    }

    void cmd_stat(const std::vector<std::string>& args) {
        if (args.size() < 2) {
            std::cout << "usage: stat <path>\n";
            return;
        }

        kernel::StatInfo info{};
        if (kernel::stat_file(args[1].c_str(), info) != kernel::Status::OK) {
            std::cout << "stat: failed\n";
            return;
        }

        const char* type_name = "unknown";
        if (info.type == 1) {
            type_name = "file";
        }
        if (info.type == 2) {
            type_name = "directory";
        }

        std::cout << "  path    : " << args[1] << "\n";
        std::cout << "  type    : " << type_name << "\n";
        std::cout << "  size    : " << info.size << " bytes\n";
        std::cout << "  inode   : " << info.inode_id << "\n";
        std::cout << "  blocks  : " << info.blocks << "\n";
    }

    void cmd_info(const std::vector<std::string>&) {
        user::SystemInfo info{};
        if (user::system::get_system_info(info) != user::Status::OK) {
            std::cout << "info: failed\n";
            return;
        }
        std::cout << "Volume       : " << info.volume_label << "\n";
        std::cout << "FS version   : " << info.fs_version << "\n";
        std::cout << "Total blocks : " << info.total_blocks << "\n";
        std::cout << "Free blocks  : " << info.free_blocks << "\n";
        std::cout << "Total inodes : " << info.total_inodes << "\n";
        std::cout << "Free inodes  : " << info.free_inodes << "\n";
    }

    void cmd_cls(const std::vector<std::string>&) {
        HANDLE console = GetStdHandle(STD_OUTPUT_HANDLE);
        if (console == INVALID_HANDLE_VALUE) {
            return;
        }

        CONSOLE_SCREEN_BUFFER_INFO info{};
        if (!GetConsoleScreenBufferInfo(console, &info)) {
            return;
        }

        DWORD cells = info.dwSize.X * info.dwSize.Y;
        DWORD written = 0;
        COORD origin = { 0, 0 };

        FillConsoleOutputCharacterA(console, ' ', cells, origin, &written);
        FillConsoleOutputAttribute(console, info.wAttributes, cells, origin, &written);
        SetConsoleCursorPosition(console, origin);
    }

    void cmd_help(const std::vector<std::string>&) {
        std::cout << "Commands:\n";
        std::cout << "  ls [path]              List directory\n";
        std::cout << "  mkdir <path>           Create directory\n";
        std::cout << "  touch <path>           Create file\n";
        std::cout << "  write <path> <text>    Write to file\n";
        std::cout << "  read <path>            Read file\n";
        std::cout << "  rm <path>              Remove file/dir\n";
        std::cout << "  rename <old> <new>     Rename/move\n";
        std::cout << "  stat <path>            File/dir info\n";
        std::cout << "  import <host> <img>    Import file from host\n";
        std::cout << "  export <img> <host>    Export file to host\n";
        std::cout << "  info                   System info\n";
        std::cout << "  help                   Show this\n";
        std::cout << "  exit                   Exit shell\n";
        std::cout << "  run <file.app>         Run application\n";
        std::cout << "  cls                    Clear console\n";
    }

    void cmd_run(const std::vector<std::string>& args) {
        if (args.size() < 2) {
            std::cout << "usage: run <file.app>\n";
            return;
        }

        kernel::pid_t pid = kernel::launch_app(args[1].c_str());

        if (pid == kernel::INVALID_PID) {
            std::cout << "run: failed to launch\n";
            return;
        }

        uint32_t exit_code = 0;
        if (kernel::process_wait(pid, exit_code)) {
            std::cout << "exit code: " << exit_code << "\n";
        }
        else {
            std::cout << "run: failed to wait\n";
        }
    }

    void cmd_import(const std::vector<std::string>& args) {
        if (args.size() < 3) {
            std::cout << "usage: import <host_path> <image_path>\n";
            return;
        }
        if (user::filesystem::import_file(args[1].c_str(), args[2].c_str()) != user::Status::OK) {
            std::cout << "import: failed\n";
        }
    }

    void cmd_export(const std::vector<std::string>& args) {
        if (args.size() < 3) {
            std::cout << "usage: export <image_path> <host_path>\n";
            return;
        }
        if (user::filesystem::export_file(args[1].c_str(), args[2].c_str()) != user::Status::OK) {
            std::cout << "export: failed\n";
        }
    }

} // namespace

extern "C" __declspec(dllexport) int cmd_main() {
    if (!user::system::is_ready()) {
        std::cerr << "error: kernel is not running\n";
        return 1;
    }

    user::SystemInfo info{};
    user::system::get_system_info(info);

    std::cout << "OSFS Shell [" << info.volume_label << "]\n";
    std::cout << "Type 'help' for commands.\n\n";

    std::string line;

    while (true) {
        std::cout << "osfs> ";
        if (!std::getline(std::cin, line)) {
            break;
        }

        const auto args = split(line);
        if (args.empty()) {
            continue;
        }

        const std::string& cmd = args[0];

        if (cmd == "exit") {
            break;
        }
        if (cmd == "ls") {
            cmd_ls(args);
            continue;
        }
        if (cmd == "mkdir") {
            cmd_mkdir(args);
            continue;
        }
        if (cmd == "touch") {
            cmd_touch(args);
            continue;
        }
        if (cmd == "write") {
            cmd_write(args);
            continue;
        }
        if (cmd == "read") {
            cmd_read(args);
            continue;
        }
        if (cmd == "rm") {
            cmd_rm(args);
            continue;
        }
        if (cmd == "rename") {
            cmd_rename(args);
            continue;
        }
        if (cmd == "stat") {
            cmd_stat(args);
            continue;
        }
        if (cmd == "info") {
            cmd_info(args);
            continue;
        }
        if (cmd == "help") {
            cmd_help(args);
            continue;
        }
        if (cmd == "run") {
            cmd_run(args);
            continue;
        }
        if (cmd == "import") {
            cmd_import(args);
            continue;
        }
        if (cmd == "export") {
            cmd_export(args);
            continue;
        }
        if (cmd == "cls") {
            cmd_cls(args);
            continue;
        }

        std::cout << "unknown command: " << cmd << "\n";
    }

    return 0;
}