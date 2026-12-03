#include "osgdi/api.h"
#include <windows.h>
#include <cstring>

namespace osgdi {

    // ---------- internal window ----------
    struct Window {
        HWNDGDI id;
        char title[128];
        Rect rect;
        WindowStyle style;
        WindowCallbacks callbacks;
        bool inUse;
    };

    // ---------- global state ----------
    static HWND g_hostWindow = nullptr;
    static int g_hostWidth = 0;
    static int g_hostHeight = 0;
    static bool g_initialized = false;

    static constexpr int MAX_WINDOWS = 64;
    static Window g_windows[MAX_WINDOWS] = {};

    // ---------- helpers ----------
    namespace {
        int FindFreeSlot() {
            for (int i = 0; i < MAX_WINDOWS; ++i) {
                if (!g_windows[i].inUse) {
                    return i;
                }
            }
            return -1;
        }
    } // namespace

    // ---------- public API ----------
    bool Init(HWND hostWindow, int width, int height) {
        if (g_initialized) {
            return false;
        }

        g_hostWindow = hostWindow;
        g_hostWidth = width;
        g_hostHeight = height;

        for (int i = 0; i < MAX_WINDOWS; ++i) {
            g_windows[i].inUse = false;
        }

        g_initialized = true;
        return true;
    }

    void Shutdown() {
        g_initialized = false;
    }

    HWNDGDI CreateWindowGDI(
        const char* title, int x, int y, int w, int h, WindowStyle style, const WindowCallbacks* callbacks
    ) {
        if (!g_initialized) {
            return -1;
        }

        int slot = FindFreeSlot();
        if (slot < 0) {
            return -1;
        }

        HWNDGDI hwnd = slot;
        Window& win = g_windows[slot];
        win.id = hwnd;
        win.rect.x = x;
        win.rect.y = y;
        win.rect.w = w;
        win.rect.h = h;
        win.style = style;
        win.inUse = true;

        if (title) {
            std::strncpy(win.title, title, sizeof(win.title) - 1);
            win.title[sizeof(win.title) - 1] = '\0';
        }
        else {
            win.title[0] = '\0';
        }

        if (callbacks) {
            win.callbacks = *callbacks;
        }
        else {
            win.callbacks = {};
        }

        return hwnd;
    }

    void DestroyWindowGDI(HWNDGDI hwnd) {
        if (hwnd < 0 || hwnd >= MAX_WINDOWS) {
            return;
        }
        g_windows[hwnd].inUse = false;
    }

    // Drawing stubs (will be filled by Nuklear)
    void BeginDrawWindow(HWNDGDI hwnd) {
        (void)hwnd;
    }
    void EndDrawWindow(HWNDGDI hwnd) {
        (void)hwnd;
    }
    void DrawWindowText(HWNDGDI hwnd, const char* text, int x, int y) {
        (void)hwnd;
        (void)text;
        (void)x;
        (void)y;
    }
    void DrawWindowRect(HWNDGDI hwnd, int x, int y, int w, int h, uint32_t color) {
        (void)hwnd;
        (void)x;
        (void)y;
        (void)w;
        (void)h;
        (void)color;
    }
    void DrawWindowLine(HWNDGDI hwnd, int x1, int y1, int x2, int y2, uint32_t color) {
        (void)hwnd;
        (void)x1;
        (void)y1;
        (void)x2;
        (void)y2;
        (void)color;
    }

    bool PollEvent(Event* event) {
        (void)event;
        return false;
    }

} // namespace osgdi