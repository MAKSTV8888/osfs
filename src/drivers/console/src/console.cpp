#include <console/api.h>

#include <cstring>
#include <iostream>
#include <vector>

namespace console {

    constexpr uint32_t MAX_LINES = 100;
    constexpr uint32_t LINE_SIZE = 256;

    struct Line {
        char text[LINE_SIZE];
    };

    namespace {

        std::vector<Line> g_lines;
        uint32_t g_write_pos = 0;

        void add_history(const char* text) {
            if (g_lines.size() < MAX_LINES) {
                Line line{};
                std::strncpy(line.text, text, LINE_SIZE - 1);
                line.text[LINE_SIZE - 1] = '\0';
                g_lines.push_back(line);
            }
            else {
                std::strncpy(g_lines[g_write_pos].text, text, LINE_SIZE - 1);
                g_lines[g_write_pos].text[LINE_SIZE - 1] = '\0';
                g_write_pos = (g_write_pos + 1) % MAX_LINES;
            }
        }

    } // namespace

    int write(const char* text) {
        if (text == nullptr) {
            return -1;
        }
        std::cout << text;
        add_history(text);
        return static_cast<int>(std::strlen(text));
    }

    int writeln(const char* text) {
        if (text == nullptr) {
            return -1;
        }
        std::cout << text << "\n";
        add_history(text);
        return static_cast<int>(std::strlen(text)) + 1;
    }

    int read(char* buffer, uint32_t size) {
        if (buffer == nullptr || size == 0) {
            return -1;
        }
        std::cin.getline(buffer, size);
        if (std::cin.fail() && !std::cin.eof()) {
            std::cin.clear();
            std::cin.ignore(10000, '\n');
        }
        add_history(buffer);
        return static_cast<int>(std::strlen(buffer));
    }

    void clear() {
        std::cout << "\033[2J\033[H";
        g_lines.clear();
        g_write_pos = 0;
    }

} // namespace console