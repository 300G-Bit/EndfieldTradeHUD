#include "loopui/loopui.h"
#include "loopui/host/host.h"
#include "services/indicator_satellite_internal.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dwmapi.h>
#endif

namespace Trade::Satellite
{
    using namespace Detail;

#if defined(_WIN32)
    void UpdateMasterChartStageClientRect(i32 left, i32 top, i32 right, i32 bottom)
    {
        if (UI::IsAutomated()) return;
        MasterState* st = GetMasterState();
        if (!st || !st->Shm || SAtomicLoad(&st->ShuttingDown) != 0u) return;
        HWND masterHwnd = (HWND)Host::GetNativeWindowHandle();
        if (!masterHwnd || !::IsWindow(masterHwnd) || ::IsIconic(masterHwnd)) return;

        const i32 w = right - left;
        const i32 h = bottom - top;
        if (w <= 120 || h <= 80)
        {
            st->HasChartClientRect = false;
            SAtomicStore(&st->Shm->MasterHasChartVisRect, 0u);
            return;
        }

        const SnapRect32 innerLogical = {left + 8, top + 18, right - 76, bottom - 24};
        if (innerLogical.Right <= innerLogical.Left + 32 || innerLogical.Bottom <= innerLogical.Top + 32) return;
        st->ChartClientRect = innerLogical;
        st->HasChartClientRect = true;

        const UINT dpi = ::GetDpiForWindow(masterHwnd);
        const f32 scale = dpi > 0u ? ((f32)dpi / 96.0f) : 1.0f;
        POINT tl = {(LONG)std::lround((f32)innerLogical.Left * scale), (LONG)std::lround((f32)innerLogical.Top * scale)};
        POINT br = {(LONG)std::lround((f32)innerLogical.Right * scale), (LONG)std::lround((f32)innerLogical.Bottom * scale)};
        if (!::ClientToScreen(masterHwnd, &tl) || !::ClientToScreen(masterHwnd, &br) || br.x <= tl.x || br.y <= tl.y) return;

        const SnapRect32 screenRect = {(i32)tl.x, (i32)tl.y, (i32)br.x, (i32)br.y};
        const SnapRect32 prev = st->Shm->MasterChartVisRect;
        if (SAtomicLoad(&st->Shm->MasterHasChartVisRect) != 0u && prev.Left == screenRect.Left && prev.Top == screenRect.Top &&
            prev.Right == screenRect.Right && prev.Bottom == screenRect.Bottom)
        {
            return;
        }

        const DWORD r = st->ShmMutex ? ::WaitForSingleObject((HANDLE)st->ShmMutex, 12u) : WAIT_FAILED;
        if (r == WAIT_OBJECT_0 || r == WAIT_ABANDONED_0)
        {
            st->Shm->MasterChartVisRect = screenRect;
            SAtomicStore(&st->Shm->MasterHasChartVisRect, 1u);
            ::ReleaseMutex((HANDLE)st->ShmMutex);
        }
    }
#else
    void UpdateMasterChartStageClientRect(i32, i32, i32, i32)
    {
    }
#endif
} // namespace Trade::Satellite

namespace Trade::Satellite::Detail
{
#if defined(_WIN32)
    namespace
    {
        inline constexpr u32 kMaxMagneticTargets = MaxSatelliteSlots + 2u;

        HWND g_subclassedMasterHwnd = nullptr;
        WNDPROC g_origMasterWndProc = nullptr;
        HWND g_subclassedSatHwnd = nullptr;
        WNDPROC g_origSatWndProc = nullptr;

        bool LockShmSnap(void* mtx, DWORD ms)
        {
            if (!mtx) return false;
            const DWORD r = ::WaitForSingleObject((HANDLE)mtx, ms);
            return r == WAIT_OBJECT_0 || r == WAIT_ABANDONED_0;
        }

        void UnlockShmSnap(void* mtx)
        {
            if (mtx) ::ReleaseMutex((HANDLE)mtx);
        }

        bool MatchesSlotPid(HWND h, u32 slotPid)
        {
            if (slotPid == 0u) return true;
            DWORD wndPid = 0;
            ::GetWindowThreadProcessId(h, &wndPid);
            return (u32)wndPid == slotPid;
        }

        bool IsPidInHudCluster(const SatelliteSharedBlock* shm, u32 pid)
        {
            if (!shm || pid == 0u) return false;
            if (pid == shm->MasterPid) return true;
            for (u32 i = 0; i < MaxSatelliteSlots; i++)
            {
                const u32 slotPid = SAtomicLoad(&shm->Slots[i].ProcessId);
                if (slotPid != 0u && pid == slotPid && SAtomicLoad(&shm->Slots[i].ClientExited) == 0u) return true;
            }
            return false;
        }

        bool IsForegroundInHudCluster(const SatelliteSharedBlock* shm)
        {
            if (!shm) return false;
            HWND fg = ::GetForegroundWindow();
            if (!fg || !::IsWindow(fg)) return true;
            DWORD fgPid = 0;
            ::GetWindowThreadProcessId(fg, &fgPid);
            if (fgPid == 0u) return true;
            return IsPidInHudCluster(shm, (u32)fgPid);
        }

        bool IsDeactivatingToClusterMember(const SatelliteSharedBlock* shm, DWORD targetThreadId)
        {
            if (!shm || targetThreadId == 0u) return false;
            HANDLE hThread = ::OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, targetThreadId);
            if (!hThread) return false;
            const DWORD targetPid = ::GetProcessIdOfThread(hThread);
            ::CloseHandle(hThread);
            return targetPid != 0u && IsPidInHudCluster(shm, (u32)targetPid);
        }

        bool QueryDwmVisibleRect(HWND hwnd, SnapRect32* outVis)
        {
            if (!outVis || !hwnd || !::IsWindow(hwnd) || ::IsIconic(hwnd)) return false;
            RECT rc = {};
            if (FAILED(::DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rc, sizeof(rc))) || rc.right <= rc.left ||
                rc.bottom <= rc.top)
            {
                if (!::GetWindowRect(hwnd, &rc) || rc.right <= rc.left || rc.bottom <= rc.top) return false;
            }
            *outVis = {(i32)rc.left, (i32)rc.top, (i32)rc.right, (i32)rc.bottom};
            return true;
        }

        void QueryDwmFrameInsets(HWND hwnd, i32* outL, i32* outT, i32* outR, i32* outB, SnapRect32* outVis = nullptr)
        {
            *outL = *outT = *outR = *outB = 0;
            RECT winRc = {}, visRc = {};
            if (!hwnd || !::GetWindowRect(hwnd, &winRc)) return;
            if (SUCCEEDED(::DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &visRc, sizeof(visRc))) && visRc.right > visRc.left &&
                visRc.bottom > visRc.top)
            {
                *outL = (i32)(visRc.left - winRc.left);
                *outT = (i32)(visRc.top - winRc.top);
                *outR = (i32)(winRc.right - visRc.right);
                *outB = (i32)(winRc.bottom - visRc.bottom);
                if (outVis) *outVis = {(i32)visRc.left, (i32)visRc.top, (i32)visRc.right, (i32)visRc.bottom};
            }
            else if (outVis)
            {
                *outVis = {(i32)winRc.left, (i32)winRc.top, (i32)winRc.right, (i32)winRc.bottom};
            }
        }

        void PublishClientVisAndPlacement(HWND hwnd)
        {
            ClientState* st = GetClientState();
            if (!st || !st->Shm || SAtomicLoad(&st->ShuttingDown) != 0u || !hwnd || !::IsWindow(hwnd) || ::IsIconic(hwnd)) return;
            if (!::IsWindowVisible(hwnd)) return;

            const u8 slotIdx = GetClientSlotIndex();
            i32 minW = 0, minH = 0;
            SlotMinSize(slotIdx, &minW, &minH);

            i32 inL = 0, inT = 0, inR = 0, inB = 0;
            SnapRect32 vis = {};
            QueryDwmFrameInsets(hwnd, &inL, &inT, &inR, &inB, &vis);
            RECT winRc = {};
            const bool hasWin = !::IsZoomed(hwnd) && ::GetWindowRect(hwnd, &winRc);

            if (LockShmSnap(st->ShmMutex, 12u))
            {
                SatelliteSlot& slot = st->Shm->Slots[slotIdx];
                slot.VisRect = vis;
                SAtomicStore(&slot.HasVisRect, 1u);
                if (hasWin)
                {
                    const i32 w = (i32)(winRc.right - winRc.left);
                    const i32 h = (i32)(winRc.bottom - winRc.top);
                    if (w >= minW && h >= minH && winRc.left > -30000 && winRc.top > -30000)
                    {
                        const WindowPlacementState pl = {true, false, (i32)winRc.left, (i32)winRc.top, w, h};
                        if (!SamePlacement(pl, st->LastPublishedPlacement))
                        {
                            slot.LivePlacement = pl;
                            slot.HasLivePlacement = 1u;
                            st->LastPublishedPlacement = pl;
                            SAtomicFetchAdd(&st->Shm->ClientDirtyGen, 1u);
                            if (st->MasterWakeEvent) ::SetEvent((HANDLE)st->MasterWakeEvent);
                        }
                    }
                }
                UnlockShmSnap(st->ShmMutex);
            }
        }

        u32 CollectMagneticTargets(HWND hwnd, SnapRect32 outTargets[kMaxMagneticTargets], SnapRect32* outWork)
        {
            u32 count = 0;
            if (outWork)
            {
                *outWork = {};
                MONITORINFO mi = {};
                mi.cbSize = sizeof(MONITORINFO);
                HMONITOR hMon = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                if (hMon && ::GetMonitorInfoW(hMon, &mi))
                    *outWork = {(i32)mi.rcWork.left, (i32)mi.rcWork.top, (i32)mi.rcWork.right, (i32)mi.rcWork.bottom};
            }
            ClientState* st = GetClientState();
            if (!st || !st->Shm) return 0;
            if (LockShmSnap(st->ShmMutex, 10u))
            {
                const u8 selfIdx = GetClientSlotIndex();
                if (SAtomicLoad(&st->Shm->MasterHasVisRect) != 0u) outTargets[count++] = st->Shm->MasterVisRect;
                if (SAtomicLoad(&st->Shm->MasterHasChartVisRect) != 0u) outTargets[count++] = st->Shm->MasterChartVisRect;
                for (u8 i = 0; i < (u8)MaxSatelliteSlots; i++)
                {
                    if (i == selfIdx) continue;
                    const SatelliteSlot& s = st->Shm->Slots[i];
                    if (SAtomicLoad(&s.HasVisRect) != 0u && SAtomicLoad(&s.ClientExited) == 0u) outTargets[count++] = s.VisRect;
                }
                UnlockShmSnap(st->ShmMutex);
            }
            return count;
        }

        void TrySnapDelta(i32 delta, i32* ioBestDelta, i32* ioBestDist)
        {
            const i32 dist = AbsI32(delta);
            if (dist <= *ioBestDist)
            {
                *ioBestDist = dist;
                *ioBestDelta = delta;
            }
        }

        void ApplyMagneticSnapOnMove(HWND hwnd, RECT* ioWinRc, bool targetsOnly)
        {
            if (!ioWinRc) return;
            i32 inL = 0, inT = 0, inR = 0, inB = 0;
            QueryDwmFrameInsets(hwnd, &inL, &inT, &inR, &inB);
            const SnapRect32 prop = {(i32)ioWinRc->left + inL, (i32)ioWinRc->top + inT, (i32)ioWinRc->right - inR,
                                     (i32)ioWinRc->bottom - inB};

            SnapRect32 targets[kMaxMagneticTargets] = {};
            SnapRect32 work = {};
            const u32 tCount = CollectMagneticTargets(hwnd, targets, &work);

            i32 bestDx = 0, bestDy = 0;
            i32 bestDistX = kMagneticSnapDistPx, bestDistY = kMagneticSnapDistPx;

            if (!targetsOnly && work.Right > work.Left && work.Bottom > work.Top)
            {
                TrySnapDelta(work.Left - prop.Left, &bestDx, &bestDistX);
                TrySnapDelta(work.Right - prop.Right, &bestDx, &bestDistX);
                TrySnapDelta(work.Top - prop.Top, &bestDy, &bestDistY);
                TrySnapDelta(work.Bottom - prop.Bottom, &bestDy, &bestDistY);
            }

            for (u32 i = 0; i < tCount; i++)
            {
                const SnapRect32& t = targets[i];
                const bool vNear = (prop.Bottom >= t.Top - kMagneticSnapDistPx) && (prop.Top <= t.Bottom + kMagneticSnapDistPx);
                const bool hNear = (prop.Right >= t.Left - kMagneticSnapDistPx) && (prop.Left <= t.Right + kMagneticSnapDistPx);
                if (vNear)
                {
                    TrySnapDelta(t.Right - prop.Left, &bestDx, &bestDistX);
                    TrySnapDelta(t.Left - prop.Right, &bestDx, &bestDistX);
                    TrySnapDelta(t.Left - prop.Left, &bestDx, &bestDistX);
                    TrySnapDelta(t.Right - prop.Right, &bestDx, &bestDistX);
                }
                if (hNear)
                {
                    TrySnapDelta(t.Bottom - prop.Top, &bestDy, &bestDistY);
                    TrySnapDelta(t.Top - prop.Bottom, &bestDy, &bestDistY);
                    TrySnapDelta(t.Top - prop.Top, &bestDy, &bestDistY);
                    TrySnapDelta(t.Bottom - prop.Bottom, &bestDy, &bestDistY);
                }
            }

            ioWinRc->left += bestDx;
            ioWinRc->right += bestDx;
            ioWinRc->top += bestDy;
            ioWinRc->bottom += bestDy;
        }

        void ApplyMagneticSnapOnSize(HWND hwnd, WPARAM edge, RECT* ioWinRc)
        {
            if (!ioWinRc) return;
            i32 minW = 0, minH = 0;
            SlotMinSize(GetClientSlotIndex(), &minW, &minH);

            i32 inL = 0, inT = 0, inR = 0, inB = 0;
            QueryDwmFrameInsets(hwnd, &inL, &inT, &inR, &inB);
            const SnapRect32 prop = {(i32)ioWinRc->left + inL, (i32)ioWinRc->top + inT, (i32)ioWinRc->right - inR,
                                     (i32)ioWinRc->bottom - inB};

            SnapRect32 targets[kMaxMagneticTargets] = {};
            SnapRect32 work = {};
            const u32 tCount = CollectMagneticTargets(hwnd, targets, &work);

            const bool dragL = (edge == WMSZ_LEFT || edge == WMSZ_TOPLEFT || edge == WMSZ_BOTTOMLEFT);
            const bool dragR = (edge == WMSZ_RIGHT || edge == WMSZ_TOPRIGHT || edge == WMSZ_BOTTOMRIGHT);
            const bool dragT = (edge == WMSZ_TOP || edge == WMSZ_TOPLEFT || edge == WMSZ_TOPRIGHT);
            const bool dragB = (edge == WMSZ_BOTTOM || edge == WMSZ_BOTTOMLEFT || edge == WMSZ_BOTTOMRIGHT);

            i32 bestDx = 0, bestDy = 0;
            i32 bestDistX = kMagneticSnapDistPx, bestDistY = kMagneticSnapDistPx;
            if (work.Right > work.Left && work.Bottom > work.Top)
            {
                if (dragL) TrySnapDelta(work.Left - prop.Left, &bestDx, &bestDistX);
                if (dragR) TrySnapDelta(work.Right - prop.Right, &bestDx, &bestDistX);
                if (dragT) TrySnapDelta(work.Top - prop.Top, &bestDy, &bestDistY);
                if (dragB) TrySnapDelta(work.Bottom - prop.Bottom, &bestDy, &bestDistY);
            }
            for (u32 i = 0; i < tCount; i++)
            {
                const SnapRect32& t = targets[i];
                const bool vNear = (prop.Bottom >= t.Top - kMagneticSnapDistPx) && (prop.Top <= t.Bottom + kMagneticSnapDistPx);
                const bool hNear = (prop.Right >= t.Left - kMagneticSnapDistPx) && (prop.Left <= t.Right + kMagneticSnapDistPx);
                if (vNear && dragL)
                {
                    TrySnapDelta(t.Right - prop.Left, &bestDx, &bestDistX);
                    TrySnapDelta(t.Left - prop.Left, &bestDx, &bestDistX);
                }
                if (vNear && dragR)
                {
                    TrySnapDelta(t.Left - prop.Right, &bestDx, &bestDistX);
                    TrySnapDelta(t.Right - prop.Right, &bestDx, &bestDistX);
                }
                if (hNear && dragT)
                {
                    TrySnapDelta(t.Bottom - prop.Top, &bestDy, &bestDistY);
                    TrySnapDelta(t.Top - prop.Top, &bestDy, &bestDistY);
                }
                if (hNear && dragB)
                {
                    TrySnapDelta(t.Top - prop.Bottom, &bestDy, &bestDistY);
                    TrySnapDelta(t.Bottom - prop.Bottom, &bestDy, &bestDistY);
                }
            }

            if (dragL && (ioWinRc->right - (ioWinRc->left + bestDx)) >= minW) ioWinRc->left += bestDx;
            if (dragR && ((ioWinRc->right + bestDx) - ioWinRc->left) >= minW) ioWinRc->right += bestDx;
            if (dragT && (ioWinRc->bottom - (ioWinRc->top + bestDy)) >= minH) ioWinRc->top += bestDy;
            if (dragB && ((ioWinRc->bottom + bestDy) - ioWinRc->top) >= minH) ioWinRc->bottom += bestDy;
        }

        LRESULT CALLBACK MasterSnapWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
        {
            const WNDPROC orig = g_origMasterWndProc;
            const LRESULT res = orig ? ::CallWindowProcW(orig, hwnd, uMsg, wParam, lParam) : ::DefWindowProcW(hwnd, uMsg, wParam, lParam);
            MasterState* st = GetMasterState();
            if (!st || !st->Shm || SAtomicLoad(&st->ShuttingDown) != 0u) return res;

            if (uMsg == WM_WINDOWPOSCHANGED)
            {
                SyncMasterWindowCoupling((void*)hwnd);
                SyncMasterVisibleRectAndFollow((void*)hwnd, true);
                ApplyClusterZOrder(st->Shm, -1);
            }
            else if (uMsg == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE)
            {
                ApplyClusterZOrder(st->Shm, 1);
            }
            else if (uMsg == WM_ACTIVATEAPP)
            {
                const bool inCluster = (wParam != FALSE) || IsDeactivatingToClusterMember(st->Shm, (DWORD)lParam);
                ApplyClusterZOrder(st->Shm, inCluster ? 1 : 0);
            }
            return res;
        }

        LRESULT CALLBACK SatelliteSnapWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
        {
            ClientState* st = GetClientState();
            const WNDPROC orig = g_origSatWndProc;
            if (st && SAtomicLoad(&st->ShuttingDown) == 0u && SAtomicLoad(&st->MagneticSnapAtomic) != 0u &&
                (::GetAsyncKeyState(VK_MENU) & 0x8000) == 0)
            {
                if (uMsg == WM_MOVING && lParam != 0)
                {
                    ApplyMagneticSnapOnMove(hwnd, reinterpret_cast<RECT*>(lParam), false);
                    return TRUE;
                }
                if (uMsg == WM_SIZING && lParam != 0)
                {
                    ApplyMagneticSnapOnSize(hwnd, wParam, reinterpret_cast<RECT*>(lParam));
                    return TRUE;
                }
            }
            const LRESULT res = orig ? ::CallWindowProcW(orig, hwnd, uMsg, wParam, lParam) : ::DefWindowProcW(hwnd, uMsg, wParam, lParam);
            if (!st || !st->Shm || SAtomicLoad(&st->ShuttingDown) != 0u) return res;

            if (uMsg == WM_WINDOWPOSCHANGED)
            {
                PublishClientVisAndPlacement(hwnd);
            }
            else if (uMsg == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE)
            {
                ApplyClusterZOrder(st->Shm, 1);
            }
            else if (uMsg == WM_ACTIVATEAPP)
            {
                const bool inCluster = (wParam != FALSE) || IsDeactivatingToClusterMember(st->Shm, (DWORD)lParam);
                ApplyClusterZOrder(st->Shm, inCluster ? 1 : 0);
            }
            return res;
        }
    } // namespace

    void ApplyClusterZOrder(SatelliteSharedBlock* shm, i32 forcedInCluster)
    {
        if (!shm || SAtomicLoad(&shm->MasterShuttingDown) != 0u) return;
        const HWND masterHwnd = (HWND)LoadHwndPair(&shm->MasterHwndLo, &shm->MasterHwndHi);
        if (masterHwnd && ::IsWindow(masterHwnd) && ::IsIconic(masterHwnd)) return;

        const bool inCluster = (forcedInCluster >= 0) ? (forcedInCluster != 0) : IsForegroundInHudCluster(shm);
        for (u32 i = 0; i < MaxSatelliteSlots; i++)
        {
            const SatelliteSlot& s = shm->Slots[i];
            if (SAtomicLoad(&s.ClientExited) != 0u) continue;
            const HWND h = (HWND)LoadSlotNativeHwnd(s);
            if (!h || !::IsWindow(h) || !::IsWindowVisible(h) || ::IsIconic(h) || !MatchesSlotPid(h, SAtomicLoad(&s.ProcessId))) continue;

            const bool hasTopmost = ((::GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
            if (inCluster && !hasTopmost)
                ::SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            else if (!inCluster && hasTopmost)
                ::SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }

    void SyncMasterWindowCoupling(void* rawMasterHwnd)
    {
        HWND masterHwnd = (HWND)rawMasterHwnd;
        MasterState* st = GetMasterState();
        if (!st || !st->Shm || SAtomicLoad(&st->ShuttingDown) != 0u || !masterHwnd || !::IsWindow(masterHwnd)) return;

        const bool isIconic = (::IsIconic(masterHwnd) != FALSE);
        if (isIconic && !st->MasterWasIconic)
        {
            st->MasterWasIconic = true;
            for (u32 i = 0; i < MaxSatelliteSlots; i++)
            {
                const SatelliteSlot& s = st->Shm->Slots[i];
                if (SAtomicLoad(&s.ClientExited) != 0u) continue;
                const HWND h = (HWND)LoadSlotNativeHwnd(s);
                if (!h || !::IsWindow(h) || !::IsWindowVisible(h) || ::IsIconic(h) || !MatchesSlotPid(h, SAtomicLoad(&s.ProcessId)))
                    continue;
                ::ShowWindow(h, SW_HIDE);
                st->HiddenWithMasterMask |= (1u << i);
            }
        }
        else if (!isIconic && st->MasterWasIconic)
        {
            st->MasterWasIconic = false;
            const u32 mask = st->HiddenWithMasterMask;
            st->HiddenWithMasterMask = 0u;
            const bool inCluster = IsForegroundInHudCluster(st->Shm);
            for (u32 i = 0; i < MaxSatelliteSlots; i++)
            {
                if ((mask & (1u << i)) == 0u) continue;
                const SatelliteSlot& s = st->Shm->Slots[i];
                if (SAtomicLoad(&s.ClientExited) != 0u) continue;
                const HWND h = (HWND)LoadSlotNativeHwnd(s);
                if (!h || !::IsWindow(h) || !MatchesSlotPid(h, SAtomicLoad(&s.ProcessId))) continue;
                ::ShowWindow(h, SW_SHOWNOACTIVATE);
                ::SetWindowPos(h, inCluster ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
        }
        ApplyClusterZOrder(st->Shm, -1);
    }

    void SyncMasterVisibleRectAndFollow(void* rawMasterHwnd, bool allowGluedFollow)
    {
        HWND masterHwnd = (HWND)rawMasterHwnd;
        MasterState* st = GetMasterState();
        if (!st || !st->Shm || SAtomicLoad(&st->ShuttingDown) != 0u || !masterHwnd) return;
        SnapRect32 curVis = {};
        if (!QueryDwmVisibleRect(masterHwnd, &curVis)) return;

        SLockAcquire(&st->SnapLock);
        const bool hadPrev = st->HasPrevMasterVis;
        const SnapRect32 prevVis = st->PrevMasterVis;
        const i32 prevW = prevVis.Right - prevVis.Left;
        const i32 prevH = prevVis.Bottom - prevVis.Top;
        const i32 curW = curVis.Right - curVis.Left;
        const i32 curH = curVis.Bottom - curVis.Top;
        const i32 dx = curVis.Left - prevVis.Left;
        const i32 dy = curVis.Top - prevVis.Top;
        const bool changed = !hadPrev || dx != 0 || dy != 0 || curW != prevW || curH != prevH;
        st->PrevMasterVis = curVis;
        st->HasPrevMasterVis = true;

        if (changed && LockShmSnap(st->ShmMutex, 15u))
        {
            st->Shm->MasterVisRect = curVis;
            SAtomicStore(&st->Shm->MasterHasVisRect, 1u);
            if (hadPrev && curW == prevW && curH == prevH && (dx != 0 || dy != 0) && SAtomicLoad(&st->Shm->MasterHasChartVisRect) != 0u)
            {
                st->Shm->MasterChartVisRect.Left += dx;
                st->Shm->MasterChartVisRect.Right += dx;
                st->Shm->MasterChartVisRect.Top += dy;
                st->Shm->MasterChartVisRect.Bottom += dy;
            }
            UnlockShmSnap(st->ShmMutex);
        }

        const bool snapOn = allowGluedFollow && hadPrev && ::IsWindowVisible(masterHwnd) && !::IsZoomed(masterHwnd) &&
                            (SAtomicLoad(&st->MagneticSnapAtomic) != 0u) && ((::GetAsyncKeyState(VK_MENU) & 0x8000) == 0) &&
                            curW == prevW && curH == prevH && (dx != 0 || dy != 0);
        if (!snapOn)
        {
            SLockRelease(&st->SnapLock);
            return;
        }

        HWND candHwnds[MaxSatelliteSlots] = {};
        RECT candWinRcs[MaxSatelliteSlots] = {};
        SnapRect32 candVisRcs[MaxSatelliteSlots] = {};
        bool candGlued[MaxSatelliteSlots] = {};
        u32 candCount = 0;

        SLockAcquire(&st->ProcLock);
        for (u8 i = 0; i < (u8)MaxSatelliteSlots; i++)
        {
            if (!st->Procs[i].Active) continue;
            const HWND satHwnd = (HWND)LoadSlotNativeHwnd(st->Shm->Slots[i]);
            if (!satHwnd || !::IsWindow(satHwnd) || !::IsWindowVisible(satHwnd) || ::IsIconic(satHwnd) || ::IsZoomed(satHwnd)) continue;
            DWORD wndPid = 0;
            ::GetWindowThreadProcessId(satHwnd, &wndPid);
            if ((u32)wndPid != st->Procs[i].ProcessId) continue;

            SnapRect32 satVis = {};
            RECT satWin = {};
            if (QueryDwmVisibleRect(satHwnd, &satVis) && ::GetWindowRect(satHwnd, &satWin))
            {
                candHwnds[candCount] = satHwnd;
                candWinRcs[candCount] = satWin;
                candVisRcs[candCount] = satVis;
                candGlued[candCount] = IsRectEdgeGlued(prevVis, satVis) || IsRectOverlapping(prevVis, satVis);
                candCount++;
            }
        }
        SLockRelease(&st->ProcLock);
        SLockRelease(&st->SnapLock);

        bool added = true;
        while (added)
        {
            added = false;
            for (u32 a = 0; a < candCount; a++)
            {
                if (!candGlued[a]) continue;
                for (u32 b = 0; b < candCount; b++)
                {
                    if (!candGlued[b] && IsRectEdgeGlued(candVisRcs[a], candVisRcs[b]))
                    {
                        candGlued[b] = true;
                        added = true;
                    }
                }
            }
        }

        for (u32 k = 0; k < candCount; k++)
        {
            if (!candGlued[k]) continue;
            ::SetWindowPos(candHwnds[k], nullptr, (int)candWinRcs[k].left + dx, (int)candWinRcs[k].top + dy, 0, 0,
                           SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        }
    }

    void EnsureMasterSnapSubclassed()
    {
        if (g_subclassedMasterHwnd || UI::IsAutomated()) return;
        HWND hwnd = (HWND)Host::GetNativeWindowHandle();
        if (!hwnd || !::IsWindow(hwnd)) return;
        WNDPROC cur = (WNDPROC)::GetWindowLongPtrW(hwnd, GWLP_WNDPROC);
        if (cur && cur != MasterSnapWndProc)
        {
            g_origMasterWndProc = cur;
            g_subclassedMasterHwnd = hwnd;
            ::SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)MasterSnapWndProc);
        }
    }

    void UnsubclassMasterSnap()
    {
        if (g_subclassedMasterHwnd && g_origMasterWndProc && ::IsWindow(g_subclassedMasterHwnd))
        {
            if ((WNDPROC)::GetWindowLongPtrW(g_subclassedMasterHwnd, GWLP_WNDPROC) == MasterSnapWndProc)
                ::SetWindowLongPtrW(g_subclassedMasterHwnd, GWLP_WNDPROC, (LONG_PTR)g_origMasterWndProc);
        }
        g_subclassedMasterHwnd = nullptr;
        g_origMasterWndProc = nullptr;
    }

    void EnsureSatelliteSnapSubclassed(void* rawSatHwnd)
    {
        HWND hwnd = (HWND)rawSatHwnd;
        if (g_subclassedSatHwnd || !hwnd || !::IsWindow(hwnd)) return;
        WNDPROC cur = (WNDPROC)::GetWindowLongPtrW(hwnd, GWLP_WNDPROC);
        if (cur && cur != SatelliteSnapWndProc)
        {
            g_origSatWndProc = cur;
            g_subclassedSatHwnd = hwnd;
            ::SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)SatelliteSnapWndProc);
        }
    }

    void UnsubclassSatelliteSnap()
    {
        if (g_subclassedSatHwnd && g_origSatWndProc && ::IsWindow(g_subclassedSatHwnd))
        {
            if ((WNDPROC)::GetWindowLongPtrW(g_subclassedSatHwnd, GWLP_WNDPROC) == SatelliteSnapWndProc)
                ::SetWindowLongPtrW(g_subclassedSatHwnd, GWLP_WNDPROC, (LONG_PTR)g_origSatWndProc);
        }
        g_subclassedSatHwnd = nullptr;
        g_origSatWndProc = nullptr;
    }

    void TryInitialSatelliteSnapAndPublish(void* rawSatHwnd, WindowPlacementState* ioLivePlacement)
    {
        HWND hwnd = (HWND)rawSatHwnd;
        ClientState* st = GetClientState();
        if (!st || !st->Shm || !hwnd || !::IsWindowVisible(hwnd) || ::IsIconic(hwnd) || ::IsZoomed(hwnd)) return;
        if (st->InitialSnapChecked || SAtomicLoad(&st->Shm->MasterHasVisRect) == 0u) return;

        st->InitialSnapChecked = true;
        if (st->CachedSnap.MagneticSnap && (::GetAsyncKeyState(VK_MENU) & 0x8000) == 0)
        {
            RECT curRc = {};
            if (::GetWindowRect(hwnd, &curRc))
            {
                RECT snappedRc = curRc;
                ApplyMagneticSnapOnMove(hwnd, &snappedRc, true);
                if (snappedRc.left != curRc.left || snappedRc.top != curRc.top)
                {
                    ::SetWindowPos(hwnd, nullptr, (int)snappedRc.left, (int)snappedRc.top, 0, 0,
                                   SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    if (ioLivePlacement)
                    {
                        *ioLivePlacement = {true,
                                            false,
                                            (i32)snappedRc.left,
                                            (i32)snappedRc.top,
                                            (i32)(snappedRc.right - snappedRc.left),
                                            (i32)(snappedRc.bottom - snappedRc.top)};
                    }
                }
            }
        }
        PublishClientVisAndPlacement(hwnd);
        ApplyClusterZOrder(st->Shm, -1);
    }
#else
    void ApplyClusterZOrder(SatelliteSharedBlock*, i32)
    {
    }
    void SyncMasterWindowCoupling(void*)
    {
    }
    void SyncMasterVisibleRectAndFollow(void*, bool)
    {
    }
    void EnsureMasterSnapSubclassed()
    {
    }
    void UnsubclassMasterSnap()
    {
    }
    void EnsureSatelliteSnapSubclassed(void*)
    {
    }
    void UnsubclassSatelliteSnap()
    {
    }
    void TryInitialSatelliteSnapAndPublish(void*, WindowPlacementState*)
    {
    }
#endif
} // namespace Trade::Satellite::Detail
