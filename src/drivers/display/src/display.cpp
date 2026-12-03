#include "display/api.h"
#include <d3d11.h>
#include <string>

namespace display {

    static HWND g_hwnd = nullptr;
    static int g_width = 0;
    static int g_height = 0;
    static ID3D11Device* g_pd3dDevice = nullptr;
    static ID3D11DeviceContext* g_pd3dContext = nullptr;
    static IDXGISwapChain* g_pSwapChain = nullptr;
    static ID3D11RenderTargetView* g_pRenderView = nullptr;

    LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        switch (msg) {
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }

        return DefWindowProc(hWnd, msg, wParam, lParam);
    }

    bool Init(HINSTANCE hInstance, int width, int height) {
        g_width = width;
        g_height = height;

        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(WNDCLASSEXW);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hInstance;
        wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = L"OSFS_Display_Window";
        RegisterClassExW(&wc);

        g_hwnd = CreateWindowExW(
            0,
            L"OSFS_Display_Window",
            L"OSFS",
            WS_OVERLAPPEDWINDOW,
            100,
            100,
            width,
            height,
            nullptr,
            nullptr,
            hInstance,
            nullptr
        );

        if (!g_hwnd) {
            return false;
        }

        DXGI_SWAP_CHAIN_DESC sd = {};
        sd.BufferCount = 1;
        sd.BufferDesc.Width = width;
        sd.BufferDesc.Height = height;
        sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.BufferDesc.RefreshRate.Numerator = 60;
        sd.BufferDesc.RefreshRate.Denominator = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.OutputWindow = g_hwnd;
        sd.SampleDesc.Count = 1;
        sd.Windowed = TRUE;

        D3D_FEATURE_LEVEL featureLevel;
        HRESULT hr = D3D11CreateDeviceAndSwapChain(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            0,
            nullptr,
            0,
            D3D11_SDK_VERSION,
            &sd,
            &g_pSwapChain,
            &g_pd3dDevice,
            &featureLevel,
            &g_pd3dContext
        );

        if (FAILED(hr)) {
            return false;
        }

        ID3D11Texture2D* pBackBuffer = nullptr;
        g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
        if (pBackBuffer) {
            g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_pRenderView);
            pBackBuffer->Release();
        }

        ShowWindow(g_hwnd, SW_SHOWDEFAULT);
        UpdateWindow(g_hwnd);

        return true;
    }

    void Shutdown() {
        if (g_pRenderView) {
            g_pRenderView->Release();
            g_pRenderView = nullptr;
        }
        if (g_pSwapChain) {
            g_pSwapChain->Release();
            g_pSwapChain = nullptr;
        }
        if (g_pd3dContext) {
            g_pd3dContext->Release();
            g_pd3dContext = nullptr;
        }
        if (g_pd3dDevice) {
            g_pd3dDevice->Release();
            g_pd3dDevice = nullptr;
        }
        if (g_hwnd) {
            DestroyWindow(g_hwnd);
            g_hwnd = nullptr;
        }
    }

    HWND GetHwnd() {
        return g_hwnd;
    }
    int GetWidth() {
        return g_width;
    }
    int GetHeight() {
        return g_height;
    }

    ID3D11Device* GetDevice() {
        return g_pd3dDevice;
    }
    ID3D11DeviceContext* GetContext() {
        return g_pd3dContext;
    }

    void BeginFrame() {
        if (g_pd3dContext && g_pRenderView) {
            g_pd3dContext->OMSetRenderTargets(1, &g_pRenderView, nullptr);
        }
    }

    void EndFrame() {
        if (g_pSwapChain) {
            g_pSwapChain->Present(1, 0);
        }
    }

    void Clear(float r, float g, float b, float a) {
        if (g_pd3dContext && g_pRenderView) {
            const float color[4] = { r, g, b, a };
            g_pd3dContext->ClearRenderTargetView(g_pRenderView, color);
        }
    }

} // namespace display