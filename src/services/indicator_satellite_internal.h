#pragma once
#include "services/indicator_satellite.h"
#include <cmath>
#include <cstdint>

namespace Trade::Satellite::Detail
{
    inline constexpr u32 kShmMagic = 0x45465341u; // 'EFSA'
    inline constexpr u32 kShmVersion = 7u;
    inline constexpr i32 kSatMinWidth = 360;
    inline constexpr i32 kSatMinHeight = 160;
    inline constexpr i32 kSatDefaultWidth = 720;
    inline constexpr i32 kSatDefaultHeight = 250;
    inline constexpr i32 kMagneticSnapDistPx = 14;
    inline constexpr i32 kMagneticGlueTolPx = 2;
    inline constexpr u32 kDeckCmdRingSize = 32u;
    inline constexpr u32 kAllSatelliteSlotsMask = (1u << MaxSatelliteSlots) - 1u;
    inline constexpr u32 kDeckSlotsMask = AllDeckModulesMask << MaxSubIndicators;

    struct SnapRect32
    {
        i32 Left;
        i32 Top;
        i32 Right;
        i32 Bottom;
    };

    struct MasterMarketPayload
    {
        u32 SelectedInstIdx;
        u32 SelectedBarIndex;
        u32 CandleResetRev;
        u32 CandleCount;
        InstrumentSpec Spec;
        CandleBar Candles[MaxCandles];
    };

    struct MasterUiPayload
    {
        u8 Ready;
        u8 DarkTheme;
        u8 LightPaperWell;
        u8 Language;
        f32 VisibleBarsF;
        f32 PanBarsF;
        u32 ViewportEpoch;
        u32 HoverInspectIdx;
        u8 HoverActive;
        u8 MagneticSnap;
        u8 UseBundledFonts;
        u8 Reserved;
    };

    struct TopBboQuote
    {
        f64 BidPx;
        f64 BidSz;
        f64 AskPx;
        f64 AskSz;
        u64 UpdatedMs;
    };

    struct MasterDeckPayload
    {
        u32 InstrumentCount;
        u32 SelectedInstrument;
        u32 SelectedBarIndex;
        u32 SelectedTradeCount;
        StreamMode MarketStreamMode;
        TradingMode Mode;
        u8 OkxSyncInFlight;
        u8 Reserved;
        u64 LastMarketUpdateMs;
        u64 LiveServerEpochMs;
        InstrumentSpec Instruments[MaxInstruments];
        bool HasLiveBook[MaxInstruments];
        TopBboQuote InstrumentBbo[MaxInstruments];
        OrderBookSnapshot SelectedBook;
        BookDepletionOverlay SelectedDepletion;
        MarketTradeItem SelectedTrades[MaxRecentTrades];
        TechnicalSnapshot SelectedTechnicals;
        PaperLedger SimLedger;
        OkxRealSnapshot RealOkx;
        UiPreferences Prefs;
        u32 ToastWriteSeq;
        EngineToastItem ToastRing[MaxToastSlots];
    };

    struct MasterCatalogPayload
    {
        u32 CatalogCount;
        CatalogInstrument Catalog[MaxCatalogItems];
    };

    struct SatelliteSlot
    {
        WindowPlacementState InitialPlacement;
        WindowPlacementState LivePlacement;
        u32 HasLivePlacement;
        SnapRect32 VisRect;
        u32 HasVisRect;
        u32 NativeHwndLo;
        u32 NativeHwndHi;
        u32 ProcessId;
        u32 QuitRequested;
        u32 FocusRequested;
        u32 RedockRequested;
        u32 ClientExited;
        u32 ClosedByRedock;
        u32 ViewportCmdSeq;
        f32 TargetVisibleBarsF;
        f32 TargetPanBarsF;
        u32 HoverInspectIdx;
        u32 HoverActive;
        u64 HoverTickMs;
        u32 SnapToggleSeq;
        u32 SnapToggleValue;
        u32 CmdWriteSeq;
        SatelliteDeckCmd CmdRing[kDeckCmdRingSize];
    };

    struct SatelliteSharedBlock
    {
        u32 Magic;
        u32 Version;
        u32 MasterPid;
        u32 MasterShuttingDown;
        u32 MasterMarketGen;
        u32 MasterUiGen;
        u32 MasterDeckGen;
        u32 MasterCatalogGen;
        u32 ClientDirtyGen;
        u32 MasterHwndLo;
        u32 MasterHwndHi;
        SnapRect32 MasterVisRect;
        u32 MasterHasVisRect;
        SnapRect32 MasterChartVisRect;
        u32 MasterHasChartVisRect;
        MasterMarketPayload Market;
        MasterUiPayload Ui;
        MasterDeckPayload Deck;
        MasterCatalogPayload Catalog;
        SatelliteSlot Slots[MaxSatelliteSlots];
    };

    struct MarketDiffSignature
    {
        bool Valid;
        bool HasLive;
        u32 InstIdx;
        u32 BarIdx;
        u32 ResetRev;
        u32 Count;
        f64 LastPrice;
        f64 MarkPrice;
        f64 Change24hPct;
        u64 FirstTs;
        CandleBar TipBar;
    };

    struct UiDiffSignature
    {
        bool Valid;
        bool DarkTheme;
        bool LightPaperWell;
        bool HoverActive;
        bool MagneticSnap;
        bool UseBundledFonts;
        UiLang Language;
        f32 VisibleBarsF;
        f32 PanBarsF;
        u32 ViewportEpoch;
        u32 HoverIdx;
    };

    struct MasterSlotRuntime
    {
        bool Active;
        u32 ProcessId;
        void* ProcessHandle;
        u32 LastViewportCmdSeq;
        u32 LastSnapToggleSeq;
    };

    struct MasterState
    {
        EventQueue::Queue* UiQueue;
        SChar Prefix[96];
        void* ShmHandle;
        void* ShmMutex;
        void* JobHandle;
        void* StopEvent;
        void* RebuildEvent;
        void* MasterWakeEvent;
        SatelliteSharedBlock* Shm;
        void* SlotWakeEvents[MaxSatelliteSlots];
        SThread WatcherThread;
        bool ThreadStarted;
        bool CachedRemoteHoverActive;
        bool HasPrevMasterVis;
        bool MasterWasIconic;
        bool HasChartClientRect;
        u32 ShuttingDown;
        u32 UiWakePending;
        u32 MagneticSnapAtomic;
        u32 LastSeenClientDirtyGen;
        u32 ViewportEpoch;
        u32 CachedRemoteHoverIdx;
        u32 HiddenWithMasterMask;
        u32 LastCatalogCount;
        SnapRect32 PrevMasterVis;
        SnapRect32 ChartClientRect;
        SLock ProcLock;
        SLock SnapLock;
        u32 LastCmdReadSeq[MaxSatelliteSlots];
        MasterSlotRuntime Procs[MaxSatelliteSlots];
        MarketDiffSignature LastMarketSig;
        UiDiffSignature LastUiSig;
    };

    struct ClientState
    {
        EventQueue::Queue* UiQueue;
        void* ShmHandle;
        void* ShmMutex;
        void* MasterWakeEvent;
        void* SlotWakeEvent;
        void* StopEvent;
        void* MasterProcHandle;
        SatelliteSharedBlock* Shm;
        SThread WatcherThread;
        bool ThreadStarted;
        bool RedockTriggered;
        bool LastSentHoverActive;
        bool InitialSnapChecked;
        bool DeckSynced;
        bool CatalogSynced;
        bool CachedOkxSyncInFlight;
        u32 ShuttingDown;
        u32 UiWakePending;
        u32 MagneticSnapAtomic;
        u32 LastMarketGen;
        u32 LastUiGen;
        u32 LastDeckGen;
        u32 LastCatalogGen;
        u32 LastMasterViewportEpoch;
        u32 LastSentHoverIdx;
        f32 LastSentVis;
        f32 LastSentPan;
        SChar LastTitleInstId[32];
        WindowPlacementState LastPublishedPlacement;
        ClientSnapshot CachedSnap;
    };

    static_assert(__is_trivially_destructible(SnapRect32), "SnapRect32 must stay trivially destructible");
    static_assert(__is_trivially_destructible(TopBboQuote), "TopBboQuote must stay trivially destructible");
    static_assert(__is_trivially_destructible(MasterMarketPayload), "MasterMarketPayload must stay trivially destructible");
    static_assert(__is_trivially_destructible(MasterUiPayload), "MasterUiPayload must stay trivially destructible");
    static_assert(__is_trivially_destructible(MasterDeckPayload), "MasterDeckPayload must stay trivially destructible");
    static_assert(__is_trivially_destructible(MasterCatalogPayload), "MasterCatalogPayload must stay trivially destructible");
    static_assert(__is_trivially_destructible(SatelliteSlot), "SatelliteSlot must stay trivially destructible");
    static_assert(__is_trivially_destructible(SatelliteSharedBlock), "SatelliteSharedBlock must stay trivially destructible");
    static_assert(__is_trivially_destructible(MarketDiffSignature), "MarketDiffSignature must stay trivially destructible");
    static_assert(__is_trivially_destructible(UiDiffSignature), "UiDiffSignature must stay trivially destructible");
    static_assert(__is_trivially_destructible(MasterSlotRuntime), "MasterSlotRuntime must stay trivially destructible");
    static_assert(__is_trivially_destructible(MasterState), "MasterState must stay trivially destructible");
    static_assert(__is_trivially_destructible(ClientState), "ClientState must stay trivially destructible");
    static_assert(MaxSatelliteSlots <= 32u, "Satellite slot masks are 32-bit");

    inline i32 AbsI32(i32 v)
    {
        return v < 0 ? -v : v;
    }

    inline i32 ClampI32(i32 v, i32 lo, i32 hi)
    {
        return v < lo ? lo : (v > hi ? hi : v);
    }

    inline f32 ClampF32(f32 v, f32 lo, f32 hi)
    {
        if (!std::isfinite(v)) return lo;
        return v < lo ? lo : (v > hi ? hi : v);
    }

    inline bool IsDeckSlot(u32 slot)
    {
        return slot >= MaxSubIndicators && slot < MaxSatelliteSlots;
    }

    inline void SlotMinSize(u32 slot, i32* outW, i32* outH)
    {
        static constexpr i32 kDeckMin[MaxDeckModules][2] = {{260, 260}, {420, 220}, {280, 280}};
        const bool deck = IsDeckSlot(slot);
        *outW = deck ? kDeckMin[slot - MaxSubIndicators][0] : kSatMinWidth;
        *outH = deck ? kDeckMin[slot - MaxSubIndicators][1] : kSatMinHeight;
    }

    inline void SlotDefaultSize(u32 slot, i32* outW, i32* outH)
    {
        static constexpr i32 kDeckDef[MaxDeckModules][2] = {{320, 520}, {680, 340}, {350, 540}};
        const bool deck = IsDeckSlot(slot);
        *outW = deck ? kDeckDef[slot - MaxSubIndicators][0] : kSatDefaultWidth;
        *outH = deck ? kDeckDef[slot - MaxSubIndicators][1] : kSatDefaultHeight;
    }

    inline bool IsValidSatPlacement(const WindowPlacementState& p, i32 minW = kSatMinWidth, i32 minH = kSatMinHeight)
    {
        return p.HasSaved && p.Width >= minW && p.Height >= minH && p.X > -30000 && p.Y > -30000;
    }

    inline bool IsValidSlotPlacement(const WindowPlacementState& p, u32 slot)
    {
        i32 minW = 0, minH = 0;
        SlotMinSize(slot, &minW, &minH);
        return IsValidSatPlacement(p, minW, minH);
    }

    inline bool SamePlacement(const WindowPlacementState& a, const WindowPlacementState& b)
    {
        return a.HasSaved == b.HasSaved && a.Maximized == b.Maximized && a.X == b.X && a.Y == b.Y && a.Width == b.Width &&
               a.Height == b.Height;
    }

    inline bool IsRectEdgeGlued(const SnapRect32& a, const SnapRect32& b)
    {
        const bool vOverlap = (b.Bottom > a.Top - kMagneticGlueTolPx) && (b.Top < a.Bottom + kMagneticGlueTolPx);
        const bool hOverlap = (b.Right > a.Left - kMagneticGlueTolPx) && (b.Left < a.Right + kMagneticGlueTolPx);
        if (vOverlap && (AbsI32(b.Left - a.Right) <= kMagneticGlueTolPx || AbsI32(b.Right - a.Left) <= kMagneticGlueTolPx)) return true;
        if (hOverlap && (AbsI32(b.Top - a.Bottom) <= kMagneticGlueTolPx || AbsI32(b.Bottom - a.Top) <= kMagneticGlueTolPx)) return true;
        return false;
    }

    inline bool IsRectOverlapping(const SnapRect32& a, const SnapRect32& b)
    {
        return b.Left < a.Right && b.Right > a.Left && b.Top < a.Bottom && b.Bottom > a.Top;
    }

    inline void StoreHwndPair(u32* lo, u32* hi, void* h)
    {
        const u64 raw = (u64)(uintptr_t)h;
        SAtomicStore(lo, (u32)(raw & 0xFFFFFFFFull));
        SAtomicStore(hi, (u32)(raw >> 32));
    }

    inline void* LoadHwndPair(const u32* lo, const u32* hi)
    {
        return (void*)(uintptr_t)(((u64)SAtomicLoad(hi) << 32) | (u64)SAtomicLoad(lo));
    }

    inline void StoreSlotNativeHwnd(SatelliteSlot& s, void* h)
    {
        StoreHwndPair(&s.NativeHwndLo, &s.NativeHwndHi, h);
    }

    inline void* LoadSlotNativeHwnd(const SatelliteSlot& s)
    {
        return LoadHwndPair(&s.NativeHwndLo, &s.NativeHwndHi);
    }

    inline void FormatIpcNames(const SChar* pfx, SChar* outShm, SChar* outMtx, SChar* outMWake)
    {
        if (outShm) SStr_Format(outShm, 128, S("%s_Shm"), pfx);
        if (outMtx) SStr_Format(outMtx, 128, S("%s_Mtx"), pfx);
        if (outMWake) SStr_Format(outMWake, 128, S("%s_MWake"), pfx);
    }

    inline void FormatSlotWakeName(const SChar* pfx, u8 idx, SChar* outSWake)
    {
        SStr_Format(outSWake, 128, S("%s_SWake_%u"), pfx, (u32)idx);
    }

    // indicator_satellite_win32.cpp (master)
    MasterState* GetMasterState();
    bool PopOutSlot(EngineState* eng, u8 slot, bool placeAtCursorScreenPos);
    void CloseSlotsByMask(EngineState* eng, u32 slotMask, u32 waitMs);

    // indicator_satellite_client_win32.cpp (client)
    ClientState* GetClientState();
    u8 GetClientSlotIndex();
    bool ClientBeginFrame(void** outHwnd);
    void ClientSyncUiPayloadLocked();
    void ClientEndFrame(void* satHwnd, WindowPlacementState* ioLivePlacement);

    // indicator_satellite_snap_win32.cpp (DWM snap, glued follow, cluster z-order)
    void EnsureMasterSnapSubclassed();
    void UnsubclassMasterSnap();
    void SyncMasterVisibleRectAndFollow(void* masterHwnd, bool allowGluedFollow);
    void SyncMasterWindowCoupling(void* masterHwnd);
    void ApplyClusterZOrder(SatelliteSharedBlock* shm, i32 forcedInCluster);
    void EnsureSatelliteSnapSubclassed(void* satHwnd);
    void UnsubclassSatelliteSnap();
    void TryInitialSatelliteSnapAndPublish(void* satHwnd, WindowPlacementState* ioLivePlacement);

    // indicator_satellite_deck_win32.cpp (deck payload diff + command ring)
    bool PopulateDeckPayloadIfChanged(SatelliteSharedBlock* shm, void* shmMutex, const EngineState* eng, bool okxSyncInFlight,
                                      u32* ioLastCatalogCount);
} // namespace Trade::Satellite::Detail
