#pragma once
#include "loopui/loopui.h"
#include "core/trade_types.h"
#include "engine/paper_engine.h"

namespace Trade::Satellite
{
    enum class SatelliteKind : u8
    {
        None = 0,
        Indicator = 1,
        DeckModule = 2
    };

    enum class SatelliteCmdKind : u8
    {
        None = 0,
        SelectInstrument = 1,     // U32Arg = instIdx
        ToggleFavorite = 2,       // U32Arg = instIdx
        RemoveWatchlist = 3,      // U32Arg = instIdx
        AddCatalogWatchlist = 4,  // U32Arg = catalogIdx
        AddSymbolWatchlist = 5,   // TextArg = symbol
        PickOrderPrice = 6,       // F64Arg1 = price
        UpdatePositionTpSl = 7,   // U64Arg = posId, U32Arg = TriggerPriceBasis, F64Arg1 = tpPrice, F64Arg2 = slPrice
        ClosePositionPartial = 8, // U64Arg = posId, F64Arg1 = fraction
        ClosePositionMarket = 9,  // U64Arg = posId
        AmendOrder = 10,          // U64Arg = orderId, F64Arg1 = newLimitPx, F64Arg2 = newTriggerPx
        CancelOrder = 11,         // U64Arg = orderId
        CancelAllOrders = 12,
        RequestOkxLiveSync = 13,
        AdjustPositionMargin = 14 // U64Arg = posId, F64Arg1 = signedDeltaUsdt
    };

    struct SatelliteDeckCmd
    {
        SatelliteCmdKind Kind;
        u32 U32Arg;
        u64 U64Arg;
        f64 F64Arg1;
        f64 F64Arg2;
        SChar TextArg[32];
    };
    static_assert(__is_trivially_destructible(SatelliteDeckCmd), "SatelliteDeckCmd must stay trivially destructible");

    struct ClientSnapshot
    {
        bool Ready;
        bool DarkTheme;
        bool LightPaperWell;
        bool MagneticSnap;
        bool UseBundledFonts;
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

    // Called in App::Configure before Log::Initialize; sets distinct config.LogName for --satellite-ind / --satellite-deck children.
    bool ConfigureIfSatellite(Host::Config& config);
    // True for ANY satellite child process (indicator OR deck module). Check IsDeckSatelliteProcess() first to route deck windows.
    bool IsSatelliteProcess();
    SatelliteKind GetSatelliteKind();
    bool IsDeckSatelliteProcess();
    u8 GetSatelliteIndicatorIndex();
    DeckModuleId GetSatelliteDeckModule();
    // Indicator: 360x160; Watchlist: 260x260; Blotter: 420x220; OrderBook: 280x280.
    void GetSatelliteMinSize(i32* outMinW, i32* outMinH);

    // Master-side lifecycle (UI::IsAutomated() updates prefs deterministically without spawning OS child processes).
    void InitializeMaster(SArena* permanentArena, EngineState* eng);
    void RestoreSavedDetachedWindows(EngineState* eng);
    bool PopOutIndicator(EngineState* eng, u8 indIdx, bool placeAtCursorScreenPos);
    void DockIndicator(EngineState* eng, u8 indIdx);
    void DockAllIndicators(EngineState* eng);
    bool IsIndicatorWindowOpen(const EngineState* eng, u8 indIdx);
    bool PopOutDeckModule(EngineState* eng, DeckModuleId mod, bool placeAtCursorScreenPos);
    void DockDeckModule(EngineState* eng, DeckModuleId mod);
    void DockAllWindows(EngineState* eng); // Redocks all sub-indicators 0..9 AND all deck modules 0..2
    bool IsDeckWindowOpen(const EngineState* eng, DeckModuleId mod);
    // Master chart stage rect in LoopUI logical client coordinates (inner K-line plot magnetic snap target).
    void UpdateMasterChartStageClientRect(i32 left, i32 top, i32 right, i32 bottom);
    u32 DrainPendingDeckCommands(SatelliteDeckCmd* outCmds, u32 maxCmds);

    // Master-side per-frame sync: pushes candle/viewport/hover/theme/deck diffs to open satellites & reads back satellite
    // zoom/pan/hover/redock/close/placement updates. Returns true if Master viewport was updated by a satellite.
    bool SyncMasterFrame(EngineState* eng, bool darkTheme, f32* ioVisibleBarsF, f32* ioTargetVisibleBarsF, f32* ioPanBarsF,
                         f32* ioTargetPanBarsF, u32 masterHoverIdx, bool masterHoverActive, u32* outRemoteHoverIdx,
                         bool* outRemoteHoverActive, bool okxSyncInFlight = false);
    void ShutdownMaster(EngineState* eng);

    // Satellite-side lifecycle
    void InitializeClient(SArena* permanentArena, WindowPlacementState* outInitialPlacement);
    bool ReadClientSnapshot(ClientSnapshot* outSnap, WindowPlacementState* ioLivePlacement);
    bool ReadDeckClientEngine(EngineState* ioClientEng, bool* outDarkTheme, bool* outLightPaperWell, bool* outMagneticSnap,
                              bool* outOkxSyncInFlight, WindowPlacementState* ioLivePlacement);
    void PushClientViewport(f32 targetVisibleBarsF, f32 targetPanBarsF);
    void PushClientHover(u32 inspectIdx, bool active);
    void PushClientDeckCommand(const SatelliteDeckCmd& cmd);
    void SetClientMagneticSnap(bool enabled);
    void RequestClientRedock();
    void ShutdownClient(const WindowPlacementState& finalPlacement, bool closedByRedock);
} // namespace Trade::Satellite
