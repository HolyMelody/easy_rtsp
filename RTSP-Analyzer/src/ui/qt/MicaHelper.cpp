#include "ui/qt/MicaHelper.h"

#include <QWidget>

#ifdef _WIN32
#include <windows.h>
#include <dwmapi.h>
#include <VersionHelpers.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_MICA_EFFECT
#define DWMWA_MICA_EFFECT 1029
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif

// DWM_SYSTEMBACKDROP_TYPE values
//   0 = DWMSBT_AUTO
//   1 = DWMSBT_NONE
//   2 = DWMSBT_MAINWINDOW    (Mica)
//   3 = DWMSBT_TRANSIENTWINDOW (Acrylic)
//   4 = DWMSBT_TABBEDWINDOW   (Mica Alt)
#endif

namespace nccs::theme {

namespace {

#ifdef _WIN32
DWORD currentBuildNumber()
{
    using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    static DWORD cached = 0;
    if (cached != 0) {
        return cached;
    }
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) {
        return 0;
    }
    auto rtlGetVersion = reinterpret_cast<RtlGetVersionFn>(
        GetProcAddress(ntdll, "RtlGetVersion"));
    if (!rtlGetVersion) {
        return 0;
    }
    RTL_OSVERSIONINFOW osInfo{};
    osInfo.dwOSVersionInfoSize = sizeof(osInfo);
    if (rtlGetVersion(&osInfo) != 0) {
        return 0;
    }
    cached = osInfo.dwBuildNumber;
    return cached;
}
#endif

} // namespace

bool applyMicaBackdrop(QWidget* window, bool dark)
{
    if (!window) {
        return false;
    }
#ifdef _WIN32
    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd) {
        return false;
    }

    setWindowDarkMode(window, dark);

    const DWORD build = currentBuildNumber();

    if (build >= 22621) {
        // Modern Mica via DWMWA_SYSTEMBACKDROP_TYPE
        int backdropType = 2; // DWMSBT_MAINWINDOW
        HRESULT hr = DwmSetWindowAttribute(
            hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdropType, sizeof(backdropType));
        return SUCCEEDED(hr);
    }

    if (build >= 22000) {
        // Legacy Mica flag for Win11 21H2
        BOOL enable = TRUE;
        HRESULT hr = DwmSetWindowAttribute(
            hwnd, DWMWA_MICA_EFFECT, &enable, sizeof(enable));
        return SUCCEEDED(hr);
    }

    return false;
#else
    Q_UNUSED(window);
    Q_UNUSED(dark);
    return false;
#endif
}

bool setWindowDarkMode(QWidget* window, bool dark)
{
    if (!window) {
        return false;
    }
#ifdef _WIN32
    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd) {
        return false;
    }
    BOOL useDark = dark ? TRUE : FALSE;
    HRESULT hr = DwmSetWindowAttribute(
        hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDark, sizeof(useDark));
    return SUCCEEDED(hr);
#else
    Q_UNUSED(window);
    Q_UNUSED(dark);
    return false;
#endif
}

} // namespace nccs::theme
