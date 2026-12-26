/*
 * Wraith Spoofer for Windows — WinMain and window procedure.
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>
#include <dwmapi.h>

#include <memory>
#include <string>

#include "app.h"
#include "ui.h"

using namespace wraith;

namespace wraith {
namespace ui {
void uiInit(HWND hwnd, AppModel *model, float scale);
void uiPaint(HWND hwnd);
void uiMouseMove(HWND hwnd, int px, int py);
void uiMouseLeave();
void uiMouseDown(HWND hwnd, int px, int py);
void uiMouseUp(HWND hwnd, int px, int py);
void uiMouseWheel(int delta);
void uiChar(wchar_t ch);
void uiKeyDown(HWND hwnd, WPARAM vk);
void uiTimer(HWND hwnd, WPARAM timerId);
void uiPaste(const std::wstring &text);
}  // namespace ui
}  // namespace wraith

namespace {

const wchar_t *kClassName = L"WraithSpooferWindow";
const float kLogicalW = 880.0f;
const float kLogicalH = 620.0f;
std::unique_ptr<AppModel> g_model;

std::wstring clipboardText()
{
    std::wstring out;
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return out;
    if (!OpenClipboard(nullptr)) return out;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const wchar_t *p = (const wchar_t *)GlobalLock(h);
        if (p) {
            out = p;
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

void applyDarkChrome(HWND hwnd)
{
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    COLORREF caption = RGB(0x14, 0x14, 0x24);
    DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
    COLORREF text = RGB(0xF2, 0xF2, 0xFF);
    DwmSetWindowAttribute(hwnd, 36 /* DWMWA_TEXT_COLOR */, &text, sizeof(text));
    DWORD corner = 2; /* DWMWCP_ROUND */
    DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT:
        ui::uiPaint(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tme;
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd;
        tme.dwHoverTime = 0;
        TrackMouseEvent(&tme);
        ui::uiMouseMove(hwnd, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;
    }
    case WM_MOUSELEAVE:
        ui::uiMouseLeave();
        return 0;
    case WM_LBUTTONDOWN:
        SetCapture(hwnd);
        ui::uiMouseDown(hwnd, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;
    case WM_LBUTTONUP:
        ReleaseCapture();
        ui::uiMouseUp(hwnd, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;
    case WM_MOUSEWHEEL:
        ui::uiMouseWheel(GET_WHEEL_DELTA_WPARAM(wp));
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_CHAR:
        ui::uiChar((wchar_t)wp);
        return 0;
    case WM_KEYDOWN:
        if (wp == 'V' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            ui::uiPaste(clipboardText());
            return 0;
        }
        if (wp == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) return 0;
        if (wp == VK_BACK || wp == VK_RETURN || wp == VK_ESCAPE) ui::uiKeyDown(hwnd, wp);
        return 0;
    case WM_TIMER:
        ui::uiTimer(hwnd, wp);
        return 0;
    case WM_APP_FLOW:
    case WM_APP_WORKER:
        if (g_model) {
            g_model->tick();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mmi = (MINMAXINFO *)lp;
        mmi->ptMinTrackSize.x = 400;
        mmi->ptMinTrackSize.y = 300;
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE prev, LPSTR cmdLine, int showCmd)
{
    (void)prev;
    (void)cmdLine;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    Gdiplus::GdiplusStartupInput gdiInput;
    ULONG_PTR gdiToken = 0;
    Gdiplus::GdiplusStartup(&gdiToken, &gdiInput, nullptr);

    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Global\\WraithSpooferSingleton");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(kClassName, nullptr);
        if (existing) {
            ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        }
        Gdiplus::GdiplusShutdown(gdiToken);
        return 0;
    }

    float scale = 1.0f;
    {
        HDC screen = GetDC(nullptr);
        int dpi = GetDeviceCaps(screen, LOGPIXELSX);
        ReleaseDC(nullptr, screen);
        scale = dpi > 0 ? (float)dpi / 96.0f : 1.0f;
        int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
        float maxScaleW = (float)(sw - 60) / kLogicalW;
        float maxScaleH = (float)(sh - 110) / kLogicalH;
        if (scale > maxScaleW) scale = maxScaleW;
        if (scale > maxScaleH) scale = maxScaleH;
        if (scale < 0.8f) scale = 0.8f;
    }

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(instance, L"IDI_APP");
    wc.hIconSm = wc.hIcon;
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc)) {
        Gdiplus::GdiplusShutdown(gdiToken);
        return 1;
    }

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc;
    rc.left = 0;
    rc.top = 0;
    rc.right = (LONG)(kLogicalW * scale);
    rc.bottom = (LONG)(kLogicalH * scale);
    AdjustWindowRectEx(&rc, style, FALSE, 0);
    int ww = rc.right - rc.left, wh = rc.bottom - rc.top;
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int wx = work.left + ((work.right - work.left) - ww) / 2;
    int wy = work.top + ((work.bottom - work.top) - wh) / 2;
    if (wy < work.top) wy = work.top;

    HWND hwnd = CreateWindowExW(0, kClassName, L"Wraith Spoofer", style, wx, wy, ww, wh, nullptr, nullptr, instance, nullptr);
    if (!hwnd) {
        Gdiplus::GdiplusShutdown(gdiToken);
        return 1;
    }
    applyDarkChrome(hwnd);

    g_model.reset(new AppModel());
    g_model->init(hwnd);
    ui::uiInit(hwnd, g_model.get(), scale);

    ShowWindow(hwnd, showCmd == 0 ? SW_SHOWNORMAL : showCmd);
    UpdateWindow(hwnd);
    SetTimer(hwnd, 2, 33, nullptr);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_model.reset();
    if (mutex) CloseHandle(mutex);
    Gdiplus::GdiplusShutdown(gdiToken);
    return 0;
}
