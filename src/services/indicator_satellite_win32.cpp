#include "loopui/loopui.h"
#include "loopui/host/host.h"
#include "services/window_placement.h"
#include "services/indicator_satellite_internal.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <cstring>

namespace Trade::Satellite
{
    using namespace Detail;

#if defined(_WIN32)
    namespace
    {
        static_assert(sizeof(SChar) == sizeof(wchar_t), "SChar must match wchar_t on Win32");

        MasterState* g_master = nullptr;

        bool LockShm(void* mtx, DWORD ms = 50u)
        {
            if (!mtx) return false;
            const DWORD r = ::WaitForSingleObject((HANDLE)mtx, ms);
            return r == WAIT_OBJECT_0 || r == WAIT_ABANDONED_0;
        }

        void UnlockShm(void* mtx)
        {
            if (mtx) ::ReleaseMutex((HANDLE)mtx);
        }

        void OnMasterUiWake(void*)
        {
            if (g_master) SAtomicStore(&g_master->UiWakePending, 0u);
        }

        WindowPlacementState* SlotPrefPlacement(EngineState* eng, u32 slot)
        {
            return IsDeckSlot(slot) ? &eng->Prefs.DeckWindows[slot - MaxSubIndicators] : &eng->Prefs.IndicatorWindows[slot];
        }

        bool IsSlotDetachedInPrefs(const EngineState* eng, u32 slot)
        {
            return IsDeckSlot(slot) ? eng->Prefs.IsDeckDetached(slot - MaxSubIndicators) : eng->Prefs.IsSubDetached(slot);
        }

        void SetSlotDetachedInPrefs(EngineState* eng, u32 slot, bool det)
        {
            if (IsDeckSlot(slot))
                eng->Prefs.SetDeckDetached(slot - MaxSubIndicators, det);
            else
                eng->Prefs.SetSubDetached(slot, det);
        }

        void AdoptLivePlacementsLocked(EngineState* eng, const u8* slots, u32 count)
        {
            for (u32 k = 0; k < count; k++)
            {
                const SatelliteSlot& slot = g_master->Shm->Slots[slots[k]];
                if (slot.HasLivePlacement && IsValidSlotPlacement(slot.LivePlacement, slots[k]))
                    *SlotPrefPlacement(eng, slots[k]) = slot.LivePlacement;
            }
        }

        MarketDiffSignature BuildMarketSig(const EngineState* eng)
        {
            MarketDiffSignature sig = {};
            if (!eng || eng->InstrumentCount == 0) return sig;
            const u32 inst = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0u;
            const u32 cnt = eng->CandleCounts[inst] <= MaxCandles ? eng->CandleCounts[inst] : MaxCandles;
            const InstrumentSpec& sp = eng->Instruments[inst];
            sig = {true,
                   eng->HasLiveCandles[inst],
                   inst,
                   eng->SelectedBarIndex,
                   eng->CandleResetRevision[inst],
                   cnt,
                   sp.LastPrice,
                   sp.MarkPrice,
                   sp.Change24hPct,
                   cnt > 0 ? eng->Candles[inst][0].TimestampMs : 0ull,
                   cnt > 0 ? eng->Candles[inst][cnt - 1u] : CandleBar{}};
            return sig;
        }

        bool SameMarketSig(const MarketDiffSignature& a, const MarketDiffSignature& b)
        {
            return a.Valid && b.Valid && a.HasLive == b.HasLive && a.InstIdx == b.InstIdx && a.BarIdx == b.BarIdx &&
                   a.ResetRev == b.ResetRev && a.Count == b.Count && a.LastPrice == b.LastPrice && a.MarkPrice == b.MarkPrice &&
                   a.Change24hPct == b.Change24hPct && a.FirstTs == b.FirstTs && a.TipBar.TimestampMs == b.TipBar.TimestampMs &&
                   a.TipBar.Open == b.TipBar.Open && a.TipBar.High == b.TipBar.High && a.TipBar.Low == b.TipBar.Low &&
                   a.TipBar.Close == b.TipBar.Close && a.TipBar.Volume == b.TipBar.Volume;
        }

        void PopulateShmMarketLocked(SatelliteSharedBlock* shm, const EngineState* eng)
        {
            const u32 inst = (eng->InstrumentCount > 0 && eng->SelectedInstrument < eng->InstrumentCount) ? eng->SelectedInstrument : 0u;
            u32 cnt = (eng->InstrumentCount > 0 && eng->CandleCounts[inst] <= MaxCandles) ? eng->CandleCounts[inst] : 0u;
            // Live stream without live candles yet (timeframe switch in flight): publish an empty series instead of stale seed bars.
            if (!UI::IsAutomated() && eng->MarketStreamMode != StreamMode::OfflineSim && eng->InstrumentCount > 0 &&
                !eng->HasLiveCandles[inst])
                cnt = 0u;
            shm->Market.SelectedInstIdx = inst;
            shm->Market.SelectedBarIndex = eng->SelectedBarIndex;
            shm->Market.CandleResetRev = eng->InstrumentCount > 0 ? eng->CandleResetRevision[inst] : 0u;
            shm->Market.CandleCount = cnt;
            if (eng->InstrumentCount > 0)
                memcpy(&shm->Market.Spec, &eng->Instruments[inst], sizeof(InstrumentSpec));
            else
                memset(&shm->Market.Spec, 0, sizeof(InstrumentSpec));
            if (cnt > 0) memcpy(shm->Market.Candles, eng->Candles[inst], (size_t)cnt * sizeof(CandleBar));
            SAtomicFetchAdd(&shm->MasterMarketGen, 1u);
        }

        void PopulateShmUiLocked(SatelliteSharedBlock* shm, const UiDiffSignature& sig)
        {
            shm->Ui = {1u,
                       (u8)(sig.DarkTheme ? 1u : 0u),
                       (u8)(sig.LightPaperWell ? 1u : 0u),
                       (u8)sig.Language,
                       sig.VisibleBarsF,
                       sig.PanBarsF,
                       sig.ViewportEpoch,
                       sig.HoverIdx,
                       (u8)(sig.HoverActive ? 1u : 0u),
                       (u8)(sig.MagneticSnap ? 1u : 0u),
                       (u8)(sig.UseBundledFonts ? 1u : 0u),
                       0};
            SAtomicFetchAdd(&shm->MasterUiGen, 1u);
        }

        void MasterWatcherThreadMain(void* user)
        {
            auto* st = static_cast<MasterState*>(user);
            HANDLE dupProcs[MaxSatelliteSlots] = {};
            u32 dupCount = 0;

            auto closeDups = [&]()
            {
                for (u32 i = 0; i < dupCount; i++)
                    if (dupProcs[i]) ::CloseHandle(dupProcs[i]);
                dupCount = 0;
            };
            auto rebuildDups = [&]()
            {
                closeDups();
                const HANDLE self = ::GetCurrentProcess();
                SLockAcquire(&st->ProcLock);
                for (u32 i = 0; i < MaxSatelliteSlots; i++)
                {
                    HANDLE dup = nullptr;
                    if (st->Procs[i].Active && st->Procs[i].ProcessHandle &&
                        ::DuplicateHandle(self, (HANDLE)st->Procs[i].ProcessHandle, self, &dup, SYNCHRONIZE, FALSE, 0))
                    {
                        dupProcs[dupCount++] = dup;
                    }
                }
                SLockRelease(&st->ProcLock);
            };

            rebuildDups();
            for (;;)
            {
                if (SAtomicLoad(&st->ShuttingDown) != 0u) break;
                HANDLE waits[3 + MaxSatelliteSlots] = {(HANDLE)st->StopEvent, (HANDLE)st->MasterWakeEvent, (HANDLE)st->RebuildEvent};
                for (u32 i = 0; i < dupCount; i++)
                    waits[3u + i] = dupProcs[i];

                const DWORD w = ::WaitForMultipleObjects(3u + dupCount, waits, FALSE, INFINITE);
                if (w == WAIT_OBJECT_0 || SAtomicLoad(&st->ShuttingDown) != 0u) break;
                if (w == WAIT_OBJECT_0 + 2u)
                {
                    rebuildDups();
                    continue;
                }
                if (w >= WAIT_OBJECT_0 + 3u && w < WAIT_OBJECT_0 + 3u + dupCount)
                {
                    rebuildDups();
                    if (st->Shm) SAtomicFetchAdd(&st->Shm->ClientDirtyGen, 1u);
                }
                if (SAtomicCompareExchange(&st->UiWakePending, 0u, 1u)) EventQueue::Call(st->UiQueue, OnMasterUiWake, nullptr);
            }
            closeDups();
        }

        void CloseMasterSlotsByMask(EngineState* eng, u32 slotMask, DWORD waitMs, bool terminateOnTimeout, bool markMasterShuttingDown)
        {
            if (!g_master) return;
            HANDLE handles[MaxSatelliteSlots] = {};
            u8 indices[MaxSatelliteSlots] = {};
            u32 pids[MaxSatelliteSlots] = {};
            u32 count = 0;

            SLockAcquire(&g_master->ProcLock);
            for (u8 i = 0; i < (u8)MaxSatelliteSlots; i++)
            {
                if ((slotMask & (1u << i)) != 0u && g_master->Procs[i].Active && g_master->Procs[i].ProcessHandle)
                {
                    handles[count] = (HANDLE)g_master->Procs[i].ProcessHandle;
                    indices[count] = i;
                    pids[count] = g_master->Procs[i].ProcessId;
                    count++;
                    g_master->Procs[i] = {};
                }
            }
            SLockRelease(&g_master->ProcLock);
            g_master->HiddenWithMasterMask &= ~slotMask;

            if (g_master->Shm)
            {
                if (eng && LockShm(g_master->ShmMutex, 25u))
                {
                    AdoptLivePlacementsLocked(eng, indices, count);
                    UnlockShm(g_master->ShmMutex);
                }
                if (eng)
                {
                    for (u32 k = 0; k < count; k++)
                    {
                        const u8 idx = indices[k];
                        i32 minW = 0, minH = 0;
                        SlotMinSize(idx, &minW, &minH);
                        WindowPlacement::CaptureForeignWindow(LoadSlotNativeHwnd(g_master->Shm->Slots[idx]), pids[k],
                                                              SlotPrefPlacement(eng, idx), minW, minH);
                    }
                }
                if (markMasterShuttingDown) SAtomicStore(&g_master->Shm->MasterShuttingDown, 1u);
                for (u32 k = 0; k < count; k++)
                {
                    const u8 idx = indices[k];
                    SatelliteSlot& slot = g_master->Shm->Slots[idx];
                    SAtomicStore(&slot.HasVisRect, 0u);
                    SAtomicStore(&slot.QuitRequested, 1u);
                    if (g_master->SlotWakeEvents[idx]) ::SetEvent((HANDLE)g_master->SlotWakeEvents[idx]);
                    const HWND satHwnd = (HWND)LoadSlotNativeHwnd(slot);
                    if (satHwnd && ::IsWindow(satHwnd))
                    {
                        DWORD wndPid = 0;
                        ::GetWindowThreadProcessId(satHwnd, &wndPid);
                        if ((u32)wndPid == pids[k]) ::PostMessageW(satHwnd, WM_CLOSE, 0, 0);
                    }
                }
            }

            if (count > 0)
            {
                if (::WaitForMultipleObjects(count, handles, TRUE, waitMs) != WAIT_OBJECT_0 && terminateOnTimeout)
                {
                    for (u32 k = 0; k < count; k++)
                        (void)::TerminateProcess(handles[k], 0u);
                    (void)::WaitForMultipleObjects(count, handles, TRUE, 20u);
                }
                if (eng && g_master->Shm && LockShm(g_master->ShmMutex, 20u))
                {
                    AdoptLivePlacementsLocked(eng, indices, count);
                    UnlockShm(g_master->ShmMutex);
                }
                for (u32 k = 0; k < count; k++)
                    ::CloseHandle(handles[k]);
                if (!markMasterShuttingDown && g_master->RebuildEvent) ::SetEvent((HANDLE)g_master->RebuildEvent);
            }
        }
    } // namespace

    namespace Detail
    {
        MasterState* GetMasterState()
        {
            return g_master;
        }

        void CloseSlotsByMask(EngineState* eng, u32 slotMask, u32 waitMs)
        {
            if (!UI::IsAutomated() && g_master) CloseMasterSlotsByMask(eng, slotMask, (DWORD)waitMs, true, false);
        }

        bool PopOutSlot(EngineState* eng, u8 slotIdx, bool placeAtCursorScreenPos)
        {
            if (!eng || slotIdx >= MaxSatelliteSlots) return false;
            i32 minW = 0, minH = 0, defW = 0, defH = 0;
            SlotMinSize(slotIdx, &minW, &minH);
            SlotDefaultSize(slotIdx, &defW, &defH);
            WindowPlacementState* pref = SlotPrefPlacement(eng, slotIdx);
            const WindowPlacementState prev = *pref;
            const i32 w = (prev.HasSaved && prev.Width >= minW) ? ClampI32(prev.Width, minW, 32768) : defW;
            const i32 h = (prev.HasSaved && prev.Height >= minH) ? ClampI32(prev.Height, minH, 32768) : defH;

            WindowPlacementState target = prev;
            if (placeAtCursorScreenPos || !IsValidSatPlacement(target, minW, minH))
            {
                target = WindowPlacement::BuildClampedPopupPlacement(placeAtCursorScreenPos, 48 + (i32)slotIdx * 24,
                                                                     120 + (i32)slotIdx * 28, w, h, minW, minH);
                *pref = target;
            }

            SetSlotDetachedInPrefs(eng, slotIdx, true);
            if (UI::IsAutomated()) return true;
            if (!g_master || !g_master->Shm) return false;

            SyncMasterVisibleRectAndFollow(Host::GetNativeWindowHandle(), false);

            SLockAcquire(&g_master->ProcLock);
            const bool alreadyActive = g_master->Procs[slotIdx].Active;
            HANDLE existingProc = (HANDLE)g_master->Procs[slotIdx].ProcessHandle;
            SLockRelease(&g_master->ProcLock);

            if (alreadyActive && existingProc)
            {
                if (::WaitForSingleObject(existingProc, 0u) == WAIT_TIMEOUT)
                {
                    SatelliteSlot& slot = g_master->Shm->Slots[slotIdx];
                    const HWND satHwnd = (HWND)LoadSlotNativeHwnd(slot);
                    if (placeAtCursorScreenPos && satHwnd && ::IsWindow(satHwnd))
                        ::SetWindowPos(satHwnd, HWND_TOP, target.X, target.Y, target.Width, target.Height, SWP_SHOWWINDOW);
                    SAtomicStore(&slot.FocusRequested, 1u);
                    if (g_master->SlotWakeEvents[slotIdx]) ::SetEvent((HANDLE)g_master->SlotWakeEvents[slotIdx]);
                    return true;
                }
                CloseMasterSlotsByMask(eng, 1u << slotIdx, 5u, true, false);
            }

            if (!LockShm(g_master->ShmMutex, 100u)) return false;
            if (!IsDeckSlot(slotIdx))
            {
                const MarketDiffSignature curMkt = BuildMarketSig(eng);
                if (!SameMarketSig(curMkt, g_master->LastMarketSig))
                {
                    PopulateShmMarketLocked(g_master->Shm, eng);
                    g_master->LastMarketSig = curMkt;
                }
            }
            SatelliteSlot& slot = g_master->Shm->Slots[slotIdx];
            memset(&slot, 0, sizeof(slot));
            slot.InitialPlacement = target;
            slot.LivePlacement = target;
            g_master->LastCmdReadSeq[slotIdx] = 0u;
            UnlockShm(g_master->ShmMutex);
            if (IsDeckSlot(slotIdx))
                (void)PopulateDeckPayloadIfChanged(g_master->Shm, g_master->ShmMutex, eng, false, &g_master->LastCatalogCount);

            if (g_master->SlotWakeEvents[slotIdx]) ::ResetEvent((HANDLE)g_master->SlotWakeEvents[slotIdx]);

            wchar_t exePath[1024] = {};
            const DWORD exeLen = ::GetModuleFileNameW(nullptr, exePath, 1024u);
            if (exeLen == 0 || exeLen >= 1024u) return false;

            SChar cmdLine[1280] = {};
            if (IsDeckSlot(slotIdx))
                SStr_Format(cmdLine, 1280, S("\"%s\" --satellite-deck=%u --shm=%s"), (const SChar*)exePath, (u32)slotIdx - MaxSubIndicators,
                            g_master->Prefix);
            else
                SStr_Format(cmdLine, 1280, S("\"%s\" --satellite-ind=%u --shm=%s"), (const SChar*)exePath, (u32)slotIdx, g_master->Prefix);
            STARTUPINFOW si = {};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi = {};
            if (!::CreateProcessW(exePath, (wchar_t*)cmdLine, nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi))
                return false;

            if (g_master->JobHandle) (void)::AssignProcessToJobObject((HANDLE)g_master->JobHandle, pi.hProcess);
            SAtomicStore(&slot.ProcessId, (u32)pi.dwProcessId);
            ::ResumeThread(pi.hThread);
            ::CloseHandle(pi.hThread);

            SLockAcquire(&g_master->ProcLock);
            g_master->Procs[slotIdx] = {true, (u32)pi.dwProcessId, (void*)pi.hProcess, 0u, 0u};
            SLockRelease(&g_master->ProcLock);
            if (g_master->RebuildEvent) ::SetEvent((HANDLE)g_master->RebuildEvent);
            return true;
        }
    } // namespace Detail

    void InitializeMaster(SArena* permanentArena, EngineState* eng)
    {
        if (IsSatelliteProcess() || !permanentArena || UI::IsAutomated()) return;
        if (g_master) ShutdownMaster(eng);

        g_master = SArena_Push<MasterState>(permanentArena);
        memset(g_master, 0, sizeof(*g_master));
        g_master->UiQueue = EventQueue::Current();
        g_master->LastCatalogCount = 0xFFFFFFFFu;
        SAtomicStore(&g_master->MagneticSnapAtomic, (eng && !eng->Prefs.MagneticWindowSnap) ? 0u : 1u);

        const u32 pid = (u32)::GetCurrentProcessId();
        SStr_Format(g_master->Prefix, 96, S("ObsidianDraft_Sat_%u_%08X"), pid, (u32)(::GetTickCount64() & 0xFFFFFFFFull));

        SChar shmName[128] = {}, mtxName[128] = {}, mWakeName[128] = {};
        FormatIpcNames(g_master->Prefix, shmName, mtxName, mWakeName);
        g_master->ShmMutex = (void*)::CreateMutexW(nullptr, FALSE, (const wchar_t*)mtxName);
        g_master->StopEvent = (void*)::CreateEventW(nullptr, TRUE, FALSE, nullptr);
        g_master->RebuildEvent = (void*)::CreateEventW(nullptr, FALSE, FALSE, nullptr);
        g_master->MasterWakeEvent = (void*)::CreateEventW(nullptr, FALSE, FALSE, (const wchar_t*)mWakeName);
        for (u8 i = 0; i < (u8)MaxSatelliteSlots; i++)
        {
            SChar slotWake[128] = {};
            FormatSlotWakeName(g_master->Prefix, i, slotWake);
            g_master->SlotWakeEvents[i] = (void*)::CreateEventW(nullptr, FALSE, FALSE, (const wchar_t*)slotWake);
        }

        HANDLE hMap = ::CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD)sizeof(SatelliteSharedBlock),
                                           (const wchar_t*)shmName);
        if (!hMap) return;
        g_master->ShmHandle = (void*)hMap;
        auto* shm = static_cast<SatelliteSharedBlock*>(::MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SatelliteSharedBlock)));
        if (!shm) return;
        g_master->Shm = shm;
        memset(shm, 0, sizeof(SatelliteSharedBlock));
        shm->Magic = kShmMagic;
        shm->Version = kShmVersion;
        shm->MasterPid = pid;
        StoreHwndPair(&shm->MasterHwndLo, &shm->MasterHwndHi, Host::GetNativeWindowHandle());

        HANDLE hJob = ::CreateJobObjectW(nullptr, nullptr);
        if (hJob)
        {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli = {};
            jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            if (::SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli)))
                g_master->JobHandle = (void*)hJob;
            else
                ::CloseHandle(hJob);
        }

        if (eng && LockShm(g_master->ShmMutex))
        {
            PopulateShmMarketLocked(shm, eng);
            g_master->LastMarketSig = BuildMarketSig(eng);
            g_master->ViewportEpoch = 1u;
            const bool initDark = UI::Theme::GetColor(UI::Theme::ColorToken::Background).R < 128;
            const UiDiffSignature initUi = {true,
                                            initDark,
                                            eng->Prefs.LightChartPaperWell,
                                            false,
                                            eng->Prefs.MagneticWindowSnap,
                                            eng->Prefs.UseBundledFonts,
                                            eng->Language,
                                            72.0f,
                                            0.0f,
                                            1u,
                                            0u};
            PopulateShmUiLocked(shm, initUi);
            g_master->LastUiSig = initUi;
            UnlockShm(g_master->ShmMutex);
        }

        EnsureMasterSnapSubclassed();
        SyncMasterVisibleRectAndFollow(Host::GetNativeWindowHandle(), false);

        if (g_master->StopEvent && g_master->MasterWakeEvent && g_master->RebuildEvent)
        {
            SThreadStart(&g_master->WatcherThread, MasterWatcherThreadMain, g_master);
            g_master->ThreadStarted = true;
        }
    }

    void RestoreSavedDetachedWindows(EngineState* eng)
    {
        if (!eng) return;
        eng->Prefs.SyncLegacySubBoolsFromMask();
        eng->Prefs.DetachedDeckMask = (u8)(eng->Prefs.DetachedDeckMask & AllDeckModulesMask);
        if (UI::IsAutomated()) return;
        for (u8 i = 0; i < (u8)MaxSatelliteSlots; i++)
            if (IsSlotDetachedInPrefs(eng, i)) (void)PopOutSlot(eng, i, false);
    }

    bool PopOutIndicator(EngineState* eng, u8 indIdx, bool placeAtCursorScreenPos)
    {
        if (indIdx >= MaxSubIndicators) return false;
        return PopOutSlot(eng, indIdx, placeAtCursorScreenPos);
    }

    void DockIndicator(EngineState* eng, u8 indIdx)
    {
        if (!eng || indIdx >= MaxSubIndicators) return;
        eng->Prefs.SetSubDetached(indIdx, false);
        CloseSlotsByMask(eng, 1u << indIdx, 50u);
    }

    void DockAllIndicators(EngineState* eng)
    {
        if (!eng) return;
        eng->Prefs.DetachedIndicatorMask = 0u;
        CloseSlotsByMask(eng, AllSubIndicatorsMask, 60u);
    }

    bool IsIndicatorWindowOpen(const EngineState* eng, u8 indIdx)
    {
        if (!eng || indIdx >= MaxSubIndicators) return false;
        if (UI::IsAutomated()) return eng->Prefs.IsSubDetached(indIdx);
        if (!g_master) return false;
        SLockAcquire(&g_master->ProcLock);
        const bool active = g_master->Procs[indIdx].Active;
        SLockRelease(&g_master->ProcLock);
        return active && eng->Prefs.IsSubDetached(indIdx);
    }

    bool SyncMasterFrame(EngineState* eng, bool darkTheme, f32* ioVisibleBarsF, f32* ioTargetVisibleBarsF, f32* ioPanBarsF,
                         f32* ioTargetPanBarsF, u32 masterHoverIdx, bool masterHoverActive, u32* outRemoteHoverIdx,
                         bool* outRemoteHoverActive, bool okxSyncInFlight)
    {
        if (outRemoteHoverIdx) *outRemoteHoverIdx = 0u;
        if (outRemoteHoverActive) *outRemoteHoverActive = false;
        if (!eng) return false;
        if (UI::IsAutomated() || !g_master || !g_master->Shm)
        {
            eng->Prefs.SyncLegacySubBoolsFromMask();
            return false;
        }

        void* masterHwnd = Host::GetNativeWindowHandle();
        StoreHwndPair(&g_master->Shm->MasterHwndLo, &g_master->Shm->MasterHwndHi, masterHwnd);
        EnsureMasterSnapSubclassed();
        SAtomicStore(&g_master->MagneticSnapAtomic, eng->Prefs.MagneticWindowSnap ? 1u : 0u);
        SyncMasterVisibleRectAndFollow(masterHwnd, true);
        SyncMasterWindowCoupling(masterHwnd);

        SatelliteSharedBlock* shm = g_master->Shm;
        bool viewportUpdatedBySat = false;
        bool persistDirty = false;
        u32 activeMask = 0u;
        u32 closeDirectMask = 0u;
        u32 reapMask = 0u;
        u32 reapRedockMask = 0u;

        for (u8 i = 0; i < (u8)MaxSatelliteSlots; i++)
        {
            SLockAcquire(&g_master->ProcLock);
            const bool active = g_master->Procs[i].Active;
            HANDLE hProc = (HANDLE)g_master->Procs[i].ProcessHandle;
            const u32 childPid = g_master->Procs[i].ProcessId;
            SLockRelease(&g_master->ProcLock);
            if (!active || !hProc) continue;

            SatelliteSlot& slot = shm->Slots[i];
            const bool redockReq = (SAtomicLoad(&slot.RedockRequested) != 0u);
            const bool exited = (SAtomicLoad(&slot.ClientExited) != 0u) || (::WaitForSingleObject(hProc, 0u) == WAIT_OBJECT_0);
            if (redockReq || exited)
            {
                reapMask |= (1u << i);
                // Deck modules always redock (both [停靠] and OS close); indicators redock only on explicit [停靠].
                if (IsDeckSlot(i) || redockReq || SAtomicLoad(&slot.ClosedByRedock) != 0u) reapRedockMask |= (1u << i);
                continue;
            }
            if (!IsSlotDetachedInPrefs(eng, i))
            {
                closeDirectMask |= (1u << i);
                continue;
            }
            activeMask |= (1u << i);
            i32 minW = 0, minH = 0;
            SlotMinSize(i, &minW, &minH);
            WindowPlacement::CaptureForeignWindow(LoadSlotNativeHwnd(slot), childPid, SlotPrefPlacement(eng, i), minW, minH);
        }

        if (reapMask != 0u)
        {
            CloseMasterSlotsByMask(eng, reapMask, 25u, true, false);
            for (u8 i = 0; i < (u8)MaxSatelliteSlots; i++)
            {
                if ((reapMask & (1u << i)) == 0u) continue;
                if ((reapRedockMask & (1u << i)) != 0u)
                    SetSlotDetachedInPrefs(eng, i, false);
                else
                    eng->Prefs.SetSubActive(i, false);
            }
            persistDirty = true;
        }
        if (closeDirectMask != 0u)
        {
            CloseMasterSlotsByMask(eng, closeDirectMask, 40u, true, false);
            persistDirty = true;
        }
        const bool anyActiveSat = activeMask != 0u;
        const bool anyActiveInd = (activeMask & AllSubIndicatorsMask) != 0u;
        if (!anyActiveInd)
        {
            g_master->CachedRemoteHoverActive = false;
            g_master->CachedRemoteHoverIdx = 0u;
        }

        const u32 dirtyGen = SAtomicLoad(&shm->ClientDirtyGen);
        if (anyActiveSat && (dirtyGen != g_master->LastSeenClientDirtyGen || reapMask != 0u || closeDirectMask != 0u) &&
            LockShm(g_master->ShmMutex, 25u))
        {
            g_master->LastSeenClientDirtyGen = SAtomicLoad(&shm->ClientDirtyGen);
            u64 newestHoverTick = 0;
            u32 bestHoverIdx = 0;
            bool anyHover = false;

            for (u8 i = 0; i < (u8)MaxSatelliteSlots; i++)
            {
                if (!g_master->Procs[i].Active) continue;
                const SatelliteSlot& slot = shm->Slots[i];
                WindowPlacementState* pref = SlotPrefPlacement(eng, i);
                if (slot.HasLivePlacement && IsValidSlotPlacement(slot.LivePlacement, i) && !SamePlacement(*pref, slot.LivePlacement))
                    *pref = slot.LivePlacement;
                if (slot.SnapToggleSeq != 0u && slot.SnapToggleSeq != g_master->Procs[i].LastSnapToggleSeq)
                {
                    g_master->Procs[i].LastSnapToggleSeq = slot.SnapToggleSeq;
                    const bool newSnap = (slot.SnapToggleValue != 0u);
                    if (eng->Prefs.MagneticWindowSnap != newSnap)
                    {
                        eng->Prefs.MagneticWindowSnap = newSnap;
                        SAtomicStore(&g_master->MagneticSnapAtomic, newSnap ? 1u : 0u);
                        persistDirty = true;
                    }
                }
                if (IsDeckSlot(i)) continue;
                if (slot.ViewportCmdSeq != 0u && slot.ViewportCmdSeq != g_master->Procs[i].LastViewportCmdSeq)
                {
                    g_master->Procs[i].LastViewportCmdSeq = slot.ViewportCmdSeq;
                    const f32 vis = ClampF32(slot.TargetVisibleBarsF, 2.0f, 640.0f);
                    const f32 pan = ClampF32(slot.TargetPanBarsF, 0.0f, (f32)MaxCandles);
                    if (ioVisibleBarsF) *ioVisibleBarsF = vis;
                    if (ioTargetVisibleBarsF) *ioTargetVisibleBarsF = vis;
                    if (ioPanBarsF) *ioPanBarsF = pan;
                    if (ioTargetPanBarsF) *ioTargetPanBarsF = pan;
                    viewportUpdatedBySat = true;
                }
                if (slot.HoverActive != 0u && slot.HoverTickMs >= newestHoverTick)
                {
                    newestHoverTick = slot.HoverTickMs;
                    bestHoverIdx = slot.HoverInspectIdx;
                    anyHover = true;
                }
            }
            g_master->CachedRemoteHoverActive = anyHover;
            g_master->CachedRemoteHoverIdx = anyHover ? bestHoverIdx : 0u;
            UnlockShm(g_master->ShmMutex);
        }

        if (g_master->CachedRemoteHoverActive)
        {
            if (outRemoteHoverIdx) *outRemoteHoverIdx = g_master->CachedRemoteHoverIdx;
            if (outRemoteHoverActive) *outRemoteHoverActive = true;
        }
        if (persistDirty) SaveEngineState(eng);
        if (!anyActiveSat) return viewportUpdatedBySat;

        const MarketDiffSignature curMkt = BuildMarketSig(eng);
        const bool mktChanged = anyActiveInd && !SameMarketSig(curMkt, g_master->LastMarketSig);
        const f32 effVis = ioVisibleBarsF ? *ioVisibleBarsF : 72.0f;
        const f32 effPan = ioPanBarsF ? *ioPanBarsF : 0.0f;
        if (viewportUpdatedBySat || !g_master->LastUiSig.Valid || std::fabs(effVis - g_master->LastUiSig.VisibleBarsF) > 1e-3f ||
            std::fabs(effPan - g_master->LastUiSig.PanBarsF) > 1e-3f)
        {
            g_master->ViewportEpoch++;
        }

        const bool effHoverActive = masterHoverActive || g_master->CachedRemoteHoverActive;
        const u32 effHoverIdx =
            masterHoverActive ? masterHoverIdx : (g_master->CachedRemoteHoverActive ? g_master->CachedRemoteHoverIdx : 0u);
        const UiDiffSignature curUi = {true,
                                       darkTheme,
                                       eng->Prefs.LightChartPaperWell,
                                       effHoverActive,
                                       eng->Prefs.MagneticWindowSnap,
                                       eng->Prefs.UseBundledFonts,
                                       eng->Language,
                                       effVis,
                                       effPan,
                                       g_master->ViewportEpoch,
                                       effHoverIdx};
        const bool uiChanged =
            !g_master->LastUiSig.Valid || curUi.DarkTheme != g_master->LastUiSig.DarkTheme ||
            curUi.LightPaperWell != g_master->LastUiSig.LightPaperWell || curUi.MagneticSnap != g_master->LastUiSig.MagneticSnap ||
            curUi.UseBundledFonts != g_master->LastUiSig.UseBundledFonts || curUi.Language != g_master->LastUiSig.Language ||
            curUi.ViewportEpoch != g_master->LastUiSig.ViewportEpoch || curUi.HoverActive != g_master->LastUiSig.HoverActive ||
            (curUi.HoverActive && curUi.HoverIdx != g_master->LastUiSig.HoverIdx);

        u32 wakeMask = 0u;
        if ((mktChanged || uiChanged) && LockShm(g_master->ShmMutex, 25u))
        {
            if (mktChanged)
            {
                PopulateShmMarketLocked(shm, eng);
                g_master->LastMarketSig = curMkt;
                wakeMask |= activeMask & AllSubIndicatorsMask;
            }
            if (uiChanged)
            {
                PopulateShmUiLocked(shm, curUi);
                g_master->LastUiSig = curUi;
                wakeMask |= activeMask;
            }
            UnlockShm(g_master->ShmMutex);
        }
        if ((activeMask & kDeckSlotsMask) != 0u &&
            PopulateDeckPayloadIfChanged(shm, g_master->ShmMutex, eng, okxSyncInFlight, &g_master->LastCatalogCount))
            wakeMask |= activeMask & kDeckSlotsMask;

        for (u8 i = 0; i < (u8)MaxSatelliteSlots; i++)
            if ((wakeMask & (1u << i)) != 0u && g_master->SlotWakeEvents[i]) ::SetEvent((HANDLE)g_master->SlotWakeEvents[i]);
        return viewportUpdatedBySat;
    }

    void ShutdownMaster(EngineState* eng)
    {
        if (!g_master) return;
        SAtomicStore(&g_master->ShuttingDown, 1u);
        UnsubclassMasterSnap();
        if (g_master->ThreadStarted)
        {
            if (g_master->StopEvent) ::SetEvent((HANDLE)g_master->StopEvent);
            SThreadJoin(&g_master->WatcherThread);
            g_master->ThreadStarted = false;
        }

        // Captures live rects & closes open satellites while keeping detached masks intact for next launch.
        CloseMasterSlotsByMask(eng, kAllSatelliteSlotsMask, 70u, false, true);

        if (g_master->JobHandle) ::CloseHandle((HANDLE)g_master->JobHandle);
        if (g_master->Shm) ::UnmapViewOfFile(g_master->Shm);
        if (g_master->ShmHandle) ::CloseHandle((HANDLE)g_master->ShmHandle);
        if (g_master->ShmMutex) ::CloseHandle((HANDLE)g_master->ShmMutex);
        if (g_master->StopEvent) ::CloseHandle((HANDLE)g_master->StopEvent);
        if (g_master->RebuildEvent) ::CloseHandle((HANDLE)g_master->RebuildEvent);
        if (g_master->MasterWakeEvent) ::CloseHandle((HANDLE)g_master->MasterWakeEvent);
        for (u8 i = 0; i < (u8)MaxSatelliteSlots; i++)
            if (g_master->SlotWakeEvents[i]) ::CloseHandle((HANDLE)g_master->SlotWakeEvents[i]);
        g_master = nullptr;
    }

#else
    namespace Detail
    {
        MasterState* GetMasterState()
        {
            return nullptr;
        }
        void CloseSlotsByMask(EngineState*, u32, u32)
        {
        }
        bool PopOutSlot(EngineState* eng, u8 slotIdx, bool)
        {
            if (!eng || slotIdx >= MaxSatelliteSlots) return false;
            i32 defW = 0, defH = 0;
            SlotDefaultSize(slotIdx, &defW, &defH);
            WindowPlacementState* pref =
                IsDeckSlot(slotIdx) ? &eng->Prefs.DeckWindows[slotIdx - MaxSubIndicators] : &eng->Prefs.IndicatorWindows[slotIdx];
            if (!IsValidSlotPlacement(*pref, slotIdx)) *pref = {true, false, 120 + (i32)slotIdx * 24, 160 + (i32)slotIdx * 28, defW, defH};
            if (IsDeckSlot(slotIdx))
                eng->Prefs.SetDeckDetached(slotIdx - MaxSubIndicators, true);
            else
                eng->Prefs.SetSubDetached(slotIdx, true);
            return true;
        }
    } // namespace Detail

    void InitializeMaster(SArena*, EngineState*)
    {
    }
    void RestoreSavedDetachedWindows(EngineState* eng)
    {
        if (eng) eng->Prefs.SyncLegacySubBoolsFromMask();
    }
    bool PopOutIndicator(EngineState* eng, u8 indIdx, bool atCursor)
    {
        return indIdx < MaxSubIndicators && PopOutSlot(eng, indIdx, atCursor);
    }
    void DockIndicator(EngineState* eng, u8 indIdx)
    {
        if (eng && indIdx < MaxSubIndicators) eng->Prefs.SetSubDetached(indIdx, false);
    }
    void DockAllIndicators(EngineState* eng)
    {
        if (eng) eng->Prefs.DetachedIndicatorMask = 0u;
    }
    bool IsIndicatorWindowOpen(const EngineState* eng, u8 indIdx)
    {
        return eng && indIdx < MaxSubIndicators && eng->Prefs.IsSubDetached(indIdx);
    }
    bool SyncMasterFrame(EngineState*, bool, f32*, f32*, f32*, f32*, u32, bool, u32* outRemoteHoverIdx, bool* outRemoteHoverActive, bool)
    {
        if (outRemoteHoverIdx) *outRemoteHoverIdx = 0u;
        if (outRemoteHoverActive) *outRemoteHoverActive = false;
        return false;
    }
    void ShutdownMaster(EngineState*)
    {
    }
#endif
} // namespace Trade::Satellite
