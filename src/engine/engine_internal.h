#pragma once
#include "engine/paper_engine.h"

namespace Trade::EngineDetail
{
    inline constexpr const SChar* PickLang(const EngineState* eng, const SChar* zh, const SChar* en) noexcept
    {
        return (eng && eng->Language == UiLang::EnUS) ? en : zh;
    }

    inline f64 Abs64(f64 v) noexcept
    {
        return v < 0.0 ? -v : v;
    }
    inline f64 Max64(f64 a, f64 b) noexcept
    {
        return a > b ? a : b;
    }
    inline f64 Min64(f64 a, f64 b) noexcept
    {
        return a < b ? a : b;
    }

    // Engine lifecycle & notifications (paper_engine.cpp)
    bool IsInstrumentReferencedByLedger(const EngineState* eng, const SChar* instId, InstType type);
    void SyncLocalizedEngineNames(EngineState* eng);
    void PushToast(EngineState* eng, u8 kind, const SChar* title, const SChar* msg);
    u64 ResolveExecutionTsMs(const EngineState* eng, i32 instIdx, u64 nowSec);

    // Market telemetry, book-walk & pre-trade validation (paper_technicals.cpp)
    u64 SeedAnchorEpochMs(const EngineState* eng);
    void PopulateSeedTelemetry(const EngineState* eng, InstrumentSpec& s, f64 fundingHint);
    void SeedCandlesForInstrument(EngineState* eng, u32 idx, f64 anchorPrice);
    f64 ContraTopPrice(const EngineState* eng, u32 instIdx, OrderSide side);
    bool IsMarketableLimit(const EngineState* eng, u32 instIdx, OrderSide side, f64 limitPrice);
    f64 ComputeBookWalkFillPrice(const EngineState* eng, u32 instIdx, OrderSide side, f64 qty, f64 limitCapPx = 0.0);
    f64 FloorQtyToLot(f64 qty, f64 lotSize);
    bool ValidateTpSlDirectional(EngineState* eng, InstType instType, bool isLongDir, bool isSpotSell, bool reduceOnly, f64 minRefPx,
                                 f64 maxRefPx, f64 tpPrice, f64 slPrice);
    bool ValidateReduceOnlyAndHoldings(EngineState* eng, const PaperLedger& ledger, const InstrumentSpec& spec, OrderSide side,
                                       OrderType ordType, f64 quantity, bool reduceOnly, u64 excludeOrderId = 0);
    bool ValidateMinOrderSize(EngineState* eng, const PaperLedger& ledger, const InstrumentSpec& spec, OrderSide side, f64 snappedQty,
                              bool reduceOnly);

    // CLOB microstructure, liquidity depletion, FIFO queue & intra-batch envelope (paper_book_exec.cpp)
    inline constexpr u64 kDepletionReplenishMs = 800ull;

    struct BookWalkResult
    {
        f64 FilledQty;
        f64 AvgFillPx;
        f64 TotalNotional;
        u32 LevelsConsumed;
    };

    f64 LookupSwapTierMmr(f64 notionalUsdt, f64 maxInstLev);
    u64 ResolveDepletionNowMs(const EngineState* eng, i32 instIdx, u64 nowSec);
    f64 QueryDepletedQty(const BookDepletionOverlay& ov, bool isAskSide, f64 price, f64 tick, u64 nowMs);
    void RecordBookDepletion(BookDepletionOverlay* ov, bool isAskSide, f64 price, f64 tick, f64 consumedQty, u64 nowMs);
    void OnLiveBookSnapshotReplenish(BookDepletionOverlay* ov, const OrderBookSnapshot& book, f64 tick, u64 updatedMs);
    void WalkOrderBookLiquidity(EngineState* eng, u32 instIdx, OrderSide side, f64 qty, f64 limitCapPx, u64 nowMs, bool commitDepletion,
                                BookWalkResult* out);
    u32 BuildPriceTimeOrderIndices(const PaperLedger& ledger, bool triggersOnly, u32 outIndices[MaxOrders]);
    f64 EstimateInitialQueueAhead(const EngineState* eng, u32 instIdx, OrderSide side, f64 limitPx, u64 nowMs, f64* outLevelQty);
    void OnBookUpdatedQueueAdvance(EngineState* eng, u32 instIdx, u64 updatedMs);
    void OnPublicTradeQueueAdvance(EngineState* eng, u32 instIdx, f64 tradePx, f64 baseSize, OrderSide aggSide);
    void ResetAllBatchEnvelopes(EngineState* eng);
    void MarkEngineStateDirty(EngineState* eng);
    void UpdateSymbolStatsFromFill(PaperLedger* ledger, const PaperOrder& filled);
    void RebuildSymbolStatsFromFillHistory(PaperLedger* ledger);

    // Shared matching helpers (paper_matching.cpp -> paper_match_loop.cpp)
    f64 MatchingBasisPriceFor(const InstrumentSpec& spec, TriggerPriceBasis basis);
    void MatchingPostOnlyRejectToast(EngineState* eng);
    void MatchingRemoveOpenOrderAt(PaperLedger* ledger, u32 idx);
    i32 MatchingFindOpenOrderIndexById(const PaperLedger& ledger, u64 orderId);
    bool MatchingCommitTakerFillSlice(EngineState* eng, PaperLedger* ledger, u32 instIdx, const PaperOrder& templateOrd, f64 sliceQty,
                                      f64 fillPx, f64 initQty, u64 nowSec, u64 filledTsMs, f64* outFeeUsdt);
    void MatchingNotifyFillToast(EngineState* eng, const InstrumentSpec& spec, OrderSide side, f64 qty, f64 fillPx, const SChar* zhTag,
                                 const SChar* enTag);

    // Ledger accounting & valuation (paper_ledger.cpp)
    void PushEquityPoint(PaperLedger* ledger, f64 equity, f64 baseline);
    void RecordFill(PaperLedger* ledger, const PaperOrder& filled);
    void AccumulateGrossTradePnl(PaperLedger* ledger, f64 netTradePnl);
    f64 LookupFeeRate(const EngineState* eng, InstType type, bool isMaker);
    f64 OrderLockedCash(const PaperOrder& ord);
    i32 FindLedgerPositionIndex(const PaperLedger& ledger, const SChar* instId, InstType type);
    f64 HeldSpotQty(const PaperLedger& ledger, const SChar* instId);
    f64 ReservedSpotSellQty(const PaperLedger& ledger, const SChar* instId, u64 excludeOrderId = 0);
    f64 ReservedSwapReduceOnlyQty(const PaperLedger& ledger, const SChar* instId, OrderSide closeSide, u64 excludeOrderId = 0);
    bool HasPositionSlotForOrder(const PaperLedger& ledger, const SChar* instId, InstType type, OrderSide side, bool reduceOnly,
                                 bool countOpenOrders, u64 excludeOrderId = 0);
    f64 ComputeRestingOrderLock(const EngineState* eng, const PaperLedger& ledger, const PaperOrder& ord, u64 excludeOrderId = 0);
    f64 ComputeImmediateCashNeeded(const PaperLedger& ledger, InstType type, const SChar* instId, OrderSide side, f64 execPx, f64 qty,
                                   f64 leverage, f64 feeUsdt, bool reduceOnly);
    void ReconcileOpenOrdersForInstrument(EngineState* eng, PaperLedger* ledger, const SChar* instId, InstType type);
    void RefreshLedgerValuation(EngineState* eng, PaperLedger* ledger);
    void ApplyFillToPositions(EngineState* eng, PaperLedger* ledger, PaperOrder* ord);

    // Risk, liquidation & 8h funding settlement (paper_risk.cpp)
    void LiquidateSwapPositionAt(EngineState* eng, PaperLedger* ledger, u32 posIdx, f64 execPx, f64 tickSize, u64 nowSec);
    bool SettleSwapFundingIfDue(EngineState* eng, PaperLedger* ledger, u64 nowSec);
    bool StepPositionTriggersAndLiquidation(EngineState* eng, PaperLedger* ledger, u64 nowSec);

    // UI preferences & window placement storage (paper_storage_prefs.cpp)
    f64 StorageSanitizeFinite(f64 v, f64 fallback, f64 minVal) noexcept;
    f32 StorageClampF32(f32 v, f32 minVal, f32 maxVal, f32 fallback) noexcept;
    void SerializeUiPreferences(SArena* a, Json::Value* root, const EngineState* eng);
    void DeserializeUiPreferences(EngineState* eng, const Json::Value* root);
} // namespace Trade::EngineDetail
