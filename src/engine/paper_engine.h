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
        BookDepletionOverlay BookDepletion[MaxInstruments];
        IntraBatchEnvelope BatchEnvelope[MaxInstruments];
        MarketTradeItem RecentTrades[MaxInstruments][MaxRecentTrades];
        u32 RecentTradeCounts[MaxInstruments];

        CatalogInstrument Catalog[MaxCatalogItems];
        u32 CatalogCount;
        StreamMode MarketStreamMode;
        u32 WsTickCount;
        u64 LastMarketUpdateMs;
        bool CandleHistoryLoading[MaxInstruments];
        bool CandleHistoryExhausted[MaxInstruments];
        bool HasLiveCandles[MaxInstruments];
        bool HasLiveBook[MaxInstruments];
        u32 CandleResetRevision[MaxInstruments];
        u64 LiveServerEpochMs;

        PaperLedger SimLedger;
        TradingMode Mode;
        UiLang Language;
        UiPreferences Prefs;

        OkxRealSnapshot RealOkx;
        PendingConfirmOrder Confirm;

        SChar AppDataDir[FileSystem::MaxPathLength];
        SChar PersistFilePath[FileSystem::MaxPathLength];
        SChar LastToastTitle[80];
        SChar LastToastMsg[180];
        u8 PendingToastKind; // 0=none, 1=info, 2=success, 3=warn, 4=danger
        EngineToastItem ToastRing[MaxToastSlots];
        u32 ToastWriteSeq;
        bool AutomationMode;
        u64 LastPersistSaveUs;
        bool PersistDirty;
    };

    struct OrderSubmitParams
    {
        u32 InstIdx;
        OrderSide Side;
        OrderType OrdType;
        TimeInForce Tif;
        f64 LimitPrice;
        f64 Quantity;
        f64 Leverage;
        f64 TpPrice;
        f64 SlPrice;
        TriggerPriceBasis TpSlBasis;
        f64 TriggerPrice;
        TriggerPriceBasis TriggerBasis;
        bool ReduceOnly;
        bool PostOnly;
        OrderSource Source;
        bool RequireConfirm;
        u64 NowSec;
    };
    static_assert(__is_trivially_destructible(OrderSubmitParams), "OrderSubmitParams must stay trivially destructible");

    struct OrderExecutionPreview
    {
        bool Valid;
        bool TierLeverageExceeded;
        bool FokInsufficientLiquidity;
        bool PostOnlyWouldCross;
        bool InsufficientCashOrHoldings;
        f64 EstAvgFillPx;
        f64 ContraTopPx;
        f64 SlippageBps;
        f64 ImmediateTakerQty;
        f64 RestingMakerQty;
        f64 EstNotionalUsdt;
        f64 EstMarginUsdt;
        f64 EstFeeUsdt;
        f64 EstLiqPrice;
        f64 TierMmr;
        f64 TierMaxLeverage;
    };
    static_assert(__is_trivially_destructible(OrderExecutionPreview), "OrderExecutionPreview must stay trivially destructible");

    void InitializeEngine(EngineState* eng, const SChar* appDataDir = nullptr, bool automationMode = false);
    inline void InitializeEngine(EngineState* eng, bool automationMode)
    {
        InitializeEngine(eng, nullptr, automationMode);
    }

    PaperLedger& ActiveLedger(EngineState* eng);
    const PaperLedger& ActiveLedger(const EngineState* eng);
    const InstrumentSpec& ActiveInstrument(const EngineState* eng);
    i32 FindInstrumentIndex(const EngineState* eng, const SChar* instId);
    i32 FindCatalogIndex(const EngineState* eng, const SChar* instId);
    i32 EnsureInstrument(EngineState* eng, const SChar* instId, InstType type, f64 priceHint);

    // Watchlist management (persisted in obsidian_paper_state.json)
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
    bool StageOrSubmitOrderEx(EngineState* eng, const OrderSubmitParams& p);
    bool ExecuteOrderNowEx(EngineState* eng, const OrderSubmitParams& p);

    bool StageOrSubmitOrder(EngineState* eng, u32 instIdx, OrderSide side, OrderType ordType, f64 limitPrice, f64 quantity, f64 leverage,
                            f64 tpPrice, f64 slPrice, bool reduceOnly, OrderSource source, bool requireConfirm, u64 nowSec,
                            bool postOnly = false);

    bool ExecuteOrderNow(EngineState* eng, u32 instIdx, OrderSide side, OrderType ordType, f64 limitPrice, f64 quantity, f64 leverage,
                         f64 tpPrice, f64 slPrice, bool reduceOnly, OrderSource source, u64 nowSec, bool postOnly = false);

    bool AmendSimOrder(EngineState* eng, u64 orderId, f64 newLimitPrice, f64 newTpPrice, f64 newSlPrice, u64 nowSec,
                       f64 newTriggerPrice = 0.0);
    bool UpdatePositionTpSl(EngineState* eng, u64 posId, f64 newTpPrice, f64 newSlPrice, TriggerPriceBasis basis = TriggerPriceBasis::Last);
    bool AdjustIsolatedPositionMargin(EngineState* eng, u64 posId, f64 signedDeltaUsdt);
    f64 ComputeMaxRemovablePositionMargin(const EngineState* eng, u64 posId);
    bool CancelSimOrder(EngineState* eng, u64 orderId);
    u32 CancelAllSimOrders(EngineState* eng, i32 filterInstIdx = -1);
    bool CloseSimPositionMarket(EngineState* eng, u64 posId, u64 nowSec);
    bool CloseSimPositionPartial(EngineState* eng, u64 posId, f64 fraction, u64 nowSec);

    // Intra-batch market extreme tracking, effective depletion book & read-only pre-trade preview
    void NoteMarketPriceSample(EngineState* eng, u32 instIdx, f64 lastPx, f64 markPx);
    void NoteOrderBookUpdated(EngineState* eng, u32 instIdx, u64 updatedMs);
    void BuildEffectiveOrderBook(const EngineState* eng, u32 instIdx, u64 nowMs, OrderBookSnapshot* outBook,
                                 bool* outHasActiveDepletion = nullptr);
    void PreviewOrderExecution(const EngineState* eng, const OrderSubmitParams& p, u64 nowMs, OrderExecutionPreview* outPreview);

    // Public trade tape & portfolio analytics
    void PushRecentMarketTrade(EngineState* eng, u32 instIdx, f64 price, f64 sizeBase, OrderSide side, u64 tsMs);
    void ComputeLedgerAnalytics(const EngineState* eng, LedgerAnalytics* outAnalytics);

    // Ledger management (arbitrary user-configurable virtual capital)
    void ResetSimLedger(EngineState* eng, f64 initialUsdt, u64 nowSec);

    // Persistence, legacy AppData migration & localization
    void MigrateLegacyAppData(const SChar* appDataDir);
    void SaveEngineState(const EngineState* eng);
    void FlushDirtyEngineStateIfDue(EngineState* eng, u64 nowUs, bool forceNow = false);
    bool LoadEngineState(EngineState* eng);
    const SChar* SimLedgerDisplayName(UiLang lang);
    void SetLanguage(EngineState* eng, UiLang lang);
    void ToggleLanguage(EngineState* eng);

    const SChar* BarIntervalName(u32 barIndex);
} // namespace Trade
