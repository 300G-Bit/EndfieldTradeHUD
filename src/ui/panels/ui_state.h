#pragma once
#include "loopui/loopui.h"
#include "core/trade_types.h"
#include "engine/paper_engine.h"
#include "services/indicator_satellite.h"
#include "ui/chart/chart_canvas.h"

namespace Trade::Panels
{
    inline constexpr const SChar* AppVersionTag = S("v0.2.0");

    struct SatelliteWindowState
    {
        Trade::WindowPlacementState Placement;
        Trade::Charts::ViewState ChartView;
        Trade::Satellite::ClientSnapshot Snapshot;
        f32 LastObservedMasterVisF;
        f32 LastObservedMasterPanF;
        bool ViewportInitialized;
        bool RedockRequested;
        bool AppliedThemeDark;
        bool ThemeInitialized;
    };
    static_assert(__is_trivially_destructible(SatelliteWindowState),
                  "SatelliteWindowState is allocated via SArena_Push and must remain trivially destructible");

    struct CmdPaletteEntry
    {
        u8 Kind;
        u8 Rank;
        u16 Index;
    };
    static_assert(__is_trivially_destructible(CmdPaletteEntry), "CmdPaletteEntry must remain trivially destructible");

    inline constexpr u32 MaxCmdPaletteEntries = Trade::MaxCatalogItems + 64;

    struct AppState
    {
        Trade::EngineState Engine;
        Trade::Charts::ViewState ChartView;

        // Watchlist, Blotter, Command Palette, ConfirmBand & Settings UI state
        i32 WatchFilter;   // 0=ALL, 1=FAV, 2=US STOCK, 3=SWAP, 4=SPOT
        i32 WatchSortMode; // 0=DEFAULT, 1=24H% DESC, 2=24H% ASC, 3=VOL$ DESC, 4=PRICE DESC
        i32 CatalogFilter; // 0=ALL, 1=US STOCK, 2=SWAP, 3=SPOT
        bool WatchAddOpen;
        bool CmdPaletteOpen;
        i32 CmdPaletteSelected;
        u64 CmdPaletteQueryRev;
        UI::ElementID CmdPaletteScopeId;
        bool ConfirmFocusPushed;
        UI::ElementID ConfirmFocusScopeId;
        bool SettingsOpen; // Full-page Argus-style settings view toggle
        i32 BlotterTab;    // Sim: 0=POSITIONS, 1=OPEN ORDERS, 2=SIM FILLS, 3=ANALYTICS | Live: 0=LIVE POSITIONS, 1=LIVE ASSETS
        i32 SettingsTab;   // 0=GENERAL, 1=SIMULATION, 2=OKX ACCOUNT, 3=CHART & TRADE

        // Custom simulation capital draft in Settings
        f64 SimCapitalDraft;

        // Optional Right-rail Order Ticket state
        Trade::OrderSide TicketSide;
        Trade::OrderType TicketType;
        Trade::TimeInForce TicketTif;
        Trade::TriggerPriceBasis TicketTriggerBasis;
        Trade::TriggerPriceBasis TicketTpSlBasis;
        bool TicketIsStopOrder;
        f64 TicketTriggerPrice;
        f64 TicketPrice;
        f64 TicketQty;
        f64 TicketLeverage;
        f64 TicketTp;
        f64 TicketSl;
        bool TicketReduceOnly;
        bool TicketPostOnly;
        bool TicketQtyInUsdt;
        bool TicketNeedsInitialPrice;
        f64 TicketUsdtDraft;
        u32 TicketBoundInst;

        // Chart-direct floating order card sync revision, spawn anchor, drag position & v2 sizing state
        u32 SyncedDraftRevision;
        u32 SyncedCardSpawnSeq;
        i32 ChartCardX;
        i32 ChartCardY;
        bool ChartCardHasPos;
        bool ChartCardDragging;
        i32 ChartCardGrabDX;
        i32 ChartCardGrabDY;
        Rect32 LastChartStageRect;
        bool ChartPostOnly;
        bool ChartDraftWasActive;
        bool ChartQtyInUsdt;
        f64 ChartUsdtDraft;

        // Blotter inline TP/SL, Margin Adjust and Limit/Stop-Amend editors
        u64 EditingTpSlPosId;
        f64 BlotterTpDraft;
        f64 BlotterSlDraft;
        Trade::TriggerPriceBasis BlotterTpSlBasisDraft;
        u64 EditingMarginPosId;
        bool BlotterMarginIsReduce;
        f64 BlotterMarginDeltaDraft;
        u64 EditingAmendOrderId;
        f64 BlotterAmendPxDraft;
        f64 BlotterAmendTriggerPxDraft;

        // Intraday 24h range normalized position [0..1], stream badge, momentum pill hysteresis & funding countdown clock state
        f32 ActiveRangeFrac;
        Trade::StreamMode ActiveStreamMode;
        u32 MomLatchInst;
        bool MomLatchInit;
        bool MomPillVisible;
        bool MomPillBull;
        u64 MomPillHoldUntilUs;
        u64 LastFundingNowMs;
        i64 ClockOffsetMs;
        bool ClockOffsetLatched;

        // Cached live-sorted watchlist display order (500ms throttle + tie-breaker deadband against live-tick row-swap flicker)
        u32 CachedWatchOrder[Trade::MaxInstruments];
        u32 CachedWatchOrderCount;
        i32 CachedWatchSortMode;
        i32 CachedWatchFilter;
        u64 CachedWatchOrderHash;
        u64 LastWatchSortUs;

        // Detachable 3-deck module header drag-to-float & standalone deck satellite runtime state
        bool DeckDragActive;
        bool DeckDragThresholdMet;
        u8 DeckDragModIdx;
        Point32 DeckDragStart;
        Point32 DeckDragCur;
        bool SatOkxSyncInFlight;
        bool SatMagneticSnap;
        Trade::WindowPlacementState SatellitePlacement;
        bool SatRedockRequested;
        bool SatThemeInitialized;
        bool SatAppliedThemeDark;
        bool SatToastSeqInitialized;
        u32 SatObservedSelectedInst;

        // Multi-toast cursor & Build()->End() frame-mutation snapshot for zero-lag reconciliation
        u32 LastFlushedToastSeq;
        u64 FrameStartLedgerRev;
        u32 FrameStartSelectedInst;
        u32 FrameStartSelectedBar;
        u32 FrameStartToastSeq;
        Trade::TradingMode FrameStartMode;

        // Symbol-switch scrambleRecombine timer, horizontal Top-Chart / Bottom-Deck splitter & CAD junction geometry
        u32 ScrambleInstIdx;
        u64 ScrambleStartUs;
        bool DeckSplitterDragging;
        i32 DeckDragStartY;
        f32 DeckDragStartRatio;
        i32 LastChartStageHeight;
        UI::ElementID BottomLeftColId;
        UI::ElementID BottomCenterColId;

        // Sub-indicator persistence change tracking for canvas-inline [x] close & splitter drag commits
        u32 LastSavedSubActiveMask;
        u32 LastSavedDetachedMask;
        f32 LastSavedSubWeights[Trade::MaxSubIndicators];
        bool SubSplitterWasDown;

        // Cached filtered catalog indices for 2048-instrument virtualized ListView drawer
        u16 FilteredCatalogIndices[Trade::MaxCatalogItems];
        u32 FilteredCatalogCount;
        u32 CachedCatalogStockCount;
        u64 CachedWatchSearchRev;
        i32 CachedCatalogFilter;
        u32 CachedCatalogCount;
        u64 CachedWatchMaskHash;
        bool CatalogCacheValid;

        // Cached Command Palette entries keyed on query & workspace catalog/watchlist state
        CmdPaletteEntry CachedCmdPaletteEntries[MaxCmdPaletteEntries];
        u32 CachedCmdPaletteCount;
        SChar CachedCmdPaletteQuery[128];
        SChar CachedCmdPaletteCleanQuery[128];
        bool CachedCmdPaletteActionOnly;
        u32 CachedCmdPaletteCatalogCount;
        u32 CachedCmdPaletteInstCount;
        Trade::TradingMode CachedCmdPaletteMode;
        u32 CachedCmdPaletteSelectedInst;
        u64 CachedCmdPaletteWatchHash;
        bool CmdPaletteCacheValid;

        // Stateful LoopUI controls (pooled via MakeState / ReleaseState)
        UI::NumberField::State* PriceField;
        UI::NumberField::State* TicketTriggerField;
        UI::NumberField::State* QtyField;
        UI::NumberField::State* TpField;
        UI::NumberField::State* SlField;

        UI::NumberField::State* ChartPriceField;
        UI::NumberField::State* ChartTriggerField;
        UI::NumberField::State* ChartQtyField;
        UI::NumberField::State* ChartTpField;
        UI::NumberField::State* ChartSlField;

        UI::NumberField::State* BlotterTpField;
        UI::NumberField::State* BlotterSlField;
        UI::NumberField::State* BlotterMarginField;
        UI::NumberField::State* BlotterAmendPxField;
        UI::NumberField::State* BlotterAmendTrigField;

        UI::NumberField::State* SimCapitalField;
        UI::TextInput::State* WatchSearchInput;
        UI::TextInput::State* ApiKeyInput;
        UI::TextInput::State* ApiSecretInput;
        UI::TextInput::State* ApiPassphraseInput;
        UI::TextInput::State* CmdPaletteInput;
        UI::ListView::State* CatalogListView;
        UI::ListView::State* CmdPaletteListView;

        UI::Toast::State* Toasts;
    };

    static_assert(__is_trivially_destructible(AppState), "AppState is allocated via SArena_Push and must remain trivially destructible");

    // Shared UI formatting, sizing, input, validation, and pill button utilities
    u64 NowSeconds();
    u8 PriceDecimalsForTick(f64 tick);
    u8 QtyDecimalsForLot(f64 lot);
    f64 EffectiveNumberFieldStep(f64 rawStep, u8 decimals);
    f64 EffectiveMaxLeverage(const Trade::InstrumentSpec& spec);
    f64 EffectiveMinOrderQty(const Trade::InstrumentSpec& spec);
    u32 BuildLeveragePresets(const Trade::InstrumentSpec& spec, f64 outLevs[5]);
    bool ContainsSubstringIgnoreCase(const SChar* haystack, const SChar* needle);
    bool TextHasNonAscii(const SChar* text);
    u32 TrimSearchQuery(const SChar* raw, SChar* outBuf, u32 cap);
    i32 RankCatalogSymbolMatch(const SChar* instId, const SChar* baseCcy, Trade::InstCategory category, const SChar* query, u32 queryLen,
                               bool queryHasCjk);
    void EnsureFilteredCatalogCache(AppState* state, const SChar* rawQuery);

    void OpenCommandPalette(AppState* state);
    void CloseCommandPalette(AppState* state);
    void DismissConfirmBand(AppState* state);

    void ResetNumberFieldState(UI::NumberField::State*& fieldState);
    void ResetTicketFields(AppState* state);
    void ResetChartOrderFields(AppState* state);
    void ClearApiCredentialInputs(AppState* state);

    bool IsTpPriceInvalid(Trade::InstType instType, Trade::OrderSide side, f64 refPrice, f64 tpPrice);
    bool IsSlPriceInvalid(Trade::InstType instType, Trade::OrderSide side, f64 refPrice, f64 slPrice);
    void AdjustTpSlForSideChange(const Trade::InstrumentSpec& spec, Trade::OrderSide oldSide, Trade::OrderSide newSide, f64 refPrice,
                                 f64* ioTpPrice, f64* ioSlPrice);

    void HandleGlobalChartShortcuts(AppState* state);
    void SelectBarInterval(AppState* state, u32 barIdx);
    void SelectInstrumentByIndex(AppState* state, u32 instIdx);
    void SyncTicketToInstrument(AppState* state, u32 instIdx);
    void RefreshTicketInitialPrice(AppState* state);
    f64 ComputePercentOrderQty(const AppState* state, const Trade::InstrumentSpec& spec, Trade::OrderSide side, Trade::OrderType ordType,
                               f64 refPrice, f64 leverage, f64 fraction, bool reduceOnly = false);
    void ApplyQuickPercentSize(AppState* state, f64 fraction);

    bool BuildToolbarPill(const SChar* id, const SChar* label, bool active, bool overlayAccent = false, u16 heightPx = 22, u16 padX = 7,
                          u8 fontSize = 11);
    bool BuildBezelPill(const SChar* id, const SChar* label, bool active, bool overlayAccent = false, u16 heightPx = 18, u16 padX = 5,
                        u8 fontSize = 10);

    const SChar* SubIndicatorBtnId(u32 idx) noexcept;
    const SChar* SettingsSubIndicatorBtnId(u32 idx) noexcept;
    void SyncChartSubIndicatorsFromPrefs(AppState* state);
    void ToggleSubIndicatorPill(AppState* state, u8 indIdx);
    void DockAllSubIndicators(AppState* state);
    void DockAllDetachedWindows(AppState* state);
    void PopOutDeckModule(AppState* state, Trade::DeckModuleId mod, bool placeAtCursor);
    void DockDeckModule(AppState* state, Trade::DeckModuleId mod);
    void ApplyPickedOrderBookPrice(AppState* state, f64 pickedBookPx);
    void UpdateDeckHeaderDrag(AppState* state);
    void BuildDetachableDeckBezel(AppState* state, Trade::DeckModuleId mod, const SChar* id, const SChar* codeTitle,
                                  const SChar* counterTag, const SChar* popoutBtnId);
    void BuildDeckDragPreviewOverlay(AppState* state);
    void ExecutePendingMasterDeckCommands(AppState* state);
    void InitAppWidgetStates(AppState* state);
    void ReleaseAppWidgetStates(AppState* state);
    void SyncSatelliteBeginFrame(SatelliteWindowState* sat);
    void SyncSatelliteDeckBeginFrame(AppState* state);
    void SyncMasterSatellitesBeginFrame(AppState* state);
    void SyncMasterSatellitesEndFrame(AppState* state);

    // Shared order price/preview & wheel-row helpers (order_preview_telemetry.cpp)
    f64 ResolveOrderRefPrice(Trade::OrderType ordType, bool isStopOrder, f64 limitPrice, f64 triggerPrice, f64 lastPrice);
    void BuildOrderExecutionPreviewBox(AppState* state, const Trade::OrderSubmitParams& params, bool compactCard);
    UI::Element& BeginWheelRow(const SChar* id, u16 gap = 4);
    void EndWheelRow(UI::Element& el);
    i32 ConsumeUnfocusedWheelSteps(UI::Element& rowEl, bool active, const UI::NumberField::State* fieldState);
    void StepDraftPriceByWheel(AppState* state, const Trade::InstrumentSpec& spec, f64 pxStep, bool allowTpSl, i32 wheelSteps);
    void StepDraftTriggerByWheel(AppState* state, const Trade::InstrumentSpec& spec, f64 pxStep, i32 wheelSteps);
    void StepDraftTpSlByWheel(AppState* state, const Trade::InstrumentSpec& spec, bool isTp, f64 curRefPx, f64 tpSlStep, f64 tickGuard,
                              i32 wheelSteps);
    void BuildChartTpSlRow(AppState* state, const Trade::InstrumentSpec& spec, bool isTp, const SChar* rowId, const SChar* fieldId,
                           const SChar* label, Color labelCol, UI::NumberField::State* fieldState, f64* ioValue, f64 curRefPx, f64 tpSlStep,
                           f64 tickGuard, u8 pxDec, bool invalid, bool isLive);

    // Top-level HUD panel, satellite window & overlay builders
    void BuildTopAppBar(AppState* state);
    void BuildSatelliteIndicatorWindow(SatelliteWindowState* sat);
    void BuildSatelliteDeckWindow(AppState* state);
    void BuildTelemetryStrip(AppState* state);
    void BuildOrderBookTelemetryCard(AppState* state, u32 instIdx, const Trade::InstrumentSpec& spec);
    void BuildLeftWatchlistRail(AppState* state, bool fillWidth = false, bool omitRightBorder = false, bool standaloneWindow = false);
    void BuildCenterStage(AppState* state);
    void BuildFloatingChartOrderCard(AppState* state);
    void BuildBlotterPanel(AppState* state, bool omitRightBorder = false, bool standaloneWindow = false);
    void BuildBlotterOrdersTab(AppState* state);
    void BuildBlotterLiveBody(AppState* state);
    void BuildBlotterFillsTab(AppState* state);
    void BuildBlotterAnalyticsTab(AppState* state);
    void BuildRightRail(AppState* state);

    void FlushEngineToast(AppState* state);
    void BuildConfirmBandOverlay(AppState* state);
    void BuildCommandPaletteOverlay(AppState* state);
    void BuildSettingsPage(AppState* state);
    void BuildToastHost(AppState* state);
} // namespace Trade::Panels
