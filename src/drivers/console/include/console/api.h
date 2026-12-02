#pragma once
#include <cstdint>

#ifdef CONSOLE_EXPORTS
#define CONSOLE_API __declspec(dllexport)
#else
#define CONSOLE_API __declspec(dllimport)
#endif

namespace console {

    // Write functions return number of characters written, or -1 on error
    CONSOLE_API int write(const char* text);
    CONSOLE_API int writeln(const char* text);

    // Read line into buffer, returns length or -1
    CONSOLE_API int read(char* buffer, uint32_t size);

    // Clear console for current process
    CONSOLE_API void clear();

} // namespace console