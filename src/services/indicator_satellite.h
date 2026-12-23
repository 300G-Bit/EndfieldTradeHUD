#pragma once
#include "loopui/loopui.h"
#include "core/trade_types.h"
#include "engine/paper_engine.h"

namespace Trade::Satellite
{
    struct ClientSnapshot
    {
        bool Ready;
        bool DarkTheme;
        bool LightPaperWell;
        bool MagneticSnap;
        UiLang Language;
        u8 IndicatorIdx;
        u32 SelectedBarIndex;
        u32 CandleResetRev;
        u32 CandleCount;
        f32 VisibleBarsF;
        f32 PanBarsF;
        u32 HoverInspectIdx;
        bool HoverActive;
        InstrumentSpec Spec;
        CandleBar Candles[MaxCandles];
    };

    static_assert(__is_trivially_destructible(ClientSnapshot), "ClientSnapshot must stay trivially destructible");

    // Called in App::Configure before Log::Initialize; sets distinct config.LogName if --satellite-ind is present.
    bool ConfigureIfSatellite(Host::Config& config);
    bool IsSatelliteProcess();
    u8 GetSatelliteIndicatorIndex();

    // Master-side lifecycle (no-op when UI::IsAutomated() is true for offscreen harness determinism, EXCEPT state flags still update
    // cleanly; real Win32 .exe launches real OS child windows!)
    void InitializeMaster(SArena* permanentArena, EngineState* eng);
    void RestoreSavedDetachedWindows(EngineState* eng);
    bool PopOutIndicator(EngineState* eng, u8 indIdx, bool placeAtCursorScreenPos);
    void DockIndicator(EngineState* eng, u8 indIdx);
    void DockAllIndicators(EngineState* eng);
    bool IsIndicatorWindowOpen(const EngineState* eng, u8 indIdx);

    // Master-side per-frame sync: pushes candle/viewport/hover/theme diffs to open satellites & reads back satellite
    // zoom/pan/hover/redock/close/placement updates. Returns true if Master viewport was updated by a satellite.
    bool SyncMasterFrame(EngineState* eng, bool darkTheme, f32* ioVisibleBarsF, f32* ioTargetVisibleBarsF, f32* ioPanBarsF,
                         f32* ioTargetPanBarsF, u32 masterHoverIdx, bool masterHoverActive, u32* outRemoteHoverIdx,
                         bool* outRemoteHoverActive);
    void ShutdownMaster(EngineState* eng);

    // Satellite-side lifecycle
    void InitializeClient(SArena* permanentArena, WindowPlacementState* outInitialPlacement);
    bool ReadClientSnapshot(ClientSnapshot* outSnap, WindowPlacementState* ioLivePlacement);
    void PushClientViewport(f32 targetVisibleBarsF, f32 targetPanBarsF);
    void PushClientHover(u32 inspectIdx, bool active);
    void SetClientMagneticSnap(bool enabled);
    void RequestClientRedock();
    void ShutdownClient(const WindowPlacementState& finalPlacement, bool closedByRedock);
} // namespace Trade::Satellite
