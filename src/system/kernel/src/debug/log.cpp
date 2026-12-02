#include <kernel/log.h>

#include <Windows.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <mutex>

namespace kernel::log {

    namespace {

        // ==================== STATE ====================

        Level      g_min_level = Level::Debug;
        bool       g_enabled = true;
        uint64_t   g_start_time = 0;
        std::mutex g_log_mutex;
        HANDLE     g_console = INVALID_HANDLE_VALUE;

        // Ring buffer for stored log entries
        struct LogEntry {
            bool     in_use;
            Level    level;
            char     system[64];
            char     message[MAX_MESSAGE_LENGTH];
        };

        LogEntry g_entries[MAX_LOG_ENTRIES]{};
        uint32_t g_write_pos = 0;
        uint32_t g_count = 0;

        // ==================== HELPERS ====================

        uint64_t elapsed_ms() {
            using namespace std::chrono;

            const uint64_t now = static_cast<uint64_t>(
                duration_cast<milliseconds>(
                    steady_clock::now().time_since_epoch()
                ).count()
                );

            return now - g_start_time;
        }

        const char* level_str(Level level) {
            switch (level) {
            case Level::Debug: return "debug";
            case Level::Info:  return "info";
            case Level::Warn:  return "warn";
            case Level::Error: return "error";
            case Level::Fatal: return "fatal";
            default:           return "?";
            }
        }

        WORD level_color(Level level) {
            switch (level) {
            case Level::Debug:
                // Dark gray
                return 8;

            case Level::Info:
                // Bright green
                return FOREGROUND_GREEN | FOREGROUND_INTENSITY;

            case Level::Warn:
                // Yellow
                return FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY;

            case Level::Error:
                // Bright red
                return FOREGROUND_RED | FOREGROUND_INTENSITY;

            case Level::Fatal:
                // Bright magenta
                return FOREGROUND_RED | FOREGROUND_BLUE | FOREGROUND_INTENSITY;

            default:
                return 7;
            }
        }

        void set_color(WORD color) {
            if (g_console != INVALID_HANDLE_VALUE) {
                SetConsoleTextAttribute(g_console, color);
            }
        }

        void reset_color() {
            // Normal white
            set_color(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
        }

        // Copies a string safely into a fixed buffer
        void copy_str(char* dest, const char* src, size_t dest_size) {
            if (src == nullptr) {
                dest[0] = '\0';
                return;
            }

            size_t len = 0;
            while (len < dest_size - 1 && src[len] != '\0') {
                ++len;
            }

            std::memcpy(dest, src, len);
            dest[len] = '\0';
        }

        // Adds an entry to the ring buffer
        // Must be called with g_log_mutex held
        void store_entry_unlocked(Level level, const char* system, const char* message) {
            LogEntry& entry = g_entries[g_write_pos];

            entry.in_use = true;
            entry.level = level;

            copy_str(entry.system, system, sizeof(entry.system));
            copy_str(entry.message, message, sizeof(entry.message));

            g_write_pos = (g_write_pos + 1) % MAX_LOG_ENTRIES;

            if (g_count < MAX_LOG_ENTRIES) {
                ++g_count;
            }
        }

        // Prints a log entry to the console with colors
        // Must be called with g_log_mutex held
        void print_entry(Level level, const char* system, const char* message) {
            const uint64_t ms = elapsed_ms();
            const uint32_t sec = static_cast<uint32_t>(ms / 1000);
            const uint32_t rem = static_cast<uint32_t>(ms % 1000);

            // Timestamp in dark gray
            set_color(8);
            std::cout << "[";

            std::cout << sec << ".";
            if (rem < 100) { std::cout << "0"; }
            if (rem < 10) { std::cout << "0"; }
            std::cout << rem;

            std::cout << "] ";

            // Level with color and right padding after the closing bracket
            set_color(level_color(level));

            const char* name = level_str(level);
            size_t name_len = 0;

            while (name[name_len] != '\0') {
                ++name_len;
            }

            std::cout << "[" << name << "]";

            while (name_len < 5) {
                std::cout << " ";
                ++name_len;
            }

            std::cout << " ";

            // System name in cyan
            set_color(FOREGROUND_BLUE | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
            std::cout << "[" << system << "] ";

            // Message in normal white
            reset_color();
            std::cout << message << "\n";

            reset_color();
        }

        // Core write function
        void write_entry(Level level, const char* system, const char* message) {
            if (!g_enabled) {
                return;
            }

            if (static_cast<uint32_t>(level) < static_cast<uint32_t>(g_min_level)) {
                return;
            }

            if (system == nullptr) {
                system = "???";
            }

            if (message == nullptr) {
                message = "";
            }

            std::lock_guard<std::mutex> lock(g_log_mutex);

            print_entry(level, system, message);
            store_entry_unlocked(level, system, message);
        }

    } // namespace

    void init() {
        using namespace std::chrono;

        const bool was_enabled = g_enabled;

        g_start_time = static_cast<uint64_t>(
            duration_cast<milliseconds>(
                steady_clock::now().time_since_epoch()
            ).count()
            );

        g_console = GetStdHandle(STD_OUTPUT_HANDLE);
        g_min_level = Level::Debug;
        g_write_pos = 0;
        g_count = 0;

        for (uint32_t i = 0; i < MAX_LOG_ENTRIES; ++i) {
            g_entries[i] = {};
        }

        g_enabled = was_enabled;

        info("log", "logging initialized");
    }

    void set_level(Level min_level) {
        std::lock_guard<std::mutex> lock(g_log_mutex);
        g_min_level = min_level;
    }

    void set_enabled(bool enabled) {
        std::lock_guard<std::mutex> lock(g_log_mutex);
        g_enabled = enabled;
    }

    void debug(const char* system, const char* message) {
        write_entry(Level::Debug, system, message);
    }

    void info(const char* system, const char* message) {
        write_entry(Level::Info, system, message);
    }

    void warn(const char* system, const char* message) {
        write_entry(Level::Warn, system, message);
    }

    void error(const char* system, const char* message) {
        write_entry(Level::Error, system, message);
    }

    void fatal(const char* system, const char* message) {
        write_entry(Level::Fatal, system, message);
    }

    uint32_t get_count() {
        std::lock_guard<std::mutex> lock(g_log_mutex);
        return g_count;
    }

    bool get_entry(uint32_t index, char* buffer, uint32_t buffer_size) {
        std::lock_guard<std::mutex> lock(g_log_mutex);

        if (index >= g_count || buffer == nullptr || buffer_size == 0) {
            return false;
        }

        uint32_t start = 0;
        if (g_count >= MAX_LOG_ENTRIES) {
            start = g_write_pos;
        }

        const uint32_t real_index = (start + index) % MAX_LOG_ENTRIES;
        const LogEntry& entry = g_entries[real_index];

        if (!entry.in_use) {
            return false;
        }

        std::snprintf(
            buffer,
            buffer_size,
            "[%s] [%s] %s",
            level_str(entry.level),
            entry.system,
            entry.message
        );

        return true;
    }

    void clear() {
        std::lock_guard<std::mutex> lock(g_log_mutex);

        for (uint32_t i = 0; i < MAX_LOG_ENTRIES; ++i) {
            g_entries[i] = {};
        }

        g_write_pos = 0;
        g_count = 0;
    }

} // namespace kernel::log