#pragma once
#include "loopui/loopui.h"
#include "core/trade_types.h"
#include "engine/paper_engine.h"
#include "ui/chart/chart_canvas.h"

namespace Trade::Panels
{
    struct AppState
    {
        Trade::EngineState Engine;
        Trade::Charts::ViewState ChartView;

        // Watchlist & Blotter UI state
        i32 WatchFilter; // 0=ALL, 1=FAV, 2=SWAP, 3=SPOT
        bool WatchAddOpen;
        i32 BlotterTab; // 0=POSITIONS, 1=OPEN ORDERS, 2=SIM FILLS, 3=OKX REAL ASSETS

        // Right-rail Order Ticket state
        Trade::OrderSide TicketSide;
        Trade::OrderType TicketType;
        f64 TicketPrice;
        f64 TicketQty;
        f64 TicketLeverage;
        f64 TicketTp;
        f64 TicketSl;
        bool TicketReduceOnly;
        bool UseConfirmBand;
        u32 TicketBoundInst;

        // Chart-direct floating order card sync revision
        u32 SyncedDraftRevision;

        // Intraday 24h range normalized position [0..1] for telemetry gauge callback
        f32 ActiveRangeFrac;

        // Stateful LoopUI controls (pooled via MakeState / ReleaseState)
        UI::NumberField::State* PriceField;
        UI::NumberField::State* QtyField;
        UI::NumberField::State* TpField;
        UI::NumberField::State* SlField;

        UI::NumberField::State* ChartPriceField;
        UI::NumberField::State* ChartQtyField;
        UI::NumberField::State* ChartTpField;
        UI::NumberField::State* ChartSlField;

        UI::TextInput::State* WatchSearchInput;
        UI::TextInput::State* AiPromptInput;
        UI::TextInput::State* AiBaseUrlInput;
        UI::TextInput::State* AiModelInput;
        UI::TextInput::State* AiApiKeyInput;

        UI::Modal::State* AiConfigModal;
        UI::Toast::State* Toasts;
    };

    static_assert(__is_trivially_destructible(AppState), "AppState is allocated via SArena_Push and must remain trivially destructible");

    // Shared UI formatting, sizing, input, and pill button utilities
    u64 NowSeconds();
    u8 PriceDecimalsForTick(f64 tick);
    u8 QtyDecimalsForLot(f64 lot);
    bool ContainsSubstringIgnoreCase(const SChar* haystack, const SChar* needle);

    void HandleGlobalChartShortcuts(AppState* state);
    void SyncTicketToInstrument(AppState* state, u32 instIdx);
    f64 ComputePercentOrderQty(const AppState* state, const Trade::InstrumentSpec& spec, Trade::OrderSide side, f64 refPrice, f64 leverage,
                               f64 fraction);
    void ApplyQuickPercentSize(AppState* state, f64 fraction);
    void LoadAiSignalIntoTicket(AppState* state, const Trade::AiSignalCard& sig);

    bool BuildToolbarPill(const SChar* id, const SChar* label, bool active, bool overlayAccent = false, u16 heightPx = 22, u16 padX = 7,
                          u8 fontSize = 11);

    // Top-level HUD panel & overlay builders
    void BuildTopAppBar(AppState* state);
    void BuildTelemetryStrip(AppState* state);
    void BuildLeftWatchlistRail(AppState* state);
    void BuildCenterStage(AppState* state);
    void BuildFloatingChartOrderCard(AppState* state);
    void BuildBlotterPanel(AppState* state);
    void BuildOrderTicketSection(AppState* state);
    void BuildAiCopilotSection(AppState* state);
    void BuildRightRail(AppState* state);

    void FlushEngineToast(AppState* state);
    void BuildConfirmBandOverlay(AppState* state);
    void BuildAiConfigModal(AppState* state);
    void BuildToastHost(AppState* state);
} // namespace Trade::Panels
