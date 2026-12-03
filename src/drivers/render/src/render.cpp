#include "render/api.h"
#include <d2d1.h>
#include <dwrite.h>
#include <string>

namespace render {

    // ---------- global state ----------
    static ID2D1Factory* g_pD2DFactory = nullptr;
    static ID2D1HwndRenderTarget* g_pRenderTarget = nullptr;
    static IDWriteFactory* g_pDWriteFactory = nullptr;
    static IDWriteTextFormat* g_pTextFormat = nullptr;

    // ---------- helpers ----------
    namespace {

        std::wstring Utf8ToWide(const char* text) {
            if (!text) {
                return L"";
            }

            int len = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
            if (len <= 1) {
                return L""; // len includes null terminator
            }

            std::wstring w(len - 1, L'\0'); // reserve without null
            MultiByteToWideChar(CP_UTF8, 0, text, -1, &w[0], len);

            return w;
        }

        ID2D1SolidColorBrush* CreateBrush(Color color) {
            if (!g_pRenderTarget) {
                return nullptr;
            }

            ID2D1SolidColorBrush* brush = nullptr;
            g_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(color.r, color.g, color.b, color.a), &brush);

            return brush;
        }

        void BeginDraw() {
            if (g_pRenderTarget) {
                g_pRenderTarget->BeginDraw();
            }
        }

        void EndDraw() {
            if (g_pRenderTarget) {
                g_pRenderTarget->EndDraw();
            }
        }

    } // namespace

    // ---------- public API ----------

    bool Init(HWND hwnd, int width, int height) {
        HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&g_pD2DFactory));
        if (FAILED(hr)) {
            return false;
        }

        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE)
        );

        D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps =
            D2D1::HwndRenderTargetProperties(hwnd, D2D1::SizeU(width, height));

        hr = g_pD2DFactory->CreateHwndRenderTarget(props, hwndProps, &g_pRenderTarget);
        if (FAILED(hr)) {
            return false;
        }

        hr = DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED,
            __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(&g_pDWriteFactory)
        );
        if (FAILED(hr)) {
            return false;
        }

        hr = g_pDWriteFactory->CreateTextFormat(
            L"Consolas",
            nullptr,
            DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            18.0f,
            L"",
            &g_pTextFormat
        );
        if (FAILED(hr)) {
            return false;
        }

        return true;
    }

    void Shutdown() {
        if (g_pTextFormat) {
            g_pTextFormat->Release();
            g_pTextFormat = nullptr;
        }
        if (g_pDWriteFactory) {
            g_pDWriteFactory->Release();
            g_pDWriteFactory = nullptr;
        }
        if (g_pRenderTarget) {
            g_pRenderTarget->Release();
            g_pRenderTarget = nullptr;
        }
        if (g_pD2DFactory) {
            g_pD2DFactory->Release();
            g_pD2DFactory = nullptr;
        }
    }

    void DrawRect(int x, int y, int w, int h, Color color) {
        BeginDraw();

        ID2D1SolidColorBrush* brush = CreateBrush(color);
        if (!brush) {
            EndDraw();
            return;
        }

        FLOAT left = static_cast<FLOAT>(x);
        FLOAT top = static_cast<FLOAT>(y);
        FLOAT right = static_cast<FLOAT>(x + w);
        FLOAT bottom = static_cast<FLOAT>(y + h);
        D2D1_RECT_F rect = D2D1::RectF(left, top, right, bottom);

        g_pRenderTarget->FillRectangle(&rect, brush);
        brush->Release();
        EndDraw();
    }

    void DrawLine(int x1, int y1, int x2, int y2, Color color) {
        BeginDraw();

        ID2D1SolidColorBrush* brush = CreateBrush(color);
        if (!brush) {
            EndDraw();
            return;
        }

        FLOAT fx1 = static_cast<FLOAT>(x1);
        FLOAT fy1 = static_cast<FLOAT>(y1);
        FLOAT fx2 = static_cast<FLOAT>(x2);
        FLOAT fy2 = static_cast<FLOAT>(y2);
        D2D1_POINT_2F start = D2D1::Point2F(fx1, fy1);
        D2D1_POINT_2F end = D2D1::Point2F(fx2, fy2);

        g_pRenderTarget->DrawLine(start, end, brush);
        brush->Release();
        EndDraw();
    }

    void DrawString(int x, int y, const char* text, Color color, int fontSize) {
        if (!g_pTextFormat) {
            return;
        }

        BeginDraw();

        ID2D1SolidColorBrush* brush = CreateBrush(color);
        if (!brush) {
            EndDraw();
            return;
        }

        // 1. Convert text to wide string
        std::wstring wideText = Utf8ToWide(text);

        // 2. Build layout rectangle
        FLOAT left = static_cast<FLOAT>(x);
        FLOAT top = static_cast<FLOAT>(y);
        FLOAT right = left + 10000.0f; // wide enough for any text
        FLOAT bottom = top + 10000.0f;
        D2D1_RECT_F layout = D2D1::RectF(left, top, right, bottom);

        // 3. Draw
        UINT32 textSize = static_cast<UINT32>(wideText.size());
        g_pRenderTarget->DrawTextW(
            wideText.c_str(), textSize, g_pTextFormat, &layout, brush, D2D1_DRAW_TEXT_OPTIONS_NONE
        );

        brush->Release();
        EndDraw();
    }

} // namespace render