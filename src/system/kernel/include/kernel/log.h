#pragma once

#include <kernel/types.h>

#include <cstdint>

namespace kernel::log {

    // ==================== CONSTANTS ====================

    // Maximum number of log entries stored in the ring buffer
    constexpr uint32_t MAX_LOG_ENTRIES = 2048;

    // Maximum length of a single log message
    constexpr uint32_t MAX_MESSAGE_LENGTH = 256;

    // ==================== LOG LEVELS ====================

    // Severity level of a log message
    enum class Level : uint32_t {
        // Detailed debug information (only in service mode)
        Debug = 0,

        // General information about system events
        Info = 1,

        // Potential problems that are not errors
        Warn = 2,

        // Errors that affect operation but system continues
        Error = 3,

        // Critical errors that may crash the system
        Fatal = 4
    };

    // ==================== INITIALIZATION ====================

    // Initializes the logging subsystem and clears all entries
    KERNEL_API void init();

    // ==================== CONFIGURATION ====================

    // Sets the minimum log level
    // Messages below this level are silently ignored
    KERNEL_API void set_level(Level min_level);

    // Enables or disables logging entirely
    KERNEL_API void set_enabled(bool enabled);

    // ==================== LOGGING ====================

    // Writes a debug-level message
    // Format stored: "[DEBUG] system: message"
    KERNEL_API void debug(const char* system, const char* message);

    // Writes an info-level message
    // Format stored: "[INFO] system: message"
    KERNEL_API void info(const char* system, const char* message);

    // Writes a warning-level message
    // Format stored: "[WARN] system: message"
    KERNEL_API void warn(const char* system, const char* message);

    // Writes an error-level message
    // Format stored: "[ERROR] system: message"
    KERNEL_API void error(const char* system, const char* message);

    // Writes a fatal-level message
    // Format stored: "[FATAL] system: message"
    KERNEL_API void fatal(const char* system, const char* message);

    // ==================== QUERIES ====================

    // Returns the total number of stored log entries
    KERNEL_API uint32_t get_count();

    // Retrieves a log entry as a formatted string
    // Returns false if the index is out of range
    KERNEL_API bool get_entry(uint32_t index, char* buffer, uint32_t buffer_size);

    // Clears all stored log entries
    KERNEL_API void clear();

} // namespace kernel::log