#pragma once
#include <windows.h>
#include <cstdint>

#ifdef OSGDI_EXPORTS
#define OSGDI_API __declspec(dllexport)
#else
#define OSGDI_API __declspec(dllimport)
#endif

namespace osgdi {

    using HWNDGDI = int;

    enum class WindowStyle : uint32_t {
        None = 0,
        Caption = 1 << 0,
        Resizable = 1 << 1,
        CloseBox = 1 << 2,
        Default = Caption | Resizable | CloseBox
    };

    struct Rect {
        int x, y, w, h;
    };

    struct WindowCallbacks {
        void (*onClose)(HWNDGDI hwnd);
        void (*onResize)(HWNDGDI hwnd, int width, int height);
    };

    enum class EventType : uint32_t {
        None,
        KeyDown,
        MouseMove,
        MouseButton,
        WindowClose,
    };

    struct Event {
        EventType type;
        HWNDGDI   hwnd;
        uint32_t  param1;
        uint32_t  param2;
    };

    // Init / Shutdown
    OSGDI_API bool Init(HWND hostWindow, int width, int height);
    OSGDI_API void Shutdown();

    // Window management
    OSGDI_API HWNDGDI CreateWindowGDI(
        const char* title,
        int x, int y, int w, int h,
        WindowStyle style,
        const WindowCallbacks* callbacks);

    OSGDI_API void DestroyWindowGDI(HWNDGDI hwnd);

    // Drawing (will be replaced by Nuklear later)
    OSGDI_API void BeginDrawWindow(HWNDGDI hwnd);
    OSGDI_API void EndDrawWindow(HWNDGDI hwnd);
    OSGDI_API void DrawWindowText(HWNDGDI hwnd, const char* text, int x, int y);
    OSGDI_API void DrawWindowRect(HWNDGDI hwnd, int x, int y, int w, int h, uint32_t color);
    OSGDI_API void DrawWindowLine(HWNDGDI hwnd, int x1, int y1, int x2, int y2, uint32_t color);

    // Event handling
    OSGDI_API bool PollEvent(Event* event);

} // namespace osgdi