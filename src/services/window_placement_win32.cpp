#include "loopui/loopui.h"
#include "loopui/host/host.h"
#include "services/window_placement.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace Trade::WindowPlacement
{
#if defined(_WIN32)
    namespace
    {
        i32 MinI32(i32 a, i32 b)
        {
            return a < b ? a : b;
        }

        i32 MaxI32(i32 a, i32 b)
        {
            return a > b ? a : b;
        }

        i32 ClampI32(i32 v, i32 lo, i32 hi)
        {
            return v < lo ? lo : (v > hi ? hi : v);
        }

        bool QueryMonitorInfoForRect(const RECT& probe, MONITORINFO* outMi)
        {
            if (!outMi) return false;
            *outMi = {};
            outMi->cbSize = sizeof(MONITORINFO);
            HMONITOR hMon = ::MonitorFromRect(&probe, MONITOR_DEFAULTTONEAREST);
            if (hMon && ::GetMonitorInfoW(hMon, outMi) && outMi->rcWork.right > outMi->rcWork.left &&
                outMi->rcWork.bottom > outMi->rcWork.top)
            {
                return true;
            }

            RECT workArea = {};
            if (::SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0) && workArea.right > workArea.left &&
                workArea.bottom > workArea.top)
            {
                outMi->rcWork = workArea;
                outMi->rcMonitor = workArea;
                return true;
            }
            return false;
        }

        bool QueryMonitorInfoForWindow(HWND hwnd, MONITORINFO* outMi)
        {
            if (!outMi) return false;
            *outMi = {};
            outMi->cbSize = sizeof(MONITORINFO);
            HMONITOR hMon = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            if (hMon && ::GetMonitorInfoW(hMon, outMi) && outMi->rcWork.right > outMi->rcWork.left &&
                outMi->rcWork.bottom > outMi->rcWork.top)
            {
                return true;
            }

            const RECT fallbackProbe = {0, 0, 800, 560};
            return QueryMonitorInfoForRect(fallbackProbe, outMi);
        }

        void CaptureFromWindowPlacement(HWND hwnd, WindowPlacementState* ioState, bool currentlyZoomed)
        {
            WINDOWPLACEMENT wp = {};
            wp.length = sizeof(WINDOWPLACEMENT);
            if (!::GetWindowPlacement(hwnd, &wp)) return;

            const bool iconic = (::IsIconic(hwnd) != 0);
            const bool restoreMaximized = currentlyZoomed || (iconic && (wp.flags & WPF_RESTORETOMAXIMIZED) != 0);

            i32 dx = 0;
            i32 dy = 0;
            MONITORINFO mi = {};
            if (QueryMonitorInfoForWindow(hwnd, &mi))
            {
                dx = (i32)(mi.rcWork.left - mi.rcMonitor.left);
                dy = (i32)(mi.rcWork.top - mi.rcMonitor.top);
            }

            const i32 normX = (i32)wp.rcNormalPosition.left + dx;
            const i32 normY = (i32)wp.rcNormalPosition.top + dy;
            const i32 normW = (i32)(wp.rcNormalPosition.right - wp.rcNormalPosition.left);
            const i32 normH = (i32)(wp.rcNormalPosition.bottom - wp.rcNormalPosition.top);

            if (normW >= 640 && normH >= 480 && normX > -30000 && normY > -30000)
            {
                *ioState = {true, restoreMaximized, normX, normY, normW, normH};
            }
            else if (ioState->HasSaved)
            {
                ioState->Maximized = restoreMaximized;
            }
        }
    } // namespace

    void ApplySaved(const WindowPlacementState& saved)
    {
        if (UI::IsAutomated()) return;
        if (!saved.HasSaved || saved.Width < 640 || saved.Height < 480) return;

        HWND hwnd = (HWND)Host::GetNativeWindowHandle();
        if (!hwnd || !::IsWindow(hwnd)) return;

        const i32 rawX = ClampI32(saved.X, -30000, 32768);
        const i32 rawY = ClampI32(saved.Y, -30000, 32768);
        const i32 rawW = ClampI32(saved.Width, 640, 32768);
        const i32 rawH = ClampI32(saved.Height, 480, 32768);

        const RECT probe = {(LONG)rawX, (LONG)rawY, (LONG)(rawX + rawW), (LONG)(rawY + rawH)};
        MONITORINFO mi = {};
        if (!QueryMonitorInfoForRect(probe, &mi)) return;

        const i32 workLeft = (i32)mi.rcWork.left;
        const i32 workTop = (i32)mi.rcWork.top;
        const i32 workRight = (i32)mi.rcWork.right;
        const i32 workBottom = (i32)mi.rcWork.bottom;
        const i32 workW = workRight - workLeft;
        const i32 workH = workBottom - workTop;
        if (workW <= 0 || workH <= 0) return;

        const i32 w = ClampI32(rawW, MinI32(800, workW), workW);
        const i32 h = ClampI32(rawH, MinI32(560, workH), workH);

        const i32 minVisibleX = MinI32(160, w);
        const i32 horizOverlap = MinI32(rawX + w, workRight) - MaxI32(rawX, workLeft);
        const i32 maxReachableY = MaxI32(workTop, workBottom - 80);

        i32 x = rawX;
        i32 y = rawY;
        if (horizOverlap < minVisibleX || rawY < workTop || rawY > maxReachableY)
        {
            x = ClampI32(rawX, workLeft, MaxI32(workLeft, workRight - w));
            y = ClampI32(rawY, workTop, MaxI32(workTop, workBottom - MinI32(h, workH)));
        }
        else
        {
            const i32 loX = workLeft - w + minVisibleX;
            const i32 hiX = MaxI32(loX, workRight - minVisibleX);
            x = ClampI32(rawX, loX, hiX);
            y = ClampI32(rawY, workTop, maxReachableY);
        }

        ::SetWindowPos(hwnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);

        RECT actual = {};
        if (::GetWindowRect(hwnd, &actual))
        {
            const i32 actualW = (i32)(actual.right - actual.left);
            const i32 actualH = (i32)(actual.bottom - actual.top);
            if (actualW != w || actualH != h || (i32)actual.left != x || (i32)actual.top != y)
            {
                ::SetWindowPos(hwnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }

        if (saved.Maximized)
        {
            MONITORINFO targetMi = {};
            if (QueryMonitorInfoForWindow(hwnd, &targetMi))
            {
                const i32 dx = (i32)(targetMi.rcWork.left - targetMi.rcMonitor.left);
                const i32 dy = (i32)(targetMi.rcWork.top - targetMi.rcMonitor.top);
                WINDOWPLACEMENT wp = {};
                wp.length = sizeof(WINDOWPLACEMENT);
                ::GetWindowPlacement(hwnd, &wp);
                wp.flags = 0;
                wp.showCmd = SW_SHOWMAXIMIZED;
                wp.rcNormalPosition = {(LONG)(x - dx), (LONG)(y - dy), (LONG)(x + w - dx), (LONG)(y + h - dy)};
                ::SetWindowPlacement(hwnd, &wp);
            }
        }
    }

    void TrackLive(WindowPlacementState* ioState)
    {
        if (UI::IsAutomated() || !ioState) return;

        HWND hwnd = (HWND)Host::GetNativeWindowHandle();
        if (!hwnd || !::IsWindow(hwnd) || !::IsWindowVisible(hwnd)) return;
        if (::IsIconic(hwnd)) return;

        if (::IsZoomed(hwnd))
        {
            if (ioState->HasSaved)
                ioState->Maximized = true;
            else
                CaptureFromWindowPlacement(hwnd, ioState, true);
            return;
        }

        RECT rc = {};
        if (!::GetWindowRect(hwnd, &rc)) return;
        const i32 w = (i32)(rc.right - rc.left);
        const i32 h = (i32)(rc.bottom - rc.top);
        if (w >= 640 && h >= 480 && rc.left > -30000 && rc.top > -30000)
        {
            *ioState = {true, false, (i32)rc.left, (i32)rc.top, w, h};
        }
    }

    void CaptureOnShutdown(WindowPlacementState* ioState)
    {
        if (UI::IsAutomated() || !ioState) return;

        HWND hwnd = (HWND)Host::GetNativeWindowHandle();
        if (!hwnd || !::IsWindow(hwnd)) return;

        const bool iconic = (::IsIconic(hwnd) != 0);
        const bool zoomed = (::IsZoomed(hwnd) != 0);

        if (!iconic && !zoomed)
        {
            RECT rc = {};
            if (::GetWindowRect(hwnd, &rc))
            {
                const i32 w = (i32)(rc.right - rc.left);
                const i32 h = (i32)(rc.bottom - rc.top);
                if (w >= 640 && h >= 480 && rc.left > -30000 && rc.top > -30000)
                {
                    *ioState = {true, false, (i32)rc.left, (i32)rc.top, w, h};
                }
            }
            return;
        }

        CaptureFromWindowPlacement(hwnd, ioState, zoomed);
    }
#else
    void ApplySaved(const WindowPlacementState&)
    {
    }

    void TrackLive(WindowPlacementState*)
    {
    }

    void CaptureOnShutdown(WindowPlacementState*)
    {
    }
#endif
} // namespace Trade::WindowPlacement
