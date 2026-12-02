#pragma once
#include <windows.h>
#include <cstdint>
#include <d3d11.h>

#ifdef DISPLAY_EXPORTS
#define DISPLAY_API __declspec(dllexport)
#else
#define DISPLAY_API __declspec(dllimport)
#endif

namespace display {

    // Initialize the display driver and create the main window
    DISPLAY_API bool Init(HINSTANCE hInstance, int width, int height);

    // Clean up all resources
    DISPLAY_API void Shutdown();

    // Get the window handle
    DISPLAY_API HWND GetHwnd();

    // Get current window dimensions
    DISPLAY_API int GetWidth();
    DISPLAY_API int GetHeight();

    // Get the D3D11 device and context (for use by other drivers)
    DISPLAY_API ID3D11Device* GetDevice();
    DISPLAY_API ID3D11DeviceContext* GetContext();

    // Begin a new frame
    DISPLAY_API void BeginFrame();

    // End the current frame and present to screen
    DISPLAY_API void EndFrame();

    // Clear the back buffer with a solid color
    DISPLAY_API void Clear(float r, float g, float b, float a);

} // namespace display