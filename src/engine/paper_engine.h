#pragma once
#include "core/trade_types.h"

namespace Trade
{
    struct EngineState
    {
        InstrumentSpec Instruments[MaxInstruments];
        u32 InstrumentCount;
        u32 SelectedInstrument;
        u32 SelectedBarIndex; // 0=1m, 1=5m, 2=15m, 3=1H, 4=4H, 5=1D

        CandleBar Candles[MaxInstruments][MaxCandles];
        u32 CandleCounts[MaxInstruments];
        TechnicalSnapshot Technicals[MaxInstruments];
        OrderBookSnapshot Books[MaxInstruments];

        CatalogInstrument Catalog[MaxCatalogItems];
        u32 CatalogCount;
        StreamMode MarketStreamMode;
        u32 WsTickCount;
        u64 LastMarketUpdateMs;
        bool CandleHistoryLoading[MaxInstruments];
        bool CandleHistoryExhausted[MaxInstruments];

        PaperLedger Ledgers[(u8)LedgerKind::Count];
        LedgerKind ActiveLedger;
        UiLang Language;

        OkxRealSnapshot RealOkx;
        PendingConfirmOrder Confirm;
        AiConfig AiCfg;
        AiCopilotState AiState;

        SChar PersistFilePath[FileSystem::MaxPathLength];
        SChar LastToastTitle[80];
        SChar LastToastMsg[180];
        u8 PendingToastKind; // 0=none, 1=info, 2=success, 3=warn, 4=danger
    };

    void InitializeEngine(EngineState* eng, const SChar* appDataDir);

    PaperLedger& ActiveLedger(EngineState* eng);
    const PaperLedger& ActiveLedger(const EngineState* eng);
    const InstrumentSpec& ActiveInstrument(const EngineState* eng);
    i32 FindInstrumentIndex(const EngineState* eng, const SChar* instId);
    i32 FindCatalogIndex(const EngineState* eng, const SChar* instId);
    i32 EnsureInstrument(EngineState* eng, const SChar* instId, InstType type, f64 priceHint);

    // Watchlist management (persisted in endfield_paper_state.json)
    void ToggleFavoriteInstrument(EngineState* eng, u32 instIdx);
    i32 AddCatalogInstrumentToWatchlist(EngineState* eng, u32 catalogIdx, bool markFavorite = true, bool selectNow = true);
    i32 AddSymbolByIdToWatchlist(EngineState* eng, const SChar* instId, bool markFavorite = true, bool selectNow = true);
    bool RemoveInstrumentFromWatchlist(EngineState* eng, u32 instIdx);

    void RecomputeTechnicals(EngineState* eng, u32 instIdx);
    void SynthesizeOrderBookFromPrice(EngineState* eng, u32 instIdx);

    // Market tick & matching loop
    void StepMarketAndMatching(EngineState* eng, u64 nowSec);

    // Precision tick/lot snapping helpers
    f64 SnapPriceToTick(f64 price, f64 tickSize);
    f64 SnapQtyToLot(f64 qty, f64 lotSize);

    // Simulated order operations (100% local shadow ledger — NEVER calls live OKX order placement)
    bool StageOrSubmitOrder(EngineState* eng, u32 instIdx, OrderSide side, OrderType ordType, f64 limitPrice, f64 quantity, f64 leverage,
                            f64 tpPrice, f64 slPrice, bool reduceOnly, OrderSource source, bool requireConfirm, u64 nowSec);

    bool ExecuteOrderNow(EngineState* eng, u32 instIdx, OrderSide side, OrderType ordType, f64 limitPrice, f64 quantity, f64 leverage,
                         f64 tpPrice, f64 slPrice, bool reduceOnly, OrderSource source, u64 nowSec);

    bool AmendSimOrder(EngineState* eng, u64 orderId, f64 newLimitPrice, f64 newTpPrice, f64 newSlPrice, u64 nowSec);
    bool UpdatePositionTpSl(EngineState* eng, u64 posId, f64 newTpPrice, f64 newSlPrice);
    bool CancelSimOrder(EngineState* eng, u64 orderId);
    bool CloseSimPositionMarket(EngineState* eng, u64 posId, u64 nowSec);

    // Ledger management
    void CloneRealAccountToMirror(EngineState* eng, u64 nowSec);
    void ResetSandboxLedger(EngineState* eng, f64 initialUsdt, u64 nowSec);

    // Persistence & localization
    void SaveEngineState(const EngineState* eng);
    bool LoadEngineState(EngineState* eng);
    const SChar* LedgerDisplayName(LedgerKind kind, UiLang lang);
    void SetLanguage(EngineState* eng, UiLang lang);
    void ToggleLanguage(EngineState* eng);

    const SChar* BarIntervalName(u32 barIndex);
} // namespace Trade
