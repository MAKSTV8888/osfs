#pragma once
#include <windows.h>
#include <cstdint>

#ifdef RENDER_EXPORTS
#define RENDER_API __declspec(dllexport)
#else
#define RENDER_API __declspec(dllimport)
#endif

namespace render {

    struct Color {
        float r, g, b, a;
    };

    // Initialize the renderer on the given window
    RENDER_API bool Init(HWND hwnd, int width, int height);

    // Clean up resources
    RENDER_API void Shutdown();

    // Draw primitives directly onto the window
    RENDER_API void DrawRect(int x, int y, int w, int h, Color color);
    RENDER_API void DrawLine(int x1, int y1, int x2, int y2, Color color);
    RENDER_API void DrawString(int x, int y, const char* text, Color color, int fontSize = 18);

} // namespace render