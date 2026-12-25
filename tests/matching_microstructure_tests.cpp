#include "loopui/loopui.h"
#include "harness/platform.h"
#include "engine/engine_internal.h"
#include <cmath>
#include <stdio.h>
#include <string.h>

namespace
{
    struct MatchCtx
    {
        SArena* Arena;
        u32* Checks;
        u32* Failures;
        const char* Current;
    };

    bool CheckImpl(MatchCtx& ctx, bool cond, const char* expr, int line)
    {
        ++(*ctx.Checks);
        if (cond) return true;
        ++(*ctx.Failures);
        printf("FAIL %s:%d: %s\n", ctx.Current, line, expr);
        return false;
    }

    bool Near(f64 a, f64 b, f64 eps = 1e-5)
    {
        return std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= eps;
    }

#define MM_CHECK(expr) CheckImpl(ctx, (expr), #expr, __LINE__)
#define MM_NEAR(a, b, eps) CheckImpl(ctx, Near((a), (b), (eps)), #a " ~= " #b, __LINE__)

    Trade::EngineState* MakeEng(SArena* a, const SChar* appDataDir = nullptr, bool autoMode = true)
    {
        Trade::EngineState* eng = SArena_Push<Trade::EngineState>(a);
        Trade::InitializeEngine(eng, appDataDir, autoMode);
        return eng;
    }

    void SetCustomBook(Trade::EngineState* eng, u32 instIdx, f64 lastPx, f64 markPx, const Trade::BookLevel* asks, u32 askCount,
                       const Trade::BookLevel* bids, u32 bidCount, u64 tsMs = 1735000000000ull)
    {
        eng->MarketStreamMode = Trade::StreamMode::RestPolling; // Disable OfflineSim synthetic tape noise in deterministic tests
        Trade::InstrumentSpec& spec = eng->Instruments[instIdx];
        spec.LastPrice = lastPx;
        spec.MarkPrice = markPx > 0.0 ? markPx : lastPx;
        spec.IndexPrice = spec.MarkPrice;
        Trade::OrderBookSnapshot& book = eng->Books[instIdx];
        memset(&book, 0, sizeof(book));
        SStr_Copy(book.InstId, spec.InstId);
        f64 cumA = 0.0;
        for (u32 i = 0; i < askCount && i < Trade::MaxBookLevels; i++)
        {
            cumA += asks[i].Size;
            book.Asks[i] = {asks[i].Price, asks[i].Size, cumA};
        }
        book.AskCount = askCount;
        f64 cumB = 0.0;
        for (u32 i = 0; i < bidCount && i < Trade::MaxBookLevels; i++)
        {
            cumB += bids[i].Size;
            book.Bids[i] = {bids[i].Price, bids[i].Size, cumB};
        }
        book.BidCount = bidCount;
        book.UpdatedMs = tsMs;
        memset(&eng->BookDepletion[instIdx], 0, sizeof(eng->BookDepletion[instIdx]));
        memset(&eng->BatchEnvelope[instIdx], 0, sizeof(eng->BatchEnvelope[instIdx]));
        Trade::NoteOrderBookUpdated(eng, instIdx, tsMs);
    }

    void TestPriceTimePriorityFifo(MatchCtx& ctx)
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeEng(scratch.Arena);
        const Trade::BookLevel asks[1] = {{100000.0, 5.0, 0.0}};
        const Trade::BookLevel bids[1] = {{99980.0, 5.0, 0.0}};
        SetCustomBook(eng, 0, 99990.0, 99990.0, asks, 1, bids, 1);

        // Place Buy #1 (lower 99990, older), Buy #2 (lower 99990, newer), Buy #3 (better 99995)
        MM_CHECK(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Limit, 99990.0, 1.0, 10.0, 0.0, 0.0, false,
                                        Trade::OrderSource::Manual, 1735000001ull));
        MM_CHECK(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Limit, 99990.0, 1.0, 10.0, 0.0, 0.0, false,
                                        Trade::OrderSource::Manual, 1735000002ull));
        MM_CHECK(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Limit, 99995.0, 1.0, 10.0, 0.0, 0.0, false,
                                        Trade::OrderSource::Manual, 1735000003ull));
        const u64 id1 = eng->SimLedger.OpenOrders[0].OrderId;
        const u64 id3 = eng->SimLedger.OpenOrders[2].OrderId;

        u32 sortedIdx[Trade::MaxOrders] = {};
        const u32 n = Trade::EngineDetail::BuildPriceTimeOrderIndices(eng->SimLedger, false, sortedIdx);
        MM_CHECK(n == 3);
        MM_CHECK(eng->SimLedger.OpenOrders[sortedIdx[0]].OrderId == id3); // Better price first
        MM_CHECK(eng->SimLedger.OpenOrders[sortedIdx[1]].OrderId == id1); // Earlier OrderId FIFO

        // Aggressor sell at 99990 trades through better bid id3 (99995) AND fills older id1 (99990) before newer id2 (99990)
        const u64 id2 = eng->SimLedger.OpenOrders[1].OrderId;
        Trade::PushRecentMarketTrade(eng, 0, 99990.0, 1.0, Trade::OrderSide::Sell, 1735000004000ull);
        Trade::StepMarketAndMatching(eng, 1735000004ull);
        MM_CHECK(eng->SimLedger.FillCount == 2);
        MM_CHECK(eng->SimLedger.FillHistory[0].OrderId == id3);
        MM_CHECK(eng->SimLedger.FillHistory[1].OrderId == id1);
        MM_CHECK(eng->SimLedger.OpenOrderCount == 1);
        MM_CHECK(eng->SimLedger.OpenOrders[0].OrderId == id2);

        SArena_EndScratch(scratch);
    }

    void TestQueueAheadBookShrinkAndPartialFill(MatchCtx& ctx)
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeEng(scratch.Arena);
        const Trade::BookLevel asks[1] = {{95010.0, 10.0, 0.0}};
        const Trade::BookLevel bids[1] = {{95000.0, 10.0, 0.0}};
        SetCustomBook(eng, 0, 95005.0, 95005.0, asks, 1, bids, 1, 1735000000000ull);

        MM_CHECK(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Limit, 95000.0, 2.0, 10.0, 0.0, 0.0, false,
                                        Trade::OrderSource::Manual, 1735000001ull));
        MM_CHECK(eng->SimLedger.OpenOrderCount == 1);
        MM_NEAR(eng->SimLedger.OpenOrders[0].QueueAheadQty, 10.0, 1e-6);

        // 1. Sell trade of 6.0 @ 95000 drains queue to 4.0 -> 0 fills yet
        Trade::PushRecentMarketTrade(eng, 0, 95000.0, 6.0, Trade::OrderSide::Sell, 1735000001500ull);
        Trade::StepMarketAndMatching(eng, 1735000002ull);
        MM_CHECK(eng->SimLedger.FillCount == 0);
        MM_NEAR(eng->SimLedger.OpenOrders[0].QueueAheadQty, 4.0, 1e-6);

        // 2. Book level shrinks 10 -> 5 (cancels ahead reduce QueueAheadQty smoothly)
        const Trade::BookLevel bidsShrink[1] = {{95000.0, 5.0, 0.0}};
        SetCustomBook(eng, 0, 95005.0, 95005.0, asks, 1, bidsShrink, 1, 1735000002500ull);
        MM_CHECK(eng->SimLedger.OpenOrders[0].QueueAheadQty < 4.0);
        const f64 qBeforeFill = eng->SimLedger.OpenOrders[0].QueueAheadQty;

        // 3. Sell trade matching queue + 0.500 BTC triggers exact partial Maker fill
        Trade::PushRecentMarketTrade(eng, 0, 95000.0, qBeforeFill + 0.50, Trade::OrderSide::Sell, 1735000003000ull);
        Trade::StepMarketAndMatching(eng, 1735000003ull);
        MM_CHECK(eng->SimLedger.FillCount == 1);
        MM_CHECK(eng->SimLedger.OpenOrderCount == 1);
        MM_NEAR(eng->SimLedger.FillHistory[0].Quantity, 0.50, 1e-6);
        MM_NEAR(eng->SimLedger.OpenOrders[0].FilledQuantity, 0.50, 1e-6);
        MM_NEAR(eng->SimLedger.OpenOrders[0].Quantity, 1.50, 1e-6);
        MM_NEAR(eng->SimLedger.TotalEquityUsdt,
                eng->SimLedger.InitialEquityUsdt - eng->SimLedger.TotalFeesUsdt + eng->SimLedger.TotalUnrealizedPnl, 1e-3);

        SArena_EndScratch(scratch);
    }

    void TestMarketableLimitSplitAndTif(MatchCtx& ctx)
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeEng(scratch.Arena);
        Trade::ResetSimLedger(eng, 200000.0, 1735000000ull);
        const Trade::BookLevel asks[2] = {{95000.0, 1.0, 0.0}, {95010.0, 2.0, 0.0}};
        const Trade::BookLevel bids[1] = {{94990.0, 5.0, 0.0}};

        // 1. FOK 2.0 @ 95000 -> killed (only 1.0 available)
        SetCustomBook(eng, 0, 94995.0, 94995.0, asks, 2, bids, 1, 1735000000000ull);
        Trade::OrderSubmitParams p = {};
        p.InstIdx = 0;
        p.Side = Trade::OrderSide::Buy;
        p.OrdType = Trade::OrderType::Limit;
        p.Tif = Trade::TimeInForce::FOK;
        p.LimitPrice = 95000.0;
        p.Quantity = 2.0;
        p.Leverage = 10.0;
        p.Source = Trade::OrderSource::Manual;
        p.NowSec = 1735000001ull;
        MM_CHECK(!Trade::ExecuteOrderNowEx(eng, p));
        MM_CHECK(eng->SimLedger.FillCount == 0 && eng->SimLedger.OpenOrderCount == 0);

        // 2. IOC 2.0 @ 95000 -> fills 1.0 @ 95000, expires remainder 1.0
        p.Tif = Trade::TimeInForce::IOC;
        MM_CHECK(Trade::ExecuteOrderNowEx(eng, p));
        MM_CHECK(eng->SimLedger.FillCount == 1 && eng->SimLedger.OpenOrderCount == 0);
        MM_NEAR(eng->SimLedger.FillHistory[0].Quantity, 1.0, 1e-6);
        MM_NEAR(eng->SimLedger.FillHistory[0].FilledPrice, 95000.0, 1e-4);

        // 3. GTC 2.0 @ 95000 on fresh book -> fills 1.0 Taker + rests 1.0 Maker @ 95000
        Trade::ResetSimLedger(eng, 200000.0, 1735000002ull);
        SetCustomBook(eng, 0, 94995.0, 94995.0, asks, 2, bids, 1, 1735000002000ull);
        p.Tif = Trade::TimeInForce::GTC;
        p.NowSec = 1735000003ull;
        MM_CHECK(Trade::ExecuteOrderNowEx(eng, p));
        MM_CHECK(eng->SimLedger.FillCount == 1 && eng->SimLedger.OpenOrderCount == 1);
        MM_NEAR(eng->SimLedger.FillHistory[0].Quantity, 1.0, 1e-6);
        MM_NEAR(eng->SimLedger.FillHistory[0].FeeUsdt, 95000.0 * 0.0005, 1e-3); // Taker fee
        MM_NEAR(eng->SimLedger.OpenOrders[0].Quantity, 1.0, 1e-6);
        MM_NEAR(eng->SimLedger.OpenOrders[0].FilledQuantity, 1.0, 1e-6);
        MM_NEAR(eng->SimLedger.OpenOrders[0].Price, 95000.0, 1e-4);

        SArena_EndScratch(scratch);
    }

    void TestLiquidityDepletionAndReplenish(MatchCtx& ctx)
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeEng(scratch.Arena);
        Trade::ResetSimLedger(eng, 200000.0, 1735000000ull);
        const Trade::BookLevel asks[2] = {{95000.0, 1.0, 0.0}, {95010.0, 10.0, 0.0}};
        const Trade::BookLevel bids[1] = {{94990.0, 10.0, 0.0}};
        SetCustomBook(eng, 0, 94995.0, 94995.0, asks, 2, bids, 1, 1735000000000ull);

        MM_CHECK(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 0.0, 1.0, 10.0, 0.0, 0.0, false,
                                        Trade::OrderSource::Manual, 1735000001ull));
        MM_NEAR(eng->SimLedger.FillHistory[0].FilledPrice, 95000.0, 1e-4);

        // Immediate second buy at same timestamp cannot re-consume depleted 95000 level
        MM_CHECK(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 0.0, 1.0, 10.0, 0.0, 0.0, false,
                                        Trade::OrderSource::Manual, 1735000001ull));
        MM_NEAR(eng->SimLedger.FillHistory[1].FilledPrice, 95010.0, 1e-4);

        // After 1s replenishment, 95000 liquidity is available again
        MM_CHECK(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 0.0, 1.0, 10.0, 0.0, 0.0, false,
                                        Trade::OrderSource::Manual, 1735000002ull));
        MM_NEAR(eng->SimLedger.FillHistory[2].FilledPrice, 95000.0, 1e-4);

        SArena_EndScratch(scratch);
    }

    void TestIntraBatchWickEnvelopeAndMarkBasis(MatchCtx& ctx)
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeEng(scratch.Arena);
        const Trade::BookLevel asks[1] = {{96010.0, 10.0, 0.0}};
        const Trade::BookLevel bids[1] = {{95990.0, 10.0, 0.0}};
        SetCustomBook(eng, 0, 96000.0, 96000.0, asks, 1, bids, 1, 1735000000000ull);

        // 1. Wick-through fills resting limit even when end-of-frame LastPrice bounced back to 96000
        MM_CHECK(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Limit, 95000.0, 0.1, 10.0, 0.0, 0.0, false,
                                        Trade::OrderSource::Manual, 1735000001ull));
        Trade::NoteMarketPriceSample(eng, 0, 94900.0, 96000.0);
        Trade::StepMarketAndMatching(eng, 1735000002ull);
        MM_CHECK(eng->SimLedger.OpenOrderCount == 0 && eng->SimLedger.PositionCount == 1);

        // 2. Mark-price TP/SL ignores LastPrice wick past SL, then fires when MarkPrice crosses SL
        const u64 posId = eng->SimLedger.Positions[0].Id;
        MM_CHECK(Trade::UpdatePositionTpSl(eng, posId, 99000.0, 92000.0, Trade::TriggerPriceBasis::Mark));
        Trade::NoteMarketPriceSample(eng, 0, 90000.0, 95500.0);
        Trade::StepMarketAndMatching(eng, 1735000003ull);
        MM_CHECK(eng->SimLedger.PositionCount == 1);
        Trade::NoteMarketPriceSample(eng, 0, 95500.0, 91900.0);
        Trade::StepMarketAndMatching(eng, 1735000004ull);
        MM_CHECK(eng->SimLedger.PositionCount == 0);
        MM_CHECK(eng->SimLedger.FillHistory[eng->SimLedger.FillCount - 1].Source == Trade::OrderSource::TpSl);

        SArena_EndScratch(scratch);
    }

    void TestConditionalStopAndOcoCleanup(MatchCtx& ctx)
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeEng(scratch.Arena);
        const Trade::BookLevel asks[1] = {{100000.0, 10.0, 0.0}};
        const Trade::BookLevel bids[1] = {{100000.0, 10.0, 0.0}};
        SetCustomBook(eng, 0, 100000.0, 100000.0, asks, 1, bids, 1, 1735000000000ull);

        // 1. Open 0.50 Long @ 10x, then place BOTH Limit TP (ReduceOnly) AND Stop-Market SL (ReduceOnly)
        MM_CHECK(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.50, 10.0, 0.0, 0.0, false,
                                        Trade::OrderSource::Manual, 1735000001ull));
        MM_CHECK(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Sell, Trade::OrderType::Limit, 105000.0, 0.50, 10.0, 0.0, 0.0, true,
                                        Trade::OrderSource::Manual, 1735000002ull));

        Trade::OrderSubmitParams sp = {};
        sp.InstIdx = 0;
        sp.Side = Trade::OrderSide::Sell;
        sp.OrdType = Trade::OrderType::Market;
        sp.Quantity = 0.50;
        sp.Leverage = 10.0;
        sp.TriggerPrice = 97000.0;
        sp.TriggerBasis = Trade::TriggerPriceBasis::Last;
        sp.ReduceOnly = true;
        sp.Source = Trade::OrderSource::Manual;
        sp.NowSec = 1735000003ull;
        MM_CHECK(Trade::ExecuteOrderNowEx(eng, sp));
        MM_CHECK(eng->SimLedger.OpenOrderCount == 2);
        MM_CHECK(eng->SimLedger.OpenOrders[1].IsTriggerOrder);
        MM_NEAR(eng->SimLedger.OpenOrders[1].LockedCash, 0.0, 1e-6);

        // 2. Hit TP 105,000 -> position closes AND orphaned Stop-Market SL is auto-cancelled (OCO cleanup!)
        const Trade::BookLevel asksHi[1] = {{105010.0, 10.0, 0.0}};
        const Trade::BookLevel bidsHi[1] = {{105000.0, 10.0, 0.0}};
        SetCustomBook(eng, 0, 105000.0, 105000.0, asksHi, 1, bidsHi, 1, 1735000004000ull);
        Trade::StepMarketAndMatching(eng, 1735000004ull);
        MM_CHECK(eng->SimLedger.PositionCount == 0);
        MM_CHECK(eng->SimLedger.OpenOrderCount == 0);

        // 3. Breakout Stop-Limit Buy triggers cleanly and queues a resting Limit order below Ask (105010)
        sp.Side = Trade::OrderSide::Buy;
        sp.OrdType = Trade::OrderType::Limit;
        sp.LimitPrice = 104000.0;
        sp.TriggerPrice = 109000.0;
        sp.ReduceOnly = false;
        sp.Quantity = 0.10;
        MM_CHECK(Trade::ExecuteOrderNowEx(eng, sp));
        MM_CHECK(eng->SimLedger.OpenOrderCount == 1 && eng->SimLedger.OpenOrders[0].IsTriggerOrder);
        Trade::NoteMarketPriceSample(eng, 0, 109500.0, 109500.0);
        Trade::StepMarketAndMatching(eng, 1735000005ull);
        MM_CHECK(eng->SimLedger.OpenOrderCount == 1 && !eng->SimLedger.OpenOrders[0].IsTriggerOrder);

        SArena_EndScratch(scratch);
    }

    void TestTieredMmrAndMarginAdjust(MatchCtx& ctx)
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeEng(scratch.Arena);
        MM_CHECK(Trade::EngineDetail::LookupSwapTierMmr(50000.0, 20.0) < Trade::EngineDetail::LookupSwapTierMmr(500000.0, 20.0));
        MM_CHECK(Trade::EngineDetail::LookupSwapTierMmr(500000.0, 20.0) < Trade::EngineDetail::LookupSwapTierMmr(2000000.0, 20.0));

        const Trade::BookLevel asks[1] = {{100000.0, 10.0, 0.0}};
        const Trade::BookLevel bids[1] = {{100000.0, 10.0, 0.0}};
        SetCustomBook(eng, 0, 100000.0, 100000.0, asks, 1, bids, 1, 1735000000000ull);
        MM_CHECK(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.50, 10.0, 0.0, 0.0, false,
                                        Trade::OrderSource::Manual, 1735000001ull));
        const u64 posId = eng->SimLedger.Positions[0].Id;
        const f64 liq0 = eng->SimLedger.Positions[0].EstLiqPrice;
        MM_NEAR(liq0, 90000.0 / (1.0 - 0.0045 - 0.0005), 0.5);

        // Add +1000 USDT margin -> lowers EstLiqPrice
        const f64 cash0 = eng->SimLedger.CashUsdt;
        MM_CHECK(Trade::AdjustIsolatedPositionMargin(eng, posId, 1000.0));
        MM_NEAR(eng->SimLedger.CashUsdt, cash0 - 1000.0, 1e-4);
        MM_CHECK(eng->SimLedger.Positions[0].EstLiqPrice < liq0 - 1000.0);

        // Excess withdrawal rejected; valid withdrawal refunds cash and raises EstLiqPrice
        const f64 maxRem = Trade::ComputeMaxRemovablePositionMargin(eng, posId);
        MM_CHECK(maxRem > 1000.0);
        MM_CHECK(!Trade::AdjustIsolatedPositionMargin(eng, posId, -(maxRem + 500.0)));
        MM_CHECK(Trade::AdjustIsolatedPositionMargin(eng, posId, -1000.0));
        MM_NEAR(eng->SimLedger.CashUsdt, cash0, 1e-4);
        MM_NEAR(eng->SimLedger.Positions[0].EstLiqPrice, liq0, 0.5);

        SArena_EndScratch(scratch);
    }

    void TestPersistentSymbolStatsAndRoundTrip(MatchCtx& ctx)
    {
        SArenaTemp scratch = SArena_BeginScratch();
        const SChar* sysTmp = FileSystem::GetDirectory(scratch.Arena, FileSystem::Directory::Temporary);
        MM_CHECK(sysTmp != nullptr && sysTmp[0] != 0);
        SChar tempDir[FileSystem::MaxPathLength] = {};
        MM_CHECK(FileSystem::JoinPath(sysTmp, S("obsidian-mm-persist"), tempDir, FileSystem::MaxPathLength));
        if (FileSystem::Exists(tempDir)) Harness::Platform::RemoveTree(tempDir);
        MM_CHECK(FileSystem::MakeDirectory(tempDir));

        Trade::EngineState* eng = MakeEng(scratch.Arena, tempDir, false);
        const Trade::BookLevel asks[1] = {{100000.0, 50.0, 0.0}};
        const Trade::BookLevel bids[1] = {{100000.0, 50.0, 0.0}};
        SetCustomBook(eng, 0, 100000.0, 100000.0, asks, 1, bids, 1, 1735000000000ull);

        // Push MaxFills + 30 fills to force ring-buffer wrap-around
        const u32 fillTarget = Trade::MaxFills + 30;
        for (u32 i = 0; i < fillTarget; i++)
        {
            Trade::PaperOrder f = {};
            f.OrderId = 9000 + i;
            SStr_Copy(f.InstId, (i & 1u) ? S("ETH-USDT-SWAP") : S("BTC-USDT-SWAP"));
            f.Type = Trade::InstType::Swap;
            f.Source = Trade::OrderSource::Manual;
            f.Status = Trade::OrderStatus::Filled;
            f.ReduceOnly = true;
            f.FilledPrice = 1000.0;
            f.Quantity = 1.0;
            f.FeeUsdt = 0.50;
            f.RealizedPnl = (i & 1u) ? 2.0 : 5.0;
            eng->SimLedger.RealizedPnlUsdt += f.RealizedPnl;
            eng->SimLedger.TotalFeesUsdt += f.FeeUsdt;
            Trade::EngineDetail::RecordFill(&eng->SimLedger, f);
        }

        Trade::LedgerAnalytics an = {};
        Trade::ComputeLedgerAnalytics(eng, &an);
        f64 sumPnl = 0.0, sumFee = 0.0;
        for (u32 i = 0; i < an.SymbolCount; i++)
        {
            sumPnl += an.BySymbol[i].RealizedPnlUsdt;
            sumFee += an.BySymbol[i].FeesUsdt;
        }
        MM_NEAR(sumPnl, eng->SimLedger.RealizedPnlUsdt, 1e-4);
        MM_NEAR(sumFee, eng->SimLedger.TotalFeesUsdt, 1e-4);

        // Round-trip save & reload preserves SymbolStats & new order fields
        Trade::OrderSubmitParams sp = {};
        sp.InstIdx = 0;
        sp.Side = Trade::OrderSide::Buy;
        sp.OrdType = Trade::OrderType::Limit;
        sp.Tif = Trade::TimeInForce::GTC;
        sp.LimitPrice = 94000.0;
        sp.Quantity = 0.05;
        sp.Leverage = 5.0;
        sp.TriggerPrice = 95000.0;
        sp.TriggerBasis = Trade::TriggerPriceBasis::Mark;
        sp.Source = Trade::OrderSource::Manual;
        sp.NowSec = 1735000010ull;
        MM_CHECK(Trade::ExecuteOrderNowEx(eng, sp));
        Trade::SaveEngineState(eng);

        Trade::EngineState* loaded = MakeEng(scratch.Arena, tempDir, false);
        MM_CHECK(loaded->SimLedger.SymbolStatCount == 2);
        MM_CHECK(loaded->SimLedger.OpenOrderCount == 1);
        MM_CHECK(loaded->SimLedger.OpenOrders[0].IsTriggerOrder);
        MM_CHECK(loaded->SimLedger.OpenOrders[0].TriggerBasis == Trade::TriggerPriceBasis::Mark);
        MM_NEAR(loaded->SimLedger.OpenOrders[0].TriggerPrice, 95000.0, 1e-4);

        Harness::Platform::RemoveTree(tempDir);
        SArena_EndScratch(scratch);
    }

    void TestPreTradePreviewEffectiveBookAndToastRing(MatchCtx& ctx)
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeEng(scratch.Arena);
        Trade::ResetSimLedger(eng, 200000.0, 1735000000ull);
        const Trade::BookLevel asks[2] = {{100000.0, 1.0, 0.0}, {100100.0, 4.0, 0.0}};
        const Trade::BookLevel bids[2] = {{99990.0, 2.0, 0.0}, {99900.0, 4.0, 0.0}};
        const u64 t0Ms = 1735000000000ull;
        SetCustomBook(eng, 0, 99995.0, 99995.0, asks, 2, bids, 2, t0Ms);

        // 1. Market buy 2.0 walks 1.0 @ 100000 + 1.0 @ 100100 -> VWAP 100050, slip 5.0 bps
        Trade::OrderSubmitParams p = {};
        p.InstIdx = 0;
        p.Side = Trade::OrderSide::Buy;
        p.OrdType = Trade::OrderType::Market;
        p.Tif = Trade::TimeInForce::GTC;
        p.Quantity = 2.0;
        p.Leverage = 10.0;
        p.Source = Trade::OrderSource::Manual;
        p.NowSec = 1735000000ull;
        Trade::OrderExecutionPreview prev = {};
        Trade::PreviewOrderExecution(eng, p, t0Ms, &prev);
        MM_CHECK(prev.Valid);
        MM_NEAR(prev.EstAvgFillPx, 100050.0, 1e-4);
        MM_NEAR(prev.SlippageBps, 5.0, 0.05);
        MM_CHECK(prev.EstLiqPrice > 85000.0 && prev.EstLiqPrice < 95000.0);
        MM_CHECK(!prev.TierLeverageExceeded);

        // Execute the market order and verify post-trade EstLiqPrice matches preview exactly
        const f64 previewLiq = prev.EstLiqPrice;
        MM_CHECK(Trade::ExecuteOrderNowEx(eng, p));
        MM_CHECK(eng->SimLedger.PositionCount == 1);
        MM_NEAR(eng->SimLedger.Positions[0].EstLiqPrice, previewLiq, 0.5);

        // 2. Effective book immediately reflects depletion of level 0 (100000) & recovers fully after 800ms
        Trade::OrderBookSnapshot effNow = {};
        bool activeDep = false;
        Trade::BuildEffectiveOrderBook(eng, 0, t0Ms, &effNow, &activeDep);
        MM_CHECK(activeDep);
        MM_CHECK(effNow.AskCount == 1);
        MM_NEAR(effNow.Asks[0].Price, 100100.0, 1e-4);
        MM_NEAR(effNow.Asks[0].Size, 3.0, 1e-4);

        Trade::OrderBookSnapshot effRecovered = {};
        Trade::BuildEffectiveOrderBook(eng, 0, t0Ms + 850ull, &effRecovered, &activeDep);
        MM_CHECK(!activeDep);
        MM_CHECK(effRecovered.AskCount == 2);
        MM_NEAR(effRecovered.Asks[0].Size, 1.0, 1e-4);

        // 3. Post-Only crossing spread, FOK insufficient liquidity, and 5-tier leverage exceeded flags
        p.OrdType = Trade::OrderType::Limit;
        p.LimitPrice = 100000.0;
        p.Quantity = 2.0;
        p.PostOnly = true;
        Trade::PreviewOrderExecution(eng, p, t0Ms + 900ull, &prev);
        MM_CHECK(prev.PostOnlyWouldCross);

        p.PostOnly = false;
        p.Tif = Trade::TimeInForce::FOK;
        Trade::PreviewOrderExecution(eng, p, t0Ms + 900ull, &prev);
        MM_CHECK(prev.FokInsufficientLiquidity);

        p.Tif = Trade::TimeInForce::GTC;
        Trade::PreviewOrderExecution(eng, p, t0Ms + 900ull, &prev);
        MM_NEAR(prev.ImmediateTakerQty, 1.0, 1e-6);
        MM_NEAR(prev.RestingMakerQty, 1.0, 1e-6);

        // 4. Multi-slot ToastRing preserves consecutive notifications without overwriting
        const u32 seqBefore = eng->ToastWriteSeq;
        Trade::EngineDetail::PushToast(eng, 1, S("T1"), S("M1"));
        Trade::EngineDetail::PushToast(eng, 2, S("T2"), S("M2"));
        Trade::EngineDetail::PushToast(eng, 3, S("T3"), S("M3"));
        MM_CHECK(eng->ToastWriteSeq == seqBefore + 3u);
        MM_CHECK(SStr_Compare(eng->ToastRing[(eng->ToastWriteSeq - 3u) % Trade::MaxToastSlots].Title, S("T1")) == 0);
        MM_CHECK(SStr_Compare(eng->ToastRing[(eng->ToastWriteSeq - 2u) % Trade::MaxToastSlots].Title, S("T2")) == 0);
        MM_CHECK(SStr_Compare(eng->ToastRing[(eng->ToastWriteSeq - 1u) % Trade::MaxToastSlots].Title, S("T3")) == 0);

        SArena_EndScratch(scratch);
    }

    void TestPositionTpSlBasisAndTriggerZeroReservation(MatchCtx& ctx)
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeEng(scratch.Arena);
        Trade::ResetSimLedger(eng, 200000.0, 1735000000ull);
        const Trade::BookLevel asks[1] = {{100000.0, 5.0, 0.0}};
        const Trade::BookLevel bids[1] = {{99990.0, 5.0, 0.0}};
        SetCustomBook(eng, 0, 99995.0, 99995.0, asks, 1, bids, 1, 1735000000000ull);

        // 1. Open SWAP Long with Mark-based TP/SL and verify editing preserves TriggerPriceBasis::Mark
        Trade::OrderSubmitParams p = {};
        p.InstIdx = 0;
        p.Side = Trade::OrderSide::Buy;
        p.OrdType = Trade::OrderType::Market;
        p.Quantity = 0.5;
        p.Leverage = 10.0;
        p.TpPrice = 104000.0;
        p.SlPrice = 96000.0;
        p.TpSlBasis = Trade::TriggerPriceBasis::Mark;
        p.Source = Trade::OrderSource::Manual;
        p.NowSec = 1735000001ull;
        MM_CHECK(Trade::ExecuteOrderNowEx(eng, p));
        MM_CHECK(eng->SimLedger.PositionCount == 1);
        const Trade::PaperPosition& pos = eng->SimLedger.Positions[0];
        MM_CHECK(pos.TpSlBasis == Trade::TriggerPriceBasis::Mark);
        MM_CHECK(Trade::UpdatePositionTpSl(eng, pos.Id, 105000.0, pos.SlPrice, pos.TpSlBasis));
        MM_CHECK(eng->SimLedger.Positions[0].TpSlBasis == Trade::TriggerPriceBasis::Mark);

        // 2. Untriggered Reduce-Only Stop order leaves ReservedSwapReduceOnlyQty == 0.0
        Trade::OrderSubmitParams st = {};
        st.InstIdx = 0;
        st.Side = Trade::OrderSide::Sell;
        st.OrdType = Trade::OrderType::Market;
        st.Quantity = 0.5;
        st.Leverage = 10.0;
        st.TriggerPrice = 95000.0;
        st.TriggerBasis = Trade::TriggerPriceBasis::Mark;
        st.ReduceOnly = true;
        st.Source = Trade::OrderSource::Manual;
        st.NowSec = 1735000002ull;
        MM_CHECK(Trade::ExecuteOrderNowEx(eng, st));
        MM_CHECK(eng->SimLedger.OpenOrderCount == 1);
        MM_NEAR(Trade::EngineDetail::ReservedSwapReduceOnlyQty(eng->SimLedger, S("BTC-USDT-SWAP"), Trade::OrderSide::Sell), 0.0, 1e-8);

        SArena_EndScratch(scratch);
    }
} // namespace

u32 RunMatchingMicrostructureTests(SArena* arena, u32* ioChecks, u32* ioFailures)
{
    struct Entry
    {
        const char* Name;
        void (*Fn)(MatchCtx&);
    };
    static constexpr Entry c_mmTests[] = {
        {"PriceTimePriority_FifoAndPriceOrdering", TestPriceTimePriorityFifo},
        {"QueueAhead_TradeDrain_BookShrink_AndPartialFillConservation", TestQueueAheadBookShrinkAndPartialFill},
        {"MarketableLimitSplit_And_Tif_GtcIocFok", TestMarketableLimitSplitAndTif},
        {"LocalLiquidityDepletion_AndTimedReplenishment", TestLiquidityDepletionAndReplenish},
        {"IntraBatchWickEnvelope_ZeroMissedAndMarkVsLastBasis", TestIntraBatchWickEnvelopeAndMarkBasis},
        {"ConditionalStopMarketStopLimit_AndOcoCleanup", TestConditionalStopAndOcoCleanup},
        {"TieredMmr_ExactAlgebraicLiqPrice_AndIsolatedMarginAdjust", TestTieredMmrAndMarginAdjust},
        {"PersistentSymbolAnalyticsPastRingCap_AndRoundTrip", TestPersistentSymbolStatsAndRoundTrip},
        {"PreTradePreview_EffectiveDepletionBook_AndToastRing", TestPreTradePreviewEffectiveBookAndToastRing},
        {"PositionTpSlBasisPreservation_AndTriggerZeroReservation", TestPositionTpSlBasisAndTriggerZeroReservation},
    };
    u32 failed = 0;
    for (u32 i = 0; i < (u32)(sizeof(c_mmTests) / sizeof(c_mmTests[0])); i++)
    {
        MatchCtx ctx = {arena, ioChecks, ioFailures, c_mmTests[i].Name};
        const u32 before = *ioFailures;
        c_mmTests[i].Fn(ctx);
        const bool ok = (*ioFailures == before);
        if (!ok) ++failed;
        printf("%s %s\n", ok ? "PASS" : "FAIL", c_mmTests[i].Name);
    }
    return failed;
}
