#include "loopui/loopui.h"
#include "loopui/host/host.h"
#include "core/i18n.h"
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

#include <cstddef>
#include <cstring>

namespace Trade::Satellite
{
    using namespace Detail;

#if defined(_WIN32)
    namespace
    {
        static_assert(sizeof(SChar) == sizeof(wchar_t), "SChar must match wchar_t on Win32");

        bool g_cliParsed = false;
        bool g_isSatellite = false;
        SatelliteKind g_satKind = SatelliteKind::None;
        u8 g_satelliteSlotIdx = 0;
        u8 g_satelliteIndIdx = 0;
        DeckModuleId g_satelliteDeckMod = DeckModuleId::Watchlist;
        SChar g_cliPrefix[96] = {};
        SChar g_satLogName[48] = {};
        SChar g_satAppDataDir[FileSystem::MaxPathLength] = {};
        ClientState* g_client = nullptr;

        bool IsSafeTokenChar(wchar_t c)
        {
            return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || c == L'_';
        }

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

        bool ParseBoundedDecimalArg(const wchar_t* s, u32 len, u32 exclusiveMax, u32* outVal)
        {
            if (len == 0) return false;
            u32 val = 0;
            for (u32 k = 0; k < len; k++)
            {
                if (s[k] < L'0' || s[k] > L'9') return false;
                val = val * 10u + (u32)(s[k] - L'0');
                if (val >= exclusiveMax) return false;
            }
            *outVal = val;
            return true;
        }

        void ParseSatelliteCommandLineOnce()
        {
            if (g_cliParsed) return;
            g_cliParsed = true;
            const wchar_t* p = ::GetCommandLineW();
            if (!p) return;

            SatelliteKind parsedKind = SatelliteKind::None;
            u32 parsedIdx = 0;
            wchar_t parsedPrefix[96] = {};

            while (*p)
            {
                while (*p && (u16)*p <= 32u)
                    p++;
                if (!*p) break;
                wchar_t token[256] = {};
                u32 tLen = 0;
                bool inQuotes = false;
                while (*p && (inQuotes || (u16)*p > 32u))
                {
                    if (*p == L'"')
                    {
                        inQuotes = !inQuotes;
                        p++;
                        continue;
                    }
                    if (tLen + 1u < 256u) token[tLen++] = *p;
                    p++;
                }
                token[tLen] = L'\0';

                u32 val = 0;
                if (tLen > 16u && wcsncmp(token, L"--satellite-ind=", 16u) == 0 &&
                    ParseBoundedDecimalArg(token + 16u, tLen - 16u, MaxSubIndicators, &val))
                {
                    parsedKind = SatelliteKind::Indicator;
                    parsedIdx = val;
                }
                else if (tLen > 17u && wcsncmp(token, L"--satellite-deck=", 17u) == 0 &&
                         ParseBoundedDecimalArg(token + 17u, tLen - 17u, MaxDeckModules, &val))
                {
                    parsedKind = SatelliteKind::DeckModule;
                    parsedIdx = val;
                }
                else if (tLen > 6u && wcsncmp(token, L"--shm=", 6u) == 0)
                {
                    const u32 sLen = tLen - 6u;
                    bool safe = (sLen >= 8u && sLen < 95u);
                    for (u32 k = 0; safe && k < sLen; k++)
                        safe = IsSafeTokenChar(token[6u + k]);
                    if (safe)
                    {
                        memcpy(parsedPrefix, token + 6u, (size_t)sLen * sizeof(wchar_t));
                        parsedPrefix[sLen] = L'\0';
                    }
                }
            }

            if (parsedKind != SatelliteKind::None && parsedPrefix[0] != L'\0')
            {
                g_isSatellite = true;
                g_satKind = parsedKind;
                if (parsedKind == SatelliteKind::DeckModule)
                {
                    g_satelliteDeckMod = (DeckModuleId)parsedIdx;
                    g_satelliteSlotIdx = (u8)(MaxSubIndicators + parsedIdx);
                    g_satelliteIndIdx = 0;
                }
                else
                {
                    g_satelliteIndIdx = (u8)parsedIdx;
                    g_satelliteSlotIdx = (u8)parsedIdx;
                }
                SStr_Copy(g_cliPrefix, 96, (const SChar*)parsedPrefix);
            }
        }

        void OnClientUiWake(void*)
        {
            if (!g_client) return;
            SAtomicStore(&g_client->UiWakePending, 0u);
            if (!g_client->Shm) return;
            SatelliteSlot& slot = g_client->Shm->Slots[g_satelliteSlotIdx];
            if (SAtomicLoad(&g_client->Shm->MasterShuttingDown) != 0u || SAtomicLoad(&slot.QuitRequested) != 0u)
            {
                Host::RequestShutdown();
                return;
            }
            if (SAtomicExchange(&slot.FocusRequested, 0u) != 0u)
            {
                HWND hwnd = (HWND)Host::GetNativeWindowHandle();
                if (hwnd && ::IsWindow(hwnd)) ::SetForegroundWindow(hwnd);
            }
        }

        void ClientWatcherThreadMain(void* user)
        {
            auto* st = static_cast<ClientState*>(user);
            HANDLE waits[3] = {(HANDLE)st->StopEvent, (HANDLE)st->SlotWakeEvent, (HANDLE)st->MasterProcHandle};
            const DWORD waitCount = st->MasterProcHandle ? 3u : 2u;
            for (;;)
            {
                if (SAtomicLoad(&st->ShuttingDown) != 0u) break;
                const DWORD w = ::WaitForMultipleObjects(waitCount, waits, FALSE, INFINITE);
                if (w == WAIT_OBJECT_0 || SAtomicLoad(&st->ShuttingDown) != 0u) break;
                if (w == WAIT_OBJECT_0 + 2u && st->Shm) SAtomicStore(&st->Shm->MasterShuttingDown, 1u);
                if (SAtomicCompareExchange(&st->UiWakePending, 0u, 1u)) EventQueue::Call(st->UiQueue, OnClientUiWake, nullptr);
                if (w == WAIT_OBJECT_0 + 2u) break;
            }
        }
    } // namespace

    namespace Detail
    {
        ClientState* GetClientState()
        {
            return g_client;
        }

        u8 GetClientSlotIndex()
        {
            return g_satelliteSlotIdx;
        }

        bool ClientBeginFrame(void** outHwnd)
        {
            if (outHwnd) *outHwnd = nullptr;
            if (!g_client || !g_client->Shm)
            {
                Host::RequestShutdown();
                return false;
            }

            SatelliteSharedBlock* shm = g_client->Shm;
            SatelliteSlot& slot = shm->Slots[g_satelliteSlotIdx];
            if (SAtomicLoad(&shm->MasterShuttingDown) != 0u || SAtomicLoad(&slot.QuitRequested) != 0u ||
                (g_client->MasterProcHandle && ::WaitForSingleObject((HANDLE)g_client->MasterProcHandle, 0u) == WAIT_OBJECT_0))
            {
                Host::RequestShutdown();
            }

            if (SAtomicLoad(&slot.ProcessId) == 0u) SAtomicStore(&slot.ProcessId, (u32)::GetCurrentProcessId());
            void* rawHwnd = Host::GetNativeWindowHandle();
            if (rawHwnd)
            {
                EnsureSatelliteSnapSubclassed(rawHwnd);
                if (LoadSlotNativeHwnd(slot) != rawHwnd) StoreSlotNativeHwnd(slot, rawHwnd);
            }
            if (outHwnd) *outHwnd = rawHwnd;
            return true;
        }

        void ClientSyncUiPayloadLocked()
        {
            SatelliteSharedBlock* shm = g_client->Shm;
            g_client->CachedSnap.Ready = (shm->Ui.Ready != 0u);
            g_client->CachedSnap.DarkTheme = (shm->Ui.DarkTheme != 0u);
            g_client->CachedSnap.LightPaperWell = (shm->Ui.LightPaperWell != 0u);
            g_client->CachedSnap.MagneticSnap = (shm->Ui.MagneticSnap != 0u);
            g_client->CachedSnap.UseBundledFonts = (shm->Ui.UseBundledFonts != 0u);
            SAtomicStore(&g_client->MagneticSnapAtomic, g_client->CachedSnap.MagneticSnap ? 1u : 0u);
            g_client->CachedSnap.Language = (shm->Ui.Language == (u8)UiLang::EnUS) ? UiLang::EnUS : UiLang::ZhCN;
            g_client->CachedSnap.IndicatorIdx = g_satelliteIndIdx;
            g_client->CachedSnap.VisibleBarsF = shm->Ui.VisibleBarsF > 1.0f ? shm->Ui.VisibleBarsF : 72.0f;
            g_client->CachedSnap.PanBarsF = shm->Ui.PanBarsF >= 0.0f ? shm->Ui.PanBarsF : 0.0f;
            g_client->CachedSnap.HoverInspectIdx = shm->Ui.HoverInspectIdx;
            g_client->CachedSnap.HoverActive = (shm->Ui.HoverActive != 0u);
            if (shm->Ui.ViewportEpoch != g_client->LastMasterViewportEpoch)
            {
                g_client->LastMasterViewportEpoch = shm->Ui.ViewportEpoch;
                g_client->LastSentVis = g_client->CachedSnap.VisibleBarsF;
                g_client->LastSentPan = g_client->CachedSnap.PanBarsF;
            }
            g_client->LastUiGen = SAtomicLoad(&shm->MasterUiGen);
        }

        void ClientEndFrame(void* rawHwnd, WindowPlacementState* ioLivePlacement)
        {
            if (!g_client || !g_client->Shm) return;
            if (rawHwnd) TryInitialSatelliteSnapAndPublish(rawHwnd, ioLivePlacement);
            ApplyClusterZOrder(g_client->Shm, -1);

            if (ioLivePlacement && IsValidSlotPlacement(*ioLivePlacement, g_satelliteSlotIdx) &&
                !SamePlacement(*ioLivePlacement, g_client->LastPublishedPlacement) && LockShm(g_client->ShmMutex, 25u))
            {
                SatelliteSlot& slot = g_client->Shm->Slots[g_satelliteSlotIdx];
                slot.LivePlacement = *ioLivePlacement;
                slot.HasLivePlacement = 1u;
                g_client->LastPublishedPlacement = *ioLivePlacement;
                SAtomicFetchAdd(&g_client->Shm->ClientDirtyGen, 1u);
                UnlockShm(g_client->ShmMutex);
                if (g_client->MasterWakeEvent) ::SetEvent((HANDLE)g_client->MasterWakeEvent);
            }
        }
    } // namespace Detail

    bool ConfigureIfSatellite(Host::Config& config)
    {
        ParseSatelliteCommandLineOnce();
        if (!g_isSatellite) return false;
        if (g_satKind == SatelliteKind::DeckModule)
            SStr_Format(g_satLogName, 48, S("ObsidianDraft_Deck%u"), (u32)g_satelliteDeckMod);
        else
            SStr_Format(g_satLogName, 48, S("ObsidianDraft_Sat%u"), (u32)g_satelliteIndIdx);
        config.LogName = g_satLogName;
        config.Automation = Host::AutomationMode::Off;

        wchar_t baseDir[FileSystem::MaxPathLength] = {};
        const DWORD expLen = ::ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\ObsidianDraft", baseDir, FileSystem::MaxPathLength);
        if (expLen > 0 && expLen + 20u < FileSystem::MaxPathLength)
        {
            (void)::CreateDirectoryW(baseDir, nullptr);
            if (g_satKind == SatelliteKind::DeckModule)
                SStr_Format(g_satAppDataDir, FileSystem::MaxPathLength, S("%s\\deck_%u"), (const SChar*)baseDir, (u32)g_satelliteDeckMod);
            else
                SStr_Format(g_satAppDataDir, FileSystem::MaxPathLength, S("%s\\sat_%u"), (const SChar*)baseDir, (u32)g_satelliteIndIdx);
            if (::CreateDirectoryW((const wchar_t*)g_satAppDataDir, nullptr) != 0 || ::GetLastError() == ERROR_ALREADY_EXISTS)
                config.AppDataDirectory = g_satAppDataDir;
        }
        return true;
    }

    bool IsSatelliteProcess()
    {
        ParseSatelliteCommandLineOnce();
        return g_isSatellite;
    }

    SatelliteKind GetSatelliteKind()
    {
        ParseSatelliteCommandLineOnce();
        return g_satKind;
    }

    bool IsDeckSatelliteProcess()
    {
        ParseSatelliteCommandLineOnce();
        return g_satKind == SatelliteKind::DeckModule;
    }

    u8 GetSatelliteIndicatorIndex()
    {
        ParseSatelliteCommandLineOnce();
        return g_satelliteIndIdx;
    }

    DeckModuleId GetSatelliteDeckModule()
    {
        ParseSatelliteCommandLineOnce();
        return g_satelliteDeckMod;
    }

    void GetSatelliteMinSize(i32* outMinW, i32* outMinH)
    {
        ParseSatelliteCommandLineOnce();
        i32 minW = kSatMinWidth, minH = kSatMinHeight;
        if (g_isSatellite) SlotMinSize(g_satelliteSlotIdx, &minW, &minH);
        if (outMinW) *outMinW = minW;
        if (outMinH) *outMinH = minH;
    }

    void InitializeClient(SArena* permanentArena, WindowPlacementState* outInitialPlacement)
    {
        ParseSatelliteCommandLineOnce();
        i32 defW = kSatDefaultWidth, defH = kSatDefaultHeight;
        if (g_isSatellite) SlotDefaultSize(g_satelliteSlotIdx, &defW, &defH);
        if (outInitialPlacement) *outInitialPlacement = {true, false, 160, 540, defW, defH};
        if (!g_isSatellite || !permanentArena || g_cliPrefix[0] == u'\0')
        {
            Host::RequestShutdown();
            return;
        }

        g_client = SArena_Push<ClientState>(permanentArena);
        memset(g_client, 0, sizeof(*g_client));
        g_client->UiQueue = EventQueue::Current();
        g_client->CachedSnap.IndicatorIdx = g_satelliteIndIdx;
        g_client->CachedSnap.MagneticSnap = true;
        SAtomicStore(&g_client->MagneticSnapAtomic, 1u);

        SChar shmName[128] = {}, mtxName[128] = {}, mWakeName[128] = {}, sWakeName[128] = {};
        FormatIpcNames(g_cliPrefix, shmName, mtxName, mWakeName);
        FormatSlotWakeName(g_cliPrefix, g_satelliteSlotIdx, sWakeName);

        HANDLE hMap = ::OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, (const wchar_t*)shmName);
        if (!hMap)
        {
            Host::RequestShutdown();
            return;
        }
        g_client->ShmHandle = (void*)hMap;
        auto* shm = static_cast<SatelliteSharedBlock*>(::MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SatelliteSharedBlock)));
        if (!shm || shm->Magic != kShmMagic || shm->Version != kShmVersion)
        {
            Host::RequestShutdown();
            return;
        }
        g_client->Shm = shm;
        g_client->ShmMutex = (void*)::OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, (const wchar_t*)mtxName);
        g_client->MasterWakeEvent = (void*)::OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, (const wchar_t*)mWakeName);
        g_client->SlotWakeEvent = (void*)::OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, (const wchar_t*)sWakeName);
        g_client->StopEvent = (void*)::CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (shm->MasterPid != 0) g_client->MasterProcHandle = (void*)::OpenProcess(SYNCHRONIZE, FALSE, (DWORD)shm->MasterPid);

        if (LockShm(g_client->ShmMutex, 100u))
        {
            const bool initSnap = (shm->Ui.Ready != 0u) ? (shm->Ui.MagneticSnap != 0u) : true;
            g_client->CachedSnap.MagneticSnap = initSnap;
            SAtomicStore(&g_client->MagneticSnapAtomic, initSnap ? 1u : 0u);
            const WindowPlacementState initPl = shm->Slots[g_satelliteSlotIdx].InitialPlacement;
            if (outInitialPlacement && IsValidSlotPlacement(initPl, g_satelliteSlotIdx))
            {
                *outInitialPlacement = initPl;
                g_client->LastPublishedPlacement = initPl;
            }
            UnlockShm(g_client->ShmMutex);
        }

        SatelliteSlot& slot = shm->Slots[g_satelliteSlotIdx];
        SAtomicStore(&slot.ProcessId, (u32)::GetCurrentProcessId());
        void* rawHwnd = Host::GetNativeWindowHandle();
        HWND hwnd = (HWND)rawHwnd;
        if (hwnd && ::IsWindow(hwnd))
        {
            StoreSlotNativeHwnd(slot, rawHwnd);
            const SChar* code = (g_satKind == SatelliteKind::DeckModule) ? I18n::DeckModuleCode((u32)g_satelliteDeckMod)
                                                                         : I18n::SubIndicatorCode((u32)g_satelliteIndIdx);
            SChar initTitle[96] = {};
            SStr_Format(initTitle, 96, S("ObsidianDraft // %s"), code);
            ::SetWindowTextW(hwnd, (const wchar_t*)initTitle);
            EnsureSatelliteSnapSubclassed(rawHwnd);
        }

        if (g_client->StopEvent && g_client->SlotWakeEvent)
        {
            SThreadStart(&g_client->WatcherThread, ClientWatcherThreadMain, g_client);
            g_client->ThreadStarted = true;
        }
    }

    bool ReadClientSnapshot(ClientSnapshot* outSnap, WindowPlacementState* ioLivePlacement)
    {
        if (!outSnap) return false;
        void* rawHwnd = nullptr;
        if (!ClientBeginFrame(&rawHwnd))
        {
            memset(outSnap, 0, sizeof(*outSnap));
            outSnap->IndicatorIdx = g_satelliteIndIdx;
            return false;
        }

        SatelliteSharedBlock* shm = g_client->Shm;
        const u32 curMktGen = SAtomicLoad(&shm->MasterMarketGen);
        const u32 curUiGen = SAtomicLoad(&shm->MasterUiGen);
        if ((curMktGen != g_client->LastMarketGen || curUiGen != g_client->LastUiGen || !g_client->CachedSnap.Ready) &&
            LockShm(g_client->ShmMutex, 50u))
        {
            if (curUiGen != g_client->LastUiGen || !g_client->CachedSnap.Ready) ClientSyncUiPayloadLocked();
            if (curMktGen != g_client->LastMarketGen || !g_client->CachedSnap.Ready)
            {
                const u32 cnt = shm->Market.CandleCount <= MaxCandles ? shm->Market.CandleCount : MaxCandles;
                g_client->CachedSnap.SelectedBarIndex = shm->Market.SelectedBarIndex;
                g_client->CachedSnap.CandleResetRev = shm->Market.CandleResetRev;
                g_client->CachedSnap.CandleCount = cnt;
                memcpy(&g_client->CachedSnap.Spec, &shm->Market.Spec, sizeof(InstrumentSpec));
                if (cnt > 0) memcpy(g_client->CachedSnap.Candles, shm->Market.Candles, (size_t)cnt * sizeof(CandleBar));
                g_client->LastMarketGen = SAtomicLoad(&shm->MasterMarketGen);
            }
            UnlockShm(g_client->ShmMutex);

            if (rawHwnd && g_client->CachedSnap.Spec.InstId[0] != u'\0' &&
                SStr_Compare(g_client->LastTitleInstId, g_client->CachedSnap.Spec.InstId) != 0)
            {
                SStr_Copy(g_client->LastTitleInstId, 32, g_client->CachedSnap.Spec.InstId);
                SChar wndTitle[128] = {};
                SStr_Format(wndTitle, 128, S("ObsidianDraft // %s · %s"), I18n::SubIndicatorCode((u32)g_satelliteIndIdx),
                            g_client->LastTitleInstId);
                ::SetWindowTextW((HWND)rawHwnd, (const wchar_t*)wndTitle);
            }
        }

        ClientEndFrame(rawHwnd, ioLivePlacement);
        const size_t copyBytes = offsetof(ClientSnapshot, Candles) + (size_t)g_client->CachedSnap.CandleCount * sizeof(CandleBar);
        memcpy(outSnap, &g_client->CachedSnap, copyBytes);
        return outSnap->Ready;
    }

    void PushClientViewport(f32 targetVisibleBarsF, f32 targetPanBarsF)
    {
        if (!g_client || !g_client->Shm || IsDeckSlot(g_satelliteSlotIdx)) return;
        const f32 vis = ClampF32(targetVisibleBarsF, 2.0f, 640.0f);
        const f32 pan = ClampF32(targetPanBarsF, 0.0f, (f32)MaxCandles);
        if (std::fabs(vis - g_client->LastSentVis) <= 1e-3f && std::fabs(pan - g_client->LastSentPan) <= 1e-3f) return;

        if (LockShm(g_client->ShmMutex, 25u))
        {
            SatelliteSlot& slot = g_client->Shm->Slots[g_satelliteSlotIdx];
            slot.TargetVisibleBarsF = vis;
            slot.TargetPanBarsF = pan;
            slot.ViewportCmdSeq = (slot.ViewportCmdSeq + 1u == 0u) ? 1u : (slot.ViewportCmdSeq + 1u);
            g_client->LastSentVis = vis;
            g_client->LastSentPan = pan;
            SAtomicFetchAdd(&g_client->Shm->ClientDirtyGen, 1u);
            UnlockShm(g_client->ShmMutex);
            if (g_client->MasterWakeEvent) ::SetEvent((HANDLE)g_client->MasterWakeEvent);
        }
    }

    void PushClientHover(u32 inspectIdx, bool active)
    {
        if (!g_client || !g_client->Shm || IsDeckSlot(g_satelliteSlotIdx)) return;
        if (!active && !g_client->LastSentHoverActive) return;
        if (active && g_client->LastSentHoverActive && g_client->LastSentHoverIdx == inspectIdx) return;

        if (LockShm(g_client->ShmMutex, 20u))
        {
            SatelliteSlot& slot = g_client->Shm->Slots[g_satelliteSlotIdx];
            slot.HoverInspectIdx = inspectIdx;
            slot.HoverActive = active ? 1u : 0u;
            slot.HoverTickMs = (u64)::GetTickCount64();
            g_client->LastSentHoverIdx = inspectIdx;
            g_client->LastSentHoverActive = active;
            SAtomicFetchAdd(&g_client->Shm->ClientDirtyGen, 1u);
            UnlockShm(g_client->ShmMutex);
            if (g_client->MasterWakeEvent) ::SetEvent((HANDLE)g_client->MasterWakeEvent);
        }
    }

    void SetClientMagneticSnap(bool enabled)
    {
        if (!g_client || !g_client->Shm) return;
        g_client->CachedSnap.MagneticSnap = enabled;
        SAtomicStore(&g_client->MagneticSnapAtomic, enabled ? 1u : 0u);
        if (LockShm(g_client->ShmMutex, 25u))
        {
            SatelliteSlot& slot = g_client->Shm->Slots[g_satelliteSlotIdx];
            slot.SnapToggleValue = enabled ? 1u : 0u;
            slot.SnapToggleSeq = (slot.SnapToggleSeq + 1u == 0u) ? 1u : (slot.SnapToggleSeq + 1u);
            SAtomicFetchAdd(&g_client->Shm->ClientDirtyGen, 1u);
            UnlockShm(g_client->ShmMutex);
            if (g_client->MasterWakeEvent) ::SetEvent((HANDLE)g_client->MasterWakeEvent);
        }
    }

    void RequestClientRedock()
    {
        if (!g_client || !g_client->Shm)
        {
            Host::RequestShutdown();
            return;
        }
        g_client->RedockTriggered = true;
        SatelliteSlot& slot = g_client->Shm->Slots[g_satelliteSlotIdx];
        SAtomicStore(&slot.ClosedByRedock, 1u);
        SAtomicStore(&slot.RedockRequested, 1u);
        SAtomicFetchAdd(&g_client->Shm->ClientDirtyGen, 1u);
        if (g_client->MasterWakeEvent) ::SetEvent((HANDLE)g_client->MasterWakeEvent);
        Host::RequestShutdown();
    }

    void ShutdownClient(const WindowPlacementState& finalPlacement, bool closedByRedock)
    {
        if (!g_client) return;
        SAtomicStore(&g_client->ShuttingDown, 1u);
        UnsubclassSatelliteSnap();
        if (g_client->ThreadStarted)
        {
            if (g_client->StopEvent) ::SetEvent((HANDLE)g_client->StopEvent);
            SThreadJoin(&g_client->WatcherThread);
            g_client->ThreadStarted = false;
        }

        if (g_client->Shm)
        {
            SatelliteSlot& slot = g_client->Shm->Slots[g_satelliteSlotIdx];
            if (LockShm(g_client->ShmMutex, 40u))
            {
                if (IsValidSlotPlacement(finalPlacement, g_satelliteSlotIdx))
                {
                    slot.LivePlacement = finalPlacement;
                    slot.HasLivePlacement = 1u;
                }
                slot.HoverActive = 0u;
                UnlockShm(g_client->ShmMutex);
            }
            SAtomicStore(&slot.HasVisRect, 0u);
            SAtomicStore(&slot.ClosedByRedock, (IsDeckSlot(g_satelliteSlotIdx) || closedByRedock || g_client->RedockTriggered) ? 1u : 0u);
            SAtomicStore(&slot.ClientExited, 1u);
            SAtomicFetchAdd(&g_client->Shm->ClientDirtyGen, 1u);
            if (g_client->MasterWakeEvent) ::SetEvent((HANDLE)g_client->MasterWakeEvent);
        }

        if (g_client->Shm) ::UnmapViewOfFile(g_client->Shm);
        if (g_client->ShmHandle) ::CloseHandle((HANDLE)g_client->ShmHandle);
        if (g_client->ShmMutex) ::CloseHandle((HANDLE)g_client->ShmMutex);
        if (g_client->MasterWakeEvent) ::CloseHandle((HANDLE)g_client->MasterWakeEvent);
        if (g_client->SlotWakeEvent) ::CloseHandle((HANDLE)g_client->SlotWakeEvent);
        if (g_client->StopEvent) ::CloseHandle((HANDLE)g_client->StopEvent);
        if (g_client->MasterProcHandle) ::CloseHandle((HANDLE)g_client->MasterProcHandle);
        g_client = nullptr;
    }

#else
    namespace Detail
    {
        ClientState* GetClientState()
        {
            return nullptr;
        }
        u8 GetClientSlotIndex()
        {
            return 0;
        }
        bool ClientBeginFrame(void** outHwnd)
        {
            if (outHwnd) *outHwnd = nullptr;
            return false;
        }
        void ClientSyncUiPayloadLocked()
        {
        }
        void ClientEndFrame(void*, WindowPlacementState*)
        {
        }
    } // namespace Detail

    bool ConfigureIfSatellite(Host::Config&)
    {
        return false;
    }
    bool IsSatelliteProcess()
    {
        return false;
    }
    SatelliteKind GetSatelliteKind()
    {
        return SatelliteKind::None;
    }
    bool IsDeckSatelliteProcess()
    {
        return false;
    }
    u8 GetSatelliteIndicatorIndex()
    {
        return 0;
    }
    DeckModuleId GetSatelliteDeckModule()
    {
        return DeckModuleId::Watchlist;
    }
    void GetSatelliteMinSize(i32* outMinW, i32* outMinH)
    {
        if (outMinW) *outMinW = kSatMinWidth;
        if (outMinH) *outMinH = kSatMinHeight;
    }
    void InitializeClient(SArena*, WindowPlacementState* outInitialPlacement)
    {
        if (outInitialPlacement) *outInitialPlacement = {true, false, 160, 540, kSatDefaultWidth, kSatDefaultHeight};
    }
    bool ReadClientSnapshot(ClientSnapshot* outSnap, WindowPlacementState*)
    {
        if (outSnap) memset(outSnap, 0, sizeof(*outSnap));
        return false;
    }
    void PushClientViewport(f32, f32)
    {
    }
    void PushClientHover(u32, bool)
    {
    }
    void SetClientMagneticSnap(bool)
    {
    }
    void RequestClientRedock()
    {
    }
    void ShutdownClient(const WindowPlacementState&, bool)
    {
    }
#endif
} // namespace Trade::Satellite
