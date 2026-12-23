#pragma once
#include "services/indicator_satellite.h"
#include <cmath>
#include <cstdint>

namespace Trade::Satellite::Detail
{
    inline constexpr u32 kShmMagic = 0x45465341u; // 'EFSA'
    inline constexpr u32 kShmVersion = 2u;
    inline constexpr i32 kSatMinWidth = 360;
    inline constexpr i32 kSatMinHeight = 160;
    inline constexpr i32 kSatDefaultWidth = 720;
    inline constexpr i32 kSatDefaultHeight = 250;
    inline constexpr i32 kMagneticSnapDistPx = 14;
    inline constexpr i32 kMagneticGlueTolPx = 2;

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
        u8 Reserved[2];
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
    };

    struct SatelliteSharedBlock
    {
        u32 Magic;
        u32 Version;
        u32 MasterPid;
        u32 MasterShuttingDown;
        u32 MasterMarketGen;
        u32 MasterUiGen;
        u32 ClientDirtyGen;
        SnapRect32 MasterVisRect;
        u32 MasterHasVisRect;
        MasterMarketPayload Market;
        MasterUiPayload Ui;
        SatelliteSlot Slots[MaxSubIndicators];
    };

    struct MarketDiffSignature
    {
        bool Valid;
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
        void* SlotWakeEvents[MaxSubIndicators];
        SThread WatcherThread;
        bool ThreadStarted;
        bool CachedRemoteHoverActive;
        bool HasPrevMasterVis;
        u32 ShuttingDown;
        u32 UiWakePending;
        u32 MagneticSnapAtomic;
        u32 LastSeenClientDirtyGen;
        u32 ViewportEpoch;
        u32 CachedRemoteHoverIdx;
        SnapRect32 PrevMasterVis;
        SLock ProcLock;
        SLock SnapLock;
        MasterSlotRuntime Procs[MaxSubIndicators];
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
        u32 ShuttingDown;
        u32 UiWakePending;
        u32 MagneticSnapAtomic;
        u32 LastMarketGen;
        u32 LastUiGen;
        u32 LastMasterViewportEpoch;
        u32 LastSentHoverIdx;
        f32 LastSentVis;
        f32 LastSentPan;
        SChar LastTitleInstId[32];
        WindowPlacementState LastPublishedPlacement;
        ClientSnapshot CachedSnap;
    };

    static_assert(__is_trivially_destructible(SnapRect32), "SnapRect32 must stay trivially destructible");
    static_assert(__is_trivially_destructible(MasterMarketPayload), "MasterMarketPayload must stay trivially destructible");
    static_assert(__is_trivially_destructible(MasterUiPayload), "MasterUiPayload must stay trivially destructible");
    static_assert(__is_trivially_destructible(SatelliteSlot), "SatelliteSlot must stay trivially destructible");
    static_assert(__is_trivially_destructible(SatelliteSharedBlock), "SatelliteSharedBlock must stay trivially destructible");
    static_assert(__is_trivially_destructible(MarketDiffSignature), "MarketDiffSignature must stay trivially destructible");
    static_assert(__is_trivially_destructible(UiDiffSignature), "UiDiffSignature must stay trivially destructible");
    static_assert(__is_trivially_destructible(MasterSlotRuntime), "MasterSlotRuntime must stay trivially destructible");
    static_assert(__is_trivially_destructible(MasterState), "MasterState must stay trivially destructible");
    static_assert(__is_trivially_destructible(ClientState), "ClientState must stay trivially destructible");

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

    inline bool IsValidSatPlacement(const WindowPlacementState& p)
    {
        return p.HasSaved && p.Width >= kSatMinWidth && p.Height >= kSatMinHeight && p.X > -30000 && p.Y > -30000;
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

    inline void StoreSlotNativeHwnd(SatelliteSlot& s, void* h)
    {
        const u64 raw = (u64)(uintptr_t)h;
        SAtomicStore(&s.NativeHwndLo, (u32)(raw & 0xFFFFFFFFull));
        SAtomicStore(&s.NativeHwndHi, (u32)(raw >> 32));
    }

    inline void* LoadSlotNativeHwnd(const SatelliteSlot& s)
    {
        return (void*)(uintptr_t)(((u64)SAtomicLoad(&s.NativeHwndHi) << 32) | (u64)SAtomicLoad(&s.NativeHwndLo));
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

    MasterState* GetMasterState();
    ClientState* GetClientState();
    u8 GetClientSlotIndex();

    void EnsureMasterSnapSubclassed();
    void UnsubclassMasterSnap();
    void SyncMasterVisibleRectAndFollow(void* masterHwnd, bool allowGluedFollow);

    void EnsureSatelliteSnapSubclassed(void* satHwnd);
    void UnsubclassSatelliteSnap();
    void TryInitialSatelliteSnapAndPublish(void* satHwnd, WindowPlacementState* ioLivePlacement);
} // namespace Trade::Satellite::Detail
