#pragma once
#include "loopui/loopui.h"
#include "core/trade_types.h"
#include "engine/paper_engine.h"
#include "ui/chart/chart_canvas.h"

namespace Trade::Panels
{
    inline constexpr const SChar* AppVersionTag = S("v0.1.0");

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

        // Chart-direct floating order card sync revision & v2 sizing state
        u32 SyncedDraftRevision;
        bool ChartPostOnly;
        bool ChartDraftWasActive;
        bool ChartQtyInUsdt;
        f64 ChartUsdtDraft;

        // Blotter inline TP/SL and Limit-Amend editors
        u64 EditingTpSlPosId;
        f64 BlotterTpDraft;
        f64 BlotterSlDraft;
        u64 EditingAmendOrderId;
        f64 BlotterAmendPxDraft;

        // Intraday 24h range normalized position [0..1], stream badge & funding countdown clock state
        f32 ActiveRangeFrac;
        Trade::StreamMode ActiveStreamMode;
        u64 LastFundingNowMs;
        i64 ClockOffsetMs;
        bool ClockOffsetLatched;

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
        UI::NumberField::State* QtyField;
        UI::NumberField::State* TpField;
        UI::NumberField::State* SlField;

        UI::NumberField::State* ChartPriceField;
        UI::NumberField::State* ChartQtyField;
        UI::NumberField::State* ChartTpField;
        UI::NumberField::State* ChartSlField;

        UI::NumberField::State* BlotterTpField;
        UI::NumberField::State* BlotterSlField;
        UI::NumberField::State* BlotterAmendPxField;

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
    void SelectInstrumentByIndex(AppState* state, u32 instIdx);
    void SyncTicketToInstrument(AppState* state, u32 instIdx);
    void RefreshTicketInitialPrice(AppState* state);
    f64 ComputePercentOrderQty(const AppState* state, const Trade::InstrumentSpec& spec, Trade::OrderSide side, Trade::OrderType ordType,
                               f64 refPrice, f64 leverage, f64 fraction, bool reduceOnly = false);
    void ApplyQuickPercentSize(AppState* state, f64 fraction);

    bool BuildToolbarPill(const SChar* id, const SChar* label, bool active, bool overlayAccent = false, u16 heightPx = 22, u16 padX = 7,
                          u8 fontSize = 11);

    // Top-level HUD panel & overlay builders
    void BuildTopAppBar(AppState* state);
    void BuildTelemetryStrip(AppState* state);
    void BuildLeftWatchlistRail(AppState* state);
    void BuildCenterStage(AppState* state);
    void BuildFloatingChartOrderCard(AppState* state);
    void BuildBlotterPanel(AppState* state);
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
