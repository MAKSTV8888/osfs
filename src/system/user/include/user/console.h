#pragma once
#include "types.h"

namespace user::console {
    USER_API void writeln(const char* text);
    USER_API void write(const char* text);
    USER_API int  readln(char* buffer, uint32_t size);
    USER_API void clear();
}