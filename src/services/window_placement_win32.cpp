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
        constexpr i32 kHardFloorWidth = 160;
        constexpr i32 kHardFloorHeight = 120;

        inline i32 MinI32(i32 a, i32 b)
        {
            return a < b ? a : b;
        }
        inline i32 MaxI32(i32 a, i32 b)
        {
            return a > b ? a : b;
        }
        inline i32 ClampI32(i32 v, i32 lo, i32 hi)
        {
            return v < lo ? lo : (v > hi ? hi : v);
        }

        bool QueryMonitorInfoForHandle(HMONITOR hMon, MONITORINFO* outMi)
        {
            if (!outMi) return false;
            *outMi = {};
            outMi->cbSize = sizeof(MONITORINFO);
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

        bool QueryMonitorInfoForRect(const RECT& probe, MONITORINFO* outMi)
        {
            return QueryMonitorInfoForHandle(::MonitorFromRect(&probe, MONITOR_DEFAULTTONEAREST), outMi);
        }

        bool QueryMonitorInfoForWindow(HWND hwnd, i32 minW, i32 minH, MONITORINFO* outMi)
        {
            if (hwnd && QueryMonitorInfoForHandle(::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), outMi)) return true;
            const RECT fallbackProbe = {0, 0, (LONG)minW, (LONG)minH};
            return QueryMonitorInfoForRect(fallbackProbe, outMi);
        }

        void CaptureFromWindowPlacement(HWND hwnd, WindowPlacementState* ioState, bool currentlyZoomed, i32 minW, i32 minH)
        {
            WINDOWPLACEMENT wp = {};
            wp.length = sizeof(WINDOWPLACEMENT);
            if (!::GetWindowPlacement(hwnd, &wp)) return;

            const bool iconic = (::IsIconic(hwnd) != 0);
            const bool restoreMaximized = currentlyZoomed || (iconic && (wp.flags & WPF_RESTORETOMAXIMIZED) != 0);

            i32 dx = 0;
            i32 dy = 0;
            MONITORINFO normMi = {};
            const bool hasNormMi = QueryMonitorInfoForRect(wp.rcNormalPosition, &normMi);
            if (hasNormMi)
            {
                dx = (i32)(normMi.rcWork.left - normMi.rcMonitor.left);
                dy = (i32)(normMi.rcWork.top - normMi.rcMonitor.top);
            }

            i32 normX = (i32)wp.rcNormalPosition.left + dx;
            i32 normY = (i32)wp.rcNormalPosition.top + dy;
            i32 normW = (i32)(wp.rcNormalPosition.right - wp.rcNormalPosition.left);
            i32 normH = (i32)(wp.rcNormalPosition.bottom - wp.rcNormalPosition.top);

            if (currentlyZoomed && !iconic && normW >= minW && normH >= minH)
            {
                const RECT screenNorm = {(LONG)normX, (LONG)normY, (LONG)(normX + normW), (LONG)(normY + normH)};
                HMONITOR hCurMon = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                HMONITOR hNormMon = ::MonitorFromRect(&screenNorm, MONITOR_DEFAULTTONEAREST);
                if (hCurMon && hCurMon != hNormMon)
                {
                    MONITORINFO curMi = {};
                    if (QueryMonitorInfoForHandle(hCurMon, &curMi))
                    {
                        const i32 curWorkW = (i32)(curMi.rcWork.right - curMi.rcWork.left);
                        const i32 curWorkH = (i32)(curMi.rcWork.bottom - curMi.rcWork.top);
                        const i32 relX = hasNormMi ? (normX - (i32)normMi.rcWork.left) : 0;
                        const i32 relY = hasNormMi ? (normY - (i32)normMi.rcWork.top) : 0;
                        normW = ClampI32(normW, MinI32(minW, curWorkW), curWorkW);
                        normH = ClampI32(normH, MinI32(minH, curWorkH), curWorkH);
                        normX = ClampI32((i32)curMi.rcWork.left + relX, (i32)curMi.rcWork.left,
                                         MaxI32((i32)curMi.rcWork.left, (i32)curMi.rcWork.right - normW));
                        normY = ClampI32((i32)curMi.rcWork.top + relY, (i32)curMi.rcWork.top,
                                         MaxI32((i32)curMi.rcWork.top, (i32)curMi.rcWork.bottom - normH));
                    }
                }
            }

            if (normW >= minW && normH >= minH && normX > -30000 && normY > -30000)
                *ioState = {true, restoreMaximized, normX, normY, normW, normH};
            else if (ioState->HasSaved)
                ioState->Maximized = restoreMaximized;
        }

        bool CaptureWindowSnapshot(HWND hwnd, WindowPlacementState* ioState, i32 minW, i32 minH, bool requireVisible)
        {
            if (!ioState || !hwnd || !::IsWindow(hwnd)) return false;
            if (requireVisible && !::IsWindowVisible(hwnd)) return false;

            const bool iconic = (::IsIconic(hwnd) != 0);
            const bool zoomed = (::IsZoomed(hwnd) != 0);
            if (!iconic && !zoomed)
            {
                RECT rc = {};
                if (!::GetWindowRect(hwnd, &rc)) return false;
                const i32 w = (i32)(rc.right - rc.left);
                const i32 h = (i32)(rc.bottom - rc.top);
                if (w >= minW && h >= minH && rc.left > -30000 && rc.top > -30000)
                {
                    *ioState = {true, false, (i32)rc.left, (i32)rc.top, w, h};
                    return true;
                }
                return false;
            }

            const WindowPlacementState before = *ioState;
            CaptureFromWindowPlacement(hwnd, ioState, zoomed, minW, minH);
            return ioState->HasSaved && (ioState->X != before.X || ioState->Y != before.Y || ioState->Width != before.Width ||
                                         ioState->Height != before.Height || ioState->Maximized != before.Maximized || !before.HasSaved);
        }
    } // namespace

    void ApplySaved(const WindowPlacementState& saved, i32 minWidth, i32 minHeight)
    {
        if (UI::IsAutomated()) return;
        const i32 effMinW = MaxI32(kHardFloorWidth, minWidth);
        const i32 effMinH = MaxI32(kHardFloorHeight, minHeight);
        if (!saved.HasSaved || saved.Width < effMinW || saved.Height < effMinH) return;

        HWND hwnd = (HWND)Host::GetNativeWindowHandle();
        if (!hwnd || !::IsWindow(hwnd)) return;

        const i32 rawX = ClampI32(saved.X, -30000, 32768);
        const i32 rawY = ClampI32(saved.Y, -30000, 32768);
        const i32 rawW = ClampI32(saved.Width, effMinW, 32768);
        const i32 rawH = ClampI32(saved.Height, effMinH, 32768);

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

        const i32 w = ClampI32(rawW, MinI32(effMinW, workW), workW);
        const i32 h = ClampI32(rawH, MinI32(effMinH, workH), workH);

        const i32 minVisibleX = MinI32(160, w);
        const i32 minVisibleY = MinI32(80, MaxI32(36, effMinH / 4));
        const i32 horizOverlap = MinI32(rawX + w, workRight) - MaxI32(rawX, workLeft);
        const i32 maxReachableY = MaxI32(workTop, workBottom - minVisibleY);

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
                ::SetWindowPos(hwnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        }

        if (saved.Maximized)
        {
            MONITORINFO targetMi = {};
            if (QueryMonitorInfoForWindow(hwnd, effMinW, effMinH, &targetMi))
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

    void TrackLive(WindowPlacementState* ioState, i32 minWidth, i32 minHeight)
    {
        if (UI::IsAutomated() || !ioState) return;
        HWND hwnd = (HWND)Host::GetNativeWindowHandle();
        if (!hwnd || !::IsWindow(hwnd) || !::IsWindowVisible(hwnd) || ::IsIconic(hwnd)) return;
        (void)CaptureWindowSnapshot(hwnd, ioState, MaxI32(kHardFloorWidth, minWidth), MaxI32(kHardFloorHeight, minHeight), true);
    }

    void CaptureOnShutdown(WindowPlacementState* ioState, i32 minWidth, i32 minHeight)
    {
        if (UI::IsAutomated() || !ioState) return;
        HWND hwnd = (HWND)Host::GetNativeWindowHandle();
        (void)CaptureWindowSnapshot(hwnd, ioState, MaxI32(kHardFloorWidth, minWidth), MaxI32(kHardFloorHeight, minHeight), false);
    }

    bool CaptureForeignWindow(void* nativeHwnd, u32 expectedPid, WindowPlacementState* ioState, i32 minWidth, i32 minHeight)
    {
        if (UI::IsAutomated() || !nativeHwnd || !ioState || expectedPid == 0) return false;
        HWND hwnd = (HWND)nativeHwnd;
        if (!::IsWindow(hwnd) || !::IsWindowVisible(hwnd)) return false;
        DWORD wndPid = 0;
        ::GetWindowThreadProcessId(hwnd, &wndPid);
        if ((u32)wndPid != expectedPid) return false;
        return CaptureWindowSnapshot(hwnd, ioState, MaxI32(kHardFloorWidth, minWidth), MaxI32(kHardFloorHeight, minHeight), true);
    }

    WindowPlacementState BuildClampedPopupPlacement(bool placeAtCursor, i32 staggerOffsetX, i32 staggerOffsetY, i32 width, i32 height,
                                                    i32 minWidth, i32 minHeight)
    {
        const i32 effMinW = MaxI32(kHardFloorWidth, minWidth);
        const i32 effMinH = MaxI32(kHardFloorHeight, minHeight);
        i32 w = ClampI32(width, effMinW, 32768);
        i32 h = ClampI32(height, effMinH, 32768);
        i32 rawX = 120 + staggerOffsetX;
        i32 rawY = 160 + staggerOffsetY;
        HMONITOR hMon = nullptr;

        if (!UI::IsAutomated())
        {
            if (placeAtCursor)
            {
                POINT pt = {};
                ::GetCursorPos(&pt);
                rawX = (i32)pt.x - w / 2;
                rawY = (i32)pt.y - 12;
                hMon = ::MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
            }
            else
            {
                HWND masterHwnd = (HWND)Host::GetNativeWindowHandle();
                RECT masterRc = {100, 100, 1380, 900};
                if (masterHwnd && ::IsWindow(masterHwnd)) ::GetWindowRect(masterHwnd, &masterRc);
                rawX = (i32)masterRc.left + staggerOffsetX;
                rawY = (i32)masterRc.top + staggerOffsetY;
                hMon = masterHwnd ? ::MonitorFromWindow(masterHwnd, MONITOR_DEFAULTTONEAREST)
                                  : ::MonitorFromRect(&masterRc, MONITOR_DEFAULTTONEAREST);
            }

            MONITORINFO mi = {};
            if (QueryMonitorInfoForHandle(hMon, &mi))
            {
                const i32 workW = (i32)(mi.rcWork.right - mi.rcWork.left);
                const i32 workH = (i32)(mi.rcWork.bottom - mi.rcWork.top);
                if (workW > 0 && workH > 0)
                {
                    w = ClampI32(w, MinI32(effMinW, workW), workW);
                    h = ClampI32(h, MinI32(effMinH, workH), workH);
                    rawX = ClampI32(rawX, (i32)mi.rcWork.left, MaxI32((i32)mi.rcWork.left, (i32)mi.rcWork.right - w));
                    rawY = ClampI32(rawY, (i32)mi.rcWork.top, MaxI32((i32)mi.rcWork.top, (i32)mi.rcWork.bottom - h));
                }
            }
        }
        return {true, false, ClampI32(rawX, -29999, 32768), ClampI32(rawY, -29999, 32768), w, h};
    }
#else
    void ApplySaved(const WindowPlacementState&, i32, i32)
    {
    }
    void TrackLive(WindowPlacementState*, i32, i32)
    {
    }
    void CaptureOnShutdown(WindowPlacementState*, i32, i32)
    {
    }
    bool CaptureForeignWindow(void*, u32, WindowPlacementState*, i32, i32)
    {
        return false;
    }
    WindowPlacementState BuildClampedPopupPlacement(bool, i32 staggerOffsetX, i32 staggerOffsetY, i32 width, i32 height, i32, i32)
    {
        return {true, false, 120 + staggerOffsetX, 160 + staggerOffsetY, width, height};
    }
#endif
} // namespace Trade::WindowPlacement
