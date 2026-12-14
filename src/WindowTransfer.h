#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <algorithm>
#include <cwchar>

// Shared by output-window recovery, live rearrangement and display removal.
// WINDOWPLACEMENT uses workspace coordinates for ordinary top-level windows.
struct WindowTransfer {
    HWND hwnd{};
    DWORD thread{};
    RECT sourceRect{};
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
    bool maximized{}, minimized{}, readable{};

    static bool eligible(HWND h) {
        if (!IsWindowVisible(h) || GetAncestor(h, GA_ROOT) != h ||
            h == GetShellWindow() || h == GetDesktopWindow()) return false;
        auto ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
        auto style = GetWindowLongPtrW(h, GWL_STYLE);
        if ((ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) || (style & WS_CHILD)) return false;
        wchar_t cls[128]{};
        GetClassNameW(h, cls, 128);
        if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Shell_TrayWnd") ||
            !wcscmp(cls, L"Shell_SecondaryTrayWnd") || !wcscmp(cls, L"#32768")) return false;
        // File pickers and ordinary modal dialogs may be owned by another window.
        bool dialog = !wcscmp(cls, L"#32770") || (ex & WS_EX_DLGMODALFRAME);
        if (!(ex & WS_EX_APPWINDOW) && !dialog) {
            if (GetWindow(h, GW_OWNER) && (style & WS_CAPTION) != WS_CAPTION) return false;
            if ((style & WS_CAPTION) != WS_CAPTION && !(style & (WS_THICKFRAME | WS_SYSMENU))) return false;
        }
        DWORD cloaked{};
        return FAILED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) || !cloaked;
    }
    bool exists() const {
        return IsWindowVisible(hwnd) && GetWindowThreadProcessId(hwnd, nullptr) == thread;
    }
    WindowTransfer(HWND h, HMONITOR from) : hwnd(h), thread(GetWindowThreadProcessId(h, nullptr)) {
        MONITORINFO src{sizeof src};
        readable = GetMonitorInfoW(from, &src) && GetWindowPlacement(h, &placement);
        sourceRect = src.rcMonitor;
        maximized = IsZoomed(h) != FALSE;
        minimized = IsIconic(h) != FALSE;
    }
    bool moveTo(HMONITOR target, bool center = false) const {
        MONITORINFO dest{sizeof dest};
        if (!readable || !exists() || !GetMonitorInfoW(target, &dest)) return false;
        auto wp = placement;
        RECT& r = wp.rcNormalPosition;
        LONG W = dest.rcWork.right - dest.rcWork.left, H = dest.rcWork.bottom - dest.rcWork.top;
        if (W <= 0 || H <= 0) return false;
        LONG w = std::clamp(r.right - r.left, 1L, W), ht = std::clamp(r.bottom - r.top, 1L, H);
        LONG x = dest.rcMonitor.left + (center ? (W - w) / 2 : std::clamp(r.left - sourceRect.left, 0L, W - w));
        LONG y = dest.rcMonitor.top + (center ? (H - ht) / 2 : std::clamp(r.top - sourceRect.top, 0L, H - ht));
        r = {x, y, x + w, y + ht};
        // Post to the foreign input queue. A hung app must not block the UI.
        wp.flags |= WPF_ASYNCWINDOWPLACEMENT;
        wp.showCmd = minimized ? SW_SHOWMINNOACTIVE : SW_SHOWNOACTIVATE;
        if (!SetWindowPlacement(hwnd, &wp)) return false;
        if (!maximized) return true;
        wp.showCmd = SW_SHOWMAXIMIZED;
        return SetWindowPlacement(hwnd, &wp) != FALSE;
    }
};
