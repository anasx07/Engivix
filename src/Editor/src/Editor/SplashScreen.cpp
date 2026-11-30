#include "SplashScreen.h"
#include "Engivix/Core/Log.h"
#include <algorithm>
#include <vector>
#include <filesystem>
#include <thread>
#include <atomic>
#include <mutex>
#include <chrono>

#ifdef _WIN32
#include <windows.h>
#include <stb_image.h>
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "msimg32.lib")
#endif

namespace Engivix {

#ifdef _WIN32
    static HWND s_Hwnd = nullptr;
    static std::thread s_SplashThread;
    static std::atomic<bool> s_Running{false};
    static std::atomic<bool> s_WindowReady{false};
    static std::atomic<float> s_TargetProgress{0.0f};
    static float s_DisplayedProgress = 0.0f;
    static std::mutex s_StatusMutex;
    static std::string s_StatusText = "Initializing...";

    static unsigned char* s_SplashImageData = nullptr;
    static int s_SplashWidth = 0;
    static int s_SplashHeight = 0;

    static void DrawAlphaRect(HDC dstDC, int x, int y, int w, int h, COLORREF color, BYTE alpha) {
        if (w <= 0 || h <= 0) return;
        HDC tempDC = CreateCompatibleDC(dstDC);
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = 1;
        bmi.bmiHeader.biHeight = 1;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(tempDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bits) {
            BYTE r = GetRValue(color);
            BYTE g = GetGValue(color);
            BYTE b = GetBValue(color);
            BYTE* p = static_cast<BYTE*>(bits);
            p[0] = static_cast<BYTE>((b * alpha) / 255);
            p[1] = static_cast<BYTE>((g * alpha) / 255);
            p[2] = static_cast<BYTE>((r * alpha) / 255);
            p[3] = alpha;
        }
        HGDIOBJ oldBmp = SelectObject(tempDC, bmp);

        BLENDFUNCTION bf = {};
        bf.BlendOp = AC_SRC_OVER;
        bf.BlendFlags = 0;
        bf.SourceConstantAlpha = 255;
        bf.AlphaFormat = AC_SRC_ALPHA;

        AlphaBlend(dstDC, x, y, w, h, tempDC, 0, 0, 1, 1, bf);

        SelectObject(tempDC, oldBmp);
        DeleteObject(bmp);
        DeleteDC(tempDC);
    }

    static LRESULT CALLBACK SplashWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        switch (msg) {
        case WM_LBUTTONDOWN:
            // Allow dragging the splash screen across monitors (Unreal Engine style)
            ReleaseCapture();
            SendMessageA(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            return 0;
        case WM_ERASEBKGND:
            return 1; // Prevent GDI flicker
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            SplashScreen::RenderFrame();
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcA(hwnd, msg, wParam, lParam);
        }
    }
#endif

    void SplashScreen::Show() {
#ifdef _WIN32
        if (s_Running || s_SplashThread.joinable()) return;

        // Never let Windows mark this process as "Not Responding"
        DisableProcessWindowsGhosting();

        // Load artwork from disk before spawning thread
        if (!s_SplashImageData) {
            std::vector<std::string> splashCandidates = {
                "Resources/Branding/SplashScreen/Splash-1.jpg",
                "Resources/Branding/SplashScreen/Splash.jpg",
                "Resources/Branding/splash.jpg",
                "../Resources/Branding/SplashScreen/Splash-1.jpg",
                "../../Resources/Branding/SplashScreen/Splash-1.jpg",
                "assets/Textures/splash.png"
            };
            for (const auto& path : splashCandidates) {
                if (std::filesystem::exists(path)) {
                    int channels = 0;
                    unsigned char* raw = stbi_load(path.c_str(), &s_SplashWidth, &s_SplashHeight, &channels, 4);
                    if (raw) {
                        s_SplashImageData = raw;
                        // Convert RGBA to BGRA for Win32 GDI DIB
                        for (int i = 0; i < s_SplashWidth * s_SplashHeight; ++i) {
                            std::swap(s_SplashImageData[i * 4 + 0], s_SplashImageData[i * 4 + 2]);
                        }
                        ENG_CORE_INFO("SplashScreen: Loaded artwork from '{}' ({}x{})", path, s_SplashWidth, s_SplashHeight);
                        break;
                    }
                }
            }
        }

        s_Running = true;
        s_WindowReady = false;
        s_TargetProgress.store(0.04f);
        s_DisplayedProgress = 0.04f;
        {
            std::lock_guard<std::mutex> lock(s_StatusMutex);
            s_StatusText = "Starting Engivix Engine...";
        }

        s_SplashThread = std::thread(&SplashScreen::SplashThreadFunc);

        // Wait briefly until the window is created and displayed on screen (<20ms)
        for (int i = 0; i < 100 && !s_WindowReady; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
#endif
    }

    void SplashScreen::SplashThreadFunc() {
#ifdef _WIN32
        WNDCLASSEXA wc = {};
        wc.cbSize = sizeof(WNDCLASSEXA);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = SplashWndProc;
        wc.hInstance = GetModuleHandleA(nullptr);
        wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
        wc.lpszClassName = "EngivixSplashScreenClass";
        RegisterClassExA(&wc);

        int width = 760;
        int height = 428;
        int screenW = GetSystemMetrics(SM_CXSCREEN);
        int screenH = GetSystemMetrics(SM_CYSCREEN);
        int posX = (screenW - width) / 2;
        int posY = (screenH - height) / 2;

        s_Hwnd = CreateWindowExA(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
            "EngivixSplashScreenClass",
            "Engivix Engine Launching...",
            WS_POPUP,
            posX, posY, width, height,
            nullptr, nullptr, GetModuleHandleA(nullptr), nullptr
        );

        if (!s_Hwnd) {
            ENG_CORE_WARN("SplashScreen: Failed to create Win32 splash window.");
            s_Running = false;
            return;
        }

        ShowWindow(s_Hwnd, SW_SHOW);
        UpdateWindow(s_Hwnd);
        s_WindowReady = true;

        MSG msg;
        while (s_Running) {
            // Pump all pending Win32 messages (clicks, paints, drags)
            while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) {
                    s_Running = false;
                    break;
                }
                TranslateMessage(&msg);
                DispatchMessageA(&msg);
            }

            if (!s_Running) break;

            // Buttery-smooth progress bar glide (Unreal Engine 5 style)
            float target = s_TargetProgress.load();
            s_DisplayedProgress += (target - s_DisplayedProgress) * 0.15f;
            if (std::abs(target - s_DisplayedProgress) < 0.001f) {
                s_DisplayedProgress = target;
            }

            RenderFrame();

            std::this_thread::sleep_for(std::chrono::milliseconds(16)); // ~60 FPS
        }

        if (s_Hwnd && IsWindow(s_Hwnd)) {
            DestroyWindow(s_Hwnd);
            s_Hwnd = nullptr;
        }
#endif
    }

    void SplashScreen::Update(float progress, const std::string& statusText) {
#ifdef _WIN32
        s_TargetProgress.store(std::clamp(progress, 0.0f, 1.0f));
        {
            std::lock_guard<std::mutex> lock(s_StatusMutex);
            s_StatusText = statusText;
        }
#endif
    }

    void SplashScreen::Close() {
#ifdef _WIN32
        if (!s_Running && !s_SplashThread.joinable()) return;

        s_Running = false;
        if (s_Hwnd && IsWindow(s_Hwnd)) {
            PostMessageA(s_Hwnd, WM_CLOSE, 0, 0);
        }

        if (s_SplashThread.joinable()) {
            s_SplashThread.join();
        }

        s_Hwnd = nullptr;
        s_WindowReady = false;

        if (s_SplashImageData) {
            stbi_image_free(s_SplashImageData);
            s_SplashImageData = nullptr;
            s_SplashWidth = 0;
            s_SplashHeight = 0;
        }

        UnregisterClassA("EngivixSplashScreenClass", GetModuleHandleA(nullptr));
        ENG_CORE_INFO("SplashScreen: Closed.");
#endif
    }

    void SplashScreen::RenderFrame() {
#ifdef _WIN32
        HWND hwnd = s_Hwnd;
        if (!hwnd || !IsWindow(hwnd)) return;

        RECT rc;
        GetClientRect(hwnd, &rc);
        int width = rc.right - rc.left;
        int height = rc.bottom - rc.top;
        if (width <= 0 || height <= 0) return;

        HDC hdc = GetDC(hwnd);
        if (!hdc) return;

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, width, height);
        HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

        // 1. Draw Background Artwork or Fallback Color
        if (s_SplashImageData && s_SplashWidth > 0 && s_SplashHeight > 0) {
            BITMAPINFO bmi = {};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = s_SplashWidth;
            bmi.bmiHeader.biHeight = -s_SplashHeight; // top-down
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;

            SetStretchBltMode(memDC, HALFTONE);
            SetBrushOrgEx(memDC, 0, 0, nullptr);
            StretchDIBits(
                memDC,
                0, 0, width, height,
                0, 0, s_SplashWidth, s_SplashHeight,
                s_SplashImageData,
                &bmi,
                DIB_RGB_COLORS,
                SRCCOPY
            );
        } else {
            HBRUSH bgBrush = CreateSolidBrush(RGB(18, 20, 24));
            FillRect(memDC, &rc, bgBrush);
            DeleteObject(bgBrush);
        }

        // 2. Translucent Glass Tint Overlays (Unreal Engine 5 style)
        // Top banner tint behind title
        DrawAlphaRect(memDC, 0, 0, width, 115, RGB(8, 10, 14), 140);
        // Bottom control tint behind progress bar and status text
        DrawAlphaRect(memDC, 0, height - 100, width, 100, RGB(8, 10, 14), 195);

        // 3. Subtle 1px outer frame
        HBRUSH borderBrush = CreateSolidBrush(RGB(48, 56, 72));
        FrameRect(memDC, &rc, borderBrush);
        DeleteObject(borderBrush);

        // 4. Top Accent Neon Line (#0EA5E9)
        RECT topAccent = { 0, 0, width, 3 };
        HBRUSH accentBrush = CreateSolidBrush(RGB(14, 165, 233));
        FillRect(memDC, &topAccent, accentBrush);
        DeleteObject(accentBrush);

        SetBkMode(memDC, TRANSPARENT);

        // 5. Logo / Brand typography
        HFONT hTitleFont = CreateFontA(
            32, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI"
        );
        HGDIOBJ oldFont = SelectObject(memDC, hTitleFont);
        SetTextColor(memDC, RGB(255, 255, 255));
        TextOutA(memDC, 45, 22, "ENGIVIX ENGINE", 14);

        // 6. Subtitle
        HFONT hSubFont = CreateFontA(
            13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI"
        );
        SelectObject(memDC, hSubFont);
        SetTextColor(memDC, RGB(130, 165, 210));
        TextOutA(memDC, 47, 62, "NEXT-GEN DIRECT3D 12 REAL-TIME ENGINE", 37);

        // 7. Version badge
        HFONT hBadgeFont = CreateFontA(
            12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI"
        );
        SelectObject(memDC, hBadgeFont);
        SetTextColor(memDC, RGB(100, 130, 165));
        const char* versionText = "v2.0  |  64-bit  |  Direct3D 12 RHI";
        TextOutA(memDC, 47, 83, versionText, static_cast<int>(strlen(versionText)));

        // 8. Status Text (above progress bar)
        std::string currentStatus;
        {
            std::lock_guard<std::mutex> lock(s_StatusMutex);
            currentStatus = s_StatusText;
        }

        HFONT hStatusFont = CreateFontA(
            14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI"
        );
        SelectObject(memDC, hStatusFont);
        SetTextColor(memDC, RGB(220, 235, 255));
        TextOutA(memDC, 45, height - 68, currentStatus.c_str(), static_cast<int>(currentStatus.length()));

        // 9. Percentage (right aligned)
        char pctBuf[32];
        snprintf(pctBuf, sizeof(pctBuf), "%d%%", static_cast<int>(s_DisplayedProgress * 100.0f));
        SelectObject(memDC, hBadgeFont);
        SetTextColor(memDC, RGB(14, 165, 233));
        RECT pctRect = { width - 120, height - 68, width - 45, height - 48 };
        DrawTextA(memDC, pctBuf, -1, &pctRect, DT_RIGHT | DT_SINGLELINE);

        // 10. Progress Bar
        int barX = 45;
        int barY = height - 40;
        int barW = width - 90;
        int barH = 6;

        RECT trackRect = { barX, barY, barX + barW, barY + barH };
        HBRUSH trackBrush = CreateSolidBrush(RGB(24, 28, 38));
        FillRect(memDC, &trackRect, trackBrush);
        DeleteObject(trackBrush);

        int fillW = static_cast<int>(barW * s_DisplayedProgress);
        if (fillW > 0) {
            RECT fillRect = { barX, barY, barX + fillW, barY + barH };
            HBRUSH fillBrush = CreateSolidBrush(RGB(14, 165, 233));
            FillRect(memDC, &fillRect, fillBrush);
            DeleteObject(fillBrush);
        }

        // Blit backbuffer to window DC
        BitBlt(hdc, 0, 0, width, height, memDC, 0, 0, SRCCOPY);

        // Cleanup GDI
        SelectObject(memDC, oldFont);
        DeleteObject(hTitleFont);
        DeleteObject(hSubFont);
        DeleteObject(hBadgeFont);
        DeleteObject(hStatusFont);

        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);
        ReleaseDC(hwnd, hdc);
#endif
    }

}
