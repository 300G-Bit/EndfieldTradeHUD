#include "loopui/loopui.h"
#include "harness/platform.h"
#include "engine/engine_internal.h"
#include <cmath>
#include <stdio.h>
#include <string.h>

namespace
{
    SArena* g_testArena = nullptr;
    u32 g_checks = 0;
    u32 g_failures = 0;
    const char* g_currentTest = "";

    bool CheckImpl(bool cond, const char* expr, int line)
    {
        ++g_checks;
        if (cond) return true;
        ++g_failures;
        printf("FAIL %s:%d: %s\n", g_currentTest, line, expr);
        return false;
    }

    bool Near(f64 a, f64 b, f64 eps = 1e-5)
    {
        return std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= eps;
    }

#define CHECK_TRUE(expr) CheckImpl((expr), #expr, __LINE__)
#define CHECK_NEAR(a, b, eps) CheckImpl(Near((a), (b), (eps)), #a " ~= " #b, __LINE__)

    Trade::EngineState* MakeFreshEngine(SArena* arena, const SChar* appDataDir = nullptr, bool automationMode = true)
    {
        Trade::EngineState* eng = SArena_Push<Trade::EngineState>(arena);
        Trade::InitializeEngine(eng, appDataDir, automationMode);
        return eng;
    }

    void PinInstrumentFlatPrice(Trade::EngineState* eng, u32 instIdx, f64 price)
    {
        if (!eng || instIdx >= eng->InstrumentCount) return;
        Trade::InstrumentSpec& spec = eng->Instruments[instIdx];
        spec.LastPrice = price;
        spec.MarkPrice = price;
        spec.IndexPrice = price;
        Trade::OrderBookSnapshot& book = eng->Books[instIdx];
        memset(&book, 0, sizeof(book));
        SStr_Copy(book.InstId, spec.InstId);
        book.AskCount = 4;
        book.BidCount = 4;
        f64 cum = 0.0;
        for (u32 k = 0; k < 4; k++)
        {
            cum += 100.0;
            book.Asks[k] = {price, 100.0, cum};
            book.Bids[k] = {price, 100.0, cum};
        }
        book.UpdatedMs = 1735000000000ull;
    }

    void TestSameSideLeverageAddPreventsMarginExtraction()
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeFreshEngine(scratch.Arena);
        PinInstrumentFlatPrice(eng, 0, 100000.0);

        Trade::PaperLedger& sim = eng->SimLedger;
        const u64 t0 = 1735000000ull;

        // 1. Open 0.50 BTC Long @ 1x (~50,000 USDT isolated margin)
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.50, 1.0, 0.0, 0.0, false,
                                          Trade::OrderSource::Manual, t0, false));
        CHECK_TRUE(sim.PositionCount == 1);
        const f64 cashAfter1x = sim.CashUsdt;
        const f64 marginAfter1x = sim.Positions[0].MarginUsed;
        CHECK_NEAR(marginAfter1x, 50000.0, 1e-4);
        CHECK_NEAR(cashAfter1x, 100000.0 - 50000.0 - 25.0, 1e-4);

        // 2. Same-side add 0.01 BTC Long @ 20x (incremental addMargin = 50 USDT, addFee = 0.50 USDT)
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.01, 20.0, 0.0, 0.0, false,
                                          Trade::OrderSource::Manual, t0 + 5, false));
        CHECK_TRUE(sim.PositionCount == 1);
        CHECK_TRUE(sim.CashUsdt < cashAfter1x);
        CHECK_NEAR(sim.CashUsdt, cashAfter1x - 50.0 - 0.50, 1e-4);
        CHECK_NEAR(sim.Positions[0].Quantity, 0.51, 1e-8);
        CHECK_NEAR(sim.Positions[0].MarginUsed, 50050.0, 1e-4);

        // 3. Step valuation tick and confirm isolated MarginUsed & TotalEquityUsdt remain strictly conserved
        Trade::StepMarketAndMatching(eng, t0 + 10);
        CHECK_NEAR(sim.Positions[0].MarginUsed, 50050.0, 1e-4);
        CHECK_NEAR(sim.TotalEquityUsdt, sim.InitialEquityUsdt - sim.TotalFeesUsdt, 1e-4);
        CHECK_TRUE(sim.Positions[0].EstLiqPrice > 1000.0 && sim.Positions[0].EstLiqPrice < 10000.0);

        SArena_EndScratch(scratch);
    }

    void TestGapStopLossAndLiquidationBankruptcyCap()
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeFreshEngine(scratch.Arena);
        const u64 t0 = 1735001000ull;

        // Case A: Protective SL placed strictly ahead of EstLiqPrice gaps violently past bankruptcy
        PinInstrumentFlatPrice(eng, 0, 100000.0);
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.50, 10.0, 0.0, 0.0, false,
                                          Trade::OrderSource::Manual, t0, false));
        Trade::PaperLedger& sim = eng->SimLedger;
        CHECK_TRUE(sim.PositionCount == 1);
        const u64 posId = sim.Positions[0].Id;
        const f64 estLiq = sim.Positions[0].EstLiqPrice;
        // Exact closed-form: (100000 - 10000) / (1 - 0.0045 - 0.0005) = 90452.2613
        CHECK_NEAR(estLiq, 90452.2613, 0.5);
        CHECK_TRUE(Trade::UpdatePositionTpSl(eng, posId, 0.0, 92000.0));
        const f64 preGapCash = sim.CashUsdt;

        // Gap down to 75,000 (-12,500 raw loss > 5,000 isolated margin)
        PinInstrumentFlatPrice(eng, 0, 75000.0);
        Trade::StepMarketAndMatching(eng, t0 + 15);
        CHECK_TRUE(sim.PositionCount == 0);
        CHECK_TRUE(sim.FillCount >= 2);
        CHECK_TRUE(sim.FillHistory[sim.FillCount - 1].Source == Trade::OrderSource::TpSl);
        CHECK_NEAR(sim.CashUsdt, preGapCash, 1e-6);
        CHECK_TRUE(sim.CashUsdt >= 0.0);
        CHECK_NEAR(sim.TotalEquityUsdt, sim.CashUsdt, 1e-6);
        CHECK_NEAR(sim.TotalEquityUsdt, sim.InitialEquityUsdt + sim.RealizedPnlUsdt, 1e-5);

        // Case B: Pure forced liquidation gapping past bankruptcy on a Short position
        Trade::ResetSimLedger(eng, 100000.0, t0 + 30);
        PinInstrumentFlatPrice(eng, 0, 100000.0);
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Sell, Trade::OrderType::Market, 100000.0, 0.50, 10.0, 0.0, 0.0, false,
                                          Trade::OrderSource::Manual, t0 + 35, false));
        CHECK_TRUE(sim.PositionCount == 1);
        const f64 preLiqCash = sim.CashUsdt;

        PinInstrumentFlatPrice(eng, 0, 130000.0);
        Trade::StepMarketAndMatching(eng, t0 + 40);
        CHECK_TRUE(sim.PositionCount == 0);
        CHECK_TRUE(sim.FillCount >= 2);
        CHECK_TRUE(sim.FillHistory[sim.FillCount - 1].Source == Trade::OrderSource::Liquidation);
        CHECK_NEAR(sim.CashUsdt, preLiqCash, 1e-6);
        CHECK_NEAR(sim.TotalEquityUsdt, sim.InitialEquityUsdt + sim.RealizedPnlUsdt, 1e-5);

        SArena_EndScratch(scratch);
    }

    void TestAllInUnderwaterReduceOnlyClose()
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeFreshEngine(scratch.Arena);
        const u64 t0 = 1735002000ull;

        Trade::ResetSimLedger(eng, 10050.0, t0);
        PinInstrumentFlatPrice(eng, 0, 100000.0);

        // Nearly all-in 1.0 BTC Long @ 10x (margin = 10,000, fee = 50 -> CashUsdt == 0.0)
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 1.0, 10.0, 0.0, 0.0, false,
                                          Trade::OrderSource::Manual, t0 + 1, false));
        Trade::PaperLedger& sim = eng->SimLedger;
        CHECK_TRUE(sim.PositionCount == 1);
        CHECK_NEAR(sim.CashUsdt, 0.0, 1e-4);

        // Move price underwater to 91,000 (above EstLiqPrice 90,500; close fee ~45.5 USDT > CashUsdt 0.0)
        PinInstrumentFlatPrice(eng, 0, 91000.0);
        Trade::EngineDetail::RefreshLedgerValuation(eng, &sim);

        // 1. Partial ReduceOnly Market close of 0.40 BTC with 0 free cash must succeed
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Sell, Trade::OrderType::Market, 91000.0, 0.40, 10.0, 0.0, 0.0, true,
                                          Trade::OrderSource::Manual, t0 + 5, false));
        CHECK_TRUE(sim.PositionCount == 1);
        CHECK_NEAR(sim.Positions[0].Quantity, 0.60, 1e-8);

        // 2. Drain free cash back to 0.0 and submit oversized ReduceOnly Market order (2.0 BTC > 0.60 BTC)
        sim.CashUsdt = 0.0;
        sim.InitialEquityUsdt = 6000.0;
        CHECK_TRUE(Trade::StageOrSubmitOrder(eng, 0, Trade::OrderSide::Sell, Trade::OrderType::Market, 91000.0, 2.0, 10.0, 0.0, 0.0, true,
                                             Trade::OrderSource::Manual, false, t0 + 10, false));
        CHECK_TRUE(sim.PositionCount == 0);
        CHECK_NEAR(sim.FillHistory[sim.FillCount - 1].Quantity, 0.60, 1e-8);
        CHECK_TRUE(sim.CashUsdt >= 0.0);

        // 3. Explicit CloseSimPositionMarket when CashUsdt == 0.0 and underwater
        Trade::ResetSimLedger(eng, 5025.0, t0 + 20);
        PinInstrumentFlatPrice(eng, 0, 100000.0);
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.50, 10.0, 0.0, 0.0, false,
                                          Trade::OrderSource::Manual, t0 + 21, false));
        CHECK_NEAR(sim.CashUsdt, 0.0, 1e-4);
        const u64 posId = sim.Positions[0].Id;
        PinInstrumentFlatPrice(eng, 0, 91500.0);
        CHECK_TRUE(Trade::CloseSimPositionMarket(eng, posId, t0 + 25));
        CHECK_TRUE(sim.PositionCount == 0);
        CHECK_TRUE(sim.CashUsdt > 0.0);

        SArena_EndScratch(scratch);
    }

    void TestOppositeRestingOrderReconciliationAndLotSnapping()
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeFreshEngine(scratch.Arena);
        const u64 t0 = 1735003000ull;
        Trade::PaperLedger& sim = eng->SimLedger;

        // Part A: Preceding-index order lock accounting on opposite non-ReduceOnly SWAP limit orders
        PinInstrumentFlatPrice(eng, 0, 100000.0);
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.20, 10.0, 0.0, 0.0, false,
                                          Trade::OrderSource::Manual, t0, false));
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Sell, Trade::OrderType::Limit, 105000.0, 0.15, 10.0, 0.0, 0.0, false,
                                          Trade::OrderSource::Manual, t0 + 1, false));
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Sell, Trade::OrderType::Limit, 106000.0, 0.15, 10.0, 0.0, 0.0, false,
                                          Trade::OrderSource::Manual, t0 + 2, false));
        CHECK_TRUE(sim.OpenOrderCount == 2);
        CHECK_NEAR(sim.OpenOrders[0].LockedCash, 0.0, 1e-6);
        // Second 0.15 Sell has 0.05 covered by remaining 0.20 Long and 0.10 excess flip @ 106,000 / 10x + maker fee
        const f64 expectedLock1 = (106000.0 * 0.10) / 10.0 + (106000.0 * 0.15 * 0.0002) * (0.10 / 0.15);
        CHECK_NEAR(sim.OpenOrders[1].LockedCash, expectedLock1, 1e-4);

        Trade::EngineDetail::ReconcileOpenOrdersForInstrument(eng, &sim, S("BTC-USDT-SWAP"), Trade::InstType::Swap);
        CHECK_TRUE(sim.OpenOrderCount == 2);
        CHECK_NEAR(sim.OpenOrders[0].LockedCash, 0.0, 1e-6);
        CHECK_NEAR(sim.OpenOrders[1].LockedCash, expectedLock1, 1e-4);

        // Part B: SWAP ReduceOnly & SPOT Sell lot-snapped trimming and sub-lot cancellation
        Trade::ResetSimLedger(eng, 100000.0, t0 + 10);
        const i32 dogeSwapIdx = Trade::AddSymbolByIdToWatchlist(eng, S("DOGE-USDT-SWAP"), false, false);
        CHECK_TRUE(dogeSwapIdx >= 0);
        PinInstrumentFlatPrice(eng, (u32)dogeSwapIdx, 0.40);
        // DOGE-USDT-SWAP LotSize = 10.0, MinOrderQty = 10.0
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, (u32)dogeSwapIdx, Trade::OrderSide::Buy, Trade::OrderType::Market, 0.40, 100.0, 5.0, 0.0,
                                          0.0, false, Trade::OrderSource::Manual, t0 + 11, false));
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, (u32)dogeSwapIdx, Trade::OrderSide::Sell, Trade::OrderType::Limit, 0.45, 60.0, 5.0, 0.0, 0.0,
                                          true, Trade::OrderSource::Manual, t0 + 12, false));
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, (u32)dogeSwapIdx, Trade::OrderSide::Sell, Trade::OrderType::Limit, 0.48, 40.0, 5.0, 0.0, 0.0,
                                          true, Trade::OrderSource::Manual, t0 + 13, false));
        CHECK_TRUE(sim.OpenOrderCount == 2);

        // Shrink position to fractional 75.5 -> room for order[1] is 15.5 -> floors to 10.0 lot
        sim.Positions[0].Quantity = 75.5;
        Trade::EngineDetail::ReconcileOpenOrdersForInstrument(eng, &sim, S("DOGE-USDT-SWAP"), Trade::InstType::Swap);
        CHECK_TRUE(sim.OpenOrderCount == 2);
        CHECK_NEAR(sim.OpenOrders[0].Quantity, 60.0, 1e-8);
        CHECK_NEAR(sim.OpenOrders[1].Quantity, 10.0, 1e-8);

        // Shrink position to 65.0 -> room for order[1] is 5.0 (< MinOrderQty 10.0) -> order[1] cancelled
        sim.Positions[0].Quantity = 65.0;
        Trade::EngineDetail::ReconcileOpenOrdersForInstrument(eng, &sim, S("DOGE-USDT-SWAP"), Trade::InstType::Swap);
        CHECK_TRUE(sim.OpenOrderCount == 1);
        CHECK_NEAR(sim.OpenOrders[0].Quantity, 60.0, 1e-8);

        SArena_EndScratch(scratch);
    }

    void TestSwapFlipAssignsNewPositionIdAndClearsTpSl()
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeFreshEngine(scratch.Arena);
        PinInstrumentFlatPrice(eng, 0, 100000.0);
        const u64 t0 = 1735004000ull;

        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.10, 5.0, 110000.0, 94000.0,
                                          false, Trade::OrderSource::Manual, t0, false));
        Trade::PaperLedger& sim = eng->SimLedger;
        CHECK_TRUE(sim.PositionCount == 1);
        const u64 oldId = sim.Positions[0].Id;
        CHECK_NEAR(sim.Positions[0].TpPrice, 110000.0, 1e-4);
        CHECK_NEAR(sim.Positions[0].SlPrice, 94000.0, 1e-4);

        // Flip 0.10 Long into 0.15 Short via 0.25 Sell @ 10x without TP/SL
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Sell, Trade::OrderType::Market, 100000.0, 0.25, 10.0, 0.0, 0.0, false,
                                          Trade::OrderSource::Manual, t0 + 5, false));
        CHECK_TRUE(sim.PositionCount == 1);
        CHECK_TRUE(sim.Positions[0].Side == Trade::PosSide::Short);
        CHECK_NEAR(sim.Positions[0].Quantity, 0.15, 1e-8);
        CHECK_TRUE(sim.Positions[0].Id > oldId);
        CHECK_NEAR(sim.Positions[0].TpPrice, 0.0, 1e-8);
        CHECK_NEAR(sim.Positions[0].SlPrice, 0.0, 1e-8);
        CHECK_NEAR(sim.Positions[0].Leverage, 10.0, 1e-6);

        SArena_EndScratch(scratch);
    }

    void TestOfflineFundingClockAdvanceAndMarginShortfall()
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeFreshEngine(scratch.Arena, nullptr, false);
        PinInstrumentFlatPrice(eng, 0, 100000.0);
        const u64 staleFundingMs = 1735008000000ull;
        for (u32 i = 0; i < eng->InstrumentCount; i++)
        {
            if (eng->Instruments[i].Type == Trade::InstType::Swap)
            {
                eng->Instruments[i].NextFundingTimeMs = staleFundingMs;
            }
        }
        eng->Instruments[0].FundingRate = 0.0010; // +0.10% -> 0.50 BTC @ 100,000 = 50 USDT charge on Long

        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.50, 10.0, 0.0, 0.0, false,
                                          Trade::OrderSource::Manual, 1735000000ull, false));
        Trade::PaperLedger& sim = eng->SimLedger;
        CHECK_TRUE(sim.PositionCount == 1);
        const f64 marginBefore = sim.Positions[0].MarginUsed;
        const f64 liqBefore = sim.Positions[0].EstLiqPrice;
        sim.CashUsdt = 10.0; // Only 10 USDT free cash; remaining 40 USDT charge must deduct from isolated MarginUsed

        const u64 settleSec = 1735100000ull; // >25h after staleFundingMs (multiple missed 8h intervals)
        const u64 settleMs = settleSec * 1000ull;
        Trade::StepMarketAndMatching(eng, settleSec);

        CHECK_NEAR(sim.CashUsdt, 0.0, 1e-6);
        CHECK_NEAR(sim.Positions[0].MarginUsed, marginBefore - 40.0, 1e-4);
        CHECK_TRUE(sim.Positions[0].EstLiqPrice > liqBefore);
        CHECK_NEAR(sim.CumulativeFundingUsdt, -50.0, 1e-4);
        CHECK_TRUE(sim.FillHistory[sim.FillCount - 1].Source == Trade::OrderSource::Funding);

        // Every SWAP instrument (including flat ETH-USDT-SWAP & SOL-USDT-SWAP) must advance past settleMs
        for (u32 i = 0; i < eng->InstrumentCount; i++)
        {
            if (eng->Instruments[i].Type == Trade::InstType::Swap)
            {
                CHECK_TRUE(eng->Instruments[i].NextFundingTimeMs > settleMs);
            }
        }

        SArena_EndScratch(scratch);
    }

    void TestJsonSaveLoadRoundTrip()
    {
        SArenaTemp scratch = SArena_BeginScratch();
        const SChar* sysTmp = FileSystem::GetDirectory(scratch.Arena, FileSystem::Directory::Temporary);
        CHECK_TRUE(sysTmp != nullptr && sysTmp[0] != 0);

        SChar dirName[96];
        SStr_Format(dirName, S("obsidian-engine-test-%llu"), (unsigned long long)SCurrentProcessId());
        SChar tempDir[FileSystem::MaxPathLength] = {};
        CHECK_TRUE(FileSystem::JoinPath(sysTmp, dirName, tempDir, FileSystem::MaxPathLength));
        if (FileSystem::Exists(tempDir)) Harness::Platform::RemoveTree(tempDir);
        CHECK_TRUE(FileSystem::MakeDirectory(tempDir));

        const u64 t0 = 1735005000ull;
        Trade::EngineState* engSave = MakeFreshEngine(scratch.Arena, tempDir, false);
        PinInstrumentFlatPrice(engSave, 0, 100000.0);

        // Create blended isolated margin (1x + 20x add), a ReduceOnly partial close fill, and a ReduceOnly resting order
        CHECK_TRUE(Trade::ExecuteOrderNow(engSave, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.40, 1.0, 0.0, 0.0, false,
                                          Trade::OrderSource::Manual, t0, false));
        CHECK_TRUE(Trade::ExecuteOrderNow(engSave, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.10, 20.0, 0.0, 0.0,
                                          false, Trade::OrderSource::Manual, t0 + 1, false));
        CHECK_TRUE(Trade::ExecuteOrderNow(engSave, 0, Trade::OrderSide::Sell, Trade::OrderType::Market, 100000.0, 0.10, 10.0, 0.0, 0.0,
                                          true, Trade::OrderSource::Manual, t0 + 2, false));
        CHECK_TRUE(Trade::ExecuteOrderNow(engSave, 0, Trade::OrderSide::Sell, Trade::OrderType::Limit, 108000.0, 0.10, 10.0, 0.0, 0.0, true,
                                          Trade::OrderSource::Manual, t0 + 3, true));

        const f64 savedMarginUsed = engSave->SimLedger.Positions[0].MarginUsed;
        engSave->Prefs.ShowEma = false;
        engSave->Prefs.ShowMa = true;
        engSave->Prefs.ShowBoll = true;
        engSave->Prefs.ShowVwap = true;
        engSave->Prefs.ShowSar = true;
        engSave->Prefs.ShowSubVol = false;
        engSave->Prefs.ShowSubMacd = false;
        engSave->Prefs.ShowSubRsi = true;
        engSave->Prefs.ShowSubKdj = true;
        CHECK_TRUE(!engSave->Prefs.UseBundledFonts);
        engSave->Prefs.UseBundledFonts = true;
        engSave->Prefs.ShowSubAtr = true;
        Trade::SaveEngineState(engSave);
        CHECK_TRUE(FileSystem::Exists(engSave->PersistFilePath));

        Trade::EngineState* engLoad = MakeFreshEngine(scratch.Arena, tempDir, false);
        CHECK_TRUE(engLoad->SimLedger.PositionCount == 1);
        CHECK_NEAR(engLoad->SimLedger.Positions[0].MarginUsed, savedMarginUsed, 1e-4);
        CHECK_TRUE(engLoad->SimLedger.OpenOrderCount == 1);
        CHECK_TRUE(engLoad->SimLedger.OpenOrders[0].ReduceOnly);
        CHECK_TRUE(engLoad->SimLedger.OpenOrders[0].PostOnly);
        CHECK_TRUE(engLoad->SimLedger.FillCount == 3);
        CHECK_TRUE(!engLoad->SimLedger.FillHistory[0].ReduceOnly);
        CHECK_TRUE(!engLoad->SimLedger.FillHistory[1].ReduceOnly);
        CHECK_TRUE(engLoad->SimLedger.FillHistory[2].ReduceOnly);

        CHECK_TRUE(!engLoad->Prefs.ShowEma);
        CHECK_TRUE(engLoad->Prefs.ShowMa);
        CHECK_TRUE(engLoad->Prefs.ShowBoll);
        CHECK_TRUE(engLoad->Prefs.ShowVwap);
        CHECK_TRUE(engLoad->Prefs.ShowSar);
        CHECK_TRUE(!engLoad->Prefs.ShowSubVol);
        CHECK_TRUE(!engLoad->Prefs.ShowSubMacd);
        CHECK_TRUE(engLoad->Prefs.ShowSubRsi);
        CHECK_TRUE(engLoad->Prefs.ShowSubKdj);
        CHECK_TRUE(engLoad->Prefs.ShowSubAtr);
        CHECK_TRUE(engLoad->Prefs.UseBundledFonts);

        engLoad->Prefs.UseBundledFonts = false;
        Trade::SaveEngineState(engLoad);
        Trade::EngineState* engLoadNative = MakeFreshEngine(scratch.Arena, tempDir, false);
        CHECK_TRUE(!engLoadNative->Prefs.UseBundledFonts);

        Harness::Platform::RemoveTree(tempDir);
        SArena_EndScratch(scratch);
    }

    void TestLiveModeMutationGuards()
    {
        SArenaTemp scratch = SArena_BeginScratch();
        Trade::EngineState* eng = MakeFreshEngine(scratch.Arena);
        PinInstrumentFlatPrice(eng, 0, 100000.0);
        const u64 t0 = 1735006000ull;

        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.10, 5.0, 0.0, 0.0, false,
                                          Trade::OrderSource::Manual, t0, false));
        CHECK_TRUE(Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Limit, 92000.0, 0.05, 5.0, 0.0, 0.0, false,
                                          Trade::OrderSource::Manual, t0 + 1, false));
        const u64 posId = eng->SimLedger.Positions[0].Id;
        const u64 ordId = eng->SimLedger.OpenOrders[0].OrderId;
        const f64 cashBefore = eng->SimLedger.CashUsdt;

        eng->Mode = Trade::TradingMode::Live;
        CHECK_TRUE(!Trade::StageOrSubmitOrder(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.10, 5.0, 0.0, 0.0, false,
                                              Trade::OrderSource::Manual, false, t0 + 2, false));
        CHECK_TRUE(!Trade::ExecuteOrderNow(eng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.10, 5.0, 0.0, 0.0, false,
                                           Trade::OrderSource::Manual, t0 + 3, false));
        CHECK_TRUE(!Trade::AmendSimOrder(eng, ordId, 93000.0, 0.0, 0.0, t0 + 4));
        CHECK_TRUE(!Trade::UpdatePositionTpSl(eng, posId, 108000.0, 94000.0));
        CHECK_TRUE(!Trade::CancelSimOrder(eng, ordId));
        CHECK_TRUE(Trade::CancelAllSimOrders(eng) == 0);

        CHECK_TRUE(eng->SimLedger.PositionCount == 1);
        CHECK_TRUE(eng->SimLedger.OpenOrderCount == 1);
        CHECK_NEAR(eng->SimLedger.OpenOrders[0].Price, 92000.0, 1e-6);
        CHECK_NEAR(eng->SimLedger.Positions[0].TpPrice, 0.0, 1e-6);
        CHECK_NEAR(eng->SimLedger.CashUsdt, cashBefore, 1e-6);

        SArena_EndScratch(scratch);
    }

    void TestLegacyAppDataAutoMigration()
    {
        SArenaTemp scratch = SArena_BeginScratch();
        const SChar* sysTmp = FileSystem::GetDirectory(scratch.Arena, FileSystem::Directory::Temporary);
        CHECK_TRUE(sysTmp != nullptr && sysTmp[0] != 0);

        SChar rootName[96] = {};
        SStr_Format(rootName, S("obsidian-migrate-test-%llu"), (unsigned long long)SCurrentProcessId());
        SChar parentDir[FileSystem::MaxPathLength] = {};
        SChar legacyDir[FileSystem::MaxPathLength] = {};
        SChar obsidianDir[FileSystem::MaxPathLength] = {};
        CHECK_TRUE(FileSystem::JoinPath(sysTmp, rootName, parentDir, FileSystem::MaxPathLength));
        if (FileSystem::Exists(parentDir)) Harness::Platform::RemoveTree(parentDir);
        CHECK_TRUE(FileSystem::MakeDirectory(parentDir));
        CHECK_TRUE(FileSystem::JoinPath(parentDir, S("EndfieldTradeHUD"), legacyDir, FileSystem::MaxPathLength));
        CHECK_TRUE(FileSystem::JoinPath(parentDir, S("ObsidianDraft"), obsidianDir, FileSystem::MaxPathLength));
        CHECK_TRUE(FileSystem::MakeDirectory(legacyDir));

        // 1. Populate legacy EndfieldTradeHUD directory with endfield_paper_state.json + okx_api_cred.bin
        const u64 t0 = 1735007000ull;
        Trade::EngineState* legacyEng = MakeFreshEngine(scratch.Arena, nullptr, false);
        SStr_Copy(legacyEng->AppDataDir, legacyDir);
        CHECK_TRUE(FileSystem::JoinPath(legacyDir, S("endfield_paper_state.json"), legacyEng->PersistFilePath, FileSystem::MaxPathLength));
        Trade::ResetSimLedger(legacyEng, 250000.0, t0);
        PinInstrumentFlatPrice(legacyEng, 0, 100000.0);
        CHECK_TRUE(Trade::ExecuteOrderNow(legacyEng, 0, Trade::OrderSide::Buy, Trade::OrderType::Market, 100000.0, 0.25, 5.0, 0.0, 0.0,
                                          false, Trade::OrderSource::Manual, t0 + 1, false));
        legacyEng->Prefs.ShowMa = true;
        Trade::SaveEngineState(legacyEng);
        CHECK_TRUE(FileSystem::Exists(legacyEng->PersistFilePath));

        SChar legacyCredPath[FileSystem::MaxPathLength] = {};
        CHECK_TRUE(FileSystem::JoinPath(legacyDir, S("okx_api_cred.bin"), legacyCredPath, FileSystem::MaxPathLength));
        constexpr char kLegacyCred[] = "DPAPI_LEGACY_CRED_BLOB_V1";
        CHECK_TRUE(FileSystem::WriteEntireFileAtomic(legacyCredPath, kLegacyCred, sizeof(kLegacyCred) - 1));

        // 2. Boot fresh ObsidianDraft engine (non-automated) -> verifies one-time automatic migration
        Trade::EngineState* migratedEng = MakeFreshEngine(scratch.Arena, obsidianDir, false);
        CHECK_TRUE(FileSystem::Exists(migratedEng->PersistFilePath));
        CHECK_NEAR(migratedEng->Prefs.SimInitialUsdt, 250000.0, 1e-4);
        CHECK_NEAR(migratedEng->SimLedger.InitialEquityUsdt, 250000.0, 1e-4);
        CHECK_TRUE(migratedEng->SimLedger.PositionCount == 1);
        CHECK_NEAR(migratedEng->SimLedger.Positions[0].Quantity, 0.25, 1e-8);
        CHECK_TRUE(migratedEng->Prefs.ShowMa);

        SChar migratedCredPath[FileSystem::MaxPathLength] = {};
        CHECK_TRUE(FileSystem::JoinPath(obsidianDir, S("okx_api_cred.bin"), migratedCredPath, FileSystem::MaxPathLength));
        CHECK_TRUE(FileSystem::Exists(migratedCredPath));
        u8* credBytes = nullptr;
        u64 credSize = 0;
        CHECK_TRUE(FileSystem::ReadEntireFile(migratedCredPath, scratch.Arena, &credBytes, &credSize, 4096));
        CHECK_TRUE(credSize == sizeof(kLegacyCred) - 1 && memcmp(credBytes, kLegacyCred, sizeof(kLegacyCred) - 1) == 0);
        // Legacy files must remain untouched (non-destructive migration)
        CHECK_TRUE(FileSystem::Exists(legacyEng->PersistFilePath));
        CHECK_TRUE(FileSystem::Exists(legacyCredPath));

        // 3. Overwrite guard: once obsidian_paper_state.json / okx_api_cred.bin exist, migration must NEVER clobber them
        Trade::ResetSimLedger(migratedEng, 77777.0, t0 + 10);
        Trade::SaveEngineState(migratedEng);
        constexpr char kNewCred[] = "DPAPI_OBSIDIAN_CRED_BLOB_V2";
        CHECK_TRUE(FileSystem::WriteEntireFileAtomic(migratedCredPath, kNewCred, sizeof(kNewCred) - 1));

        Trade::MigrateLegacyAppData(obsidianDir);
        Trade::EngineState* secondBootEng = MakeFreshEngine(scratch.Arena, obsidianDir, false);
        CHECK_NEAR(secondBootEng->SimLedger.InitialEquityUsdt, 77777.0, 1e-4);
        CHECK_TRUE(secondBootEng->SimLedger.PositionCount == 0);
        u8* credBytes2 = nullptr;
        u64 credSize2 = 0;
        CHECK_TRUE(FileSystem::ReadEntireFile(migratedCredPath, scratch.Arena, &credBytes2, &credSize2, 4096));
        CHECK_TRUE(credSize2 == sizeof(kNewCred) - 1 && memcmp(credBytes2, kNewCred, sizeof(kNewCred) - 1) == 0);

        Harness::Platform::RemoveTree(parentDir);
        SArena_EndScratch(scratch);
    }

    struct TestEntry
    {
        const char* Name;
        void (*Fn)();
    };

    constexpr TestEntry c_tests[] = {
        {"SameSideLeverageAdd_PreventsMarginExtraction", TestSameSideLeverageAddPreventsMarginExtraction},
        {"GapStopLossAndLiquidation_BankruptcyCap", TestGapStopLossAndLiquidationBankruptcyCap},
        {"AllInUnderwaterReduceOnlyClose", TestAllInUnderwaterReduceOnlyClose},
        {"OppositeRestingOrderReconciliation_LotSnapping", TestOppositeRestingOrderReconciliationAndLotSnapping},
        {"SwapFlip_AssignsNewPositionIdAndClearsTpSl", TestSwapFlipAssignsNewPositionIdAndClearsTpSl},
        {"OfflineFunding_ClockAdvanceAndMarginShortfall", TestOfflineFundingClockAdvanceAndMarginShortfall},
        {"JsonSaveLoadRoundTrip_MarginUsedReduceOnlyPrefs", TestJsonSaveLoadRoundTrip},
        {"LegacyAppData_AutoMigrationAndNoOverwrite", TestLegacyAppDataAutoMigration},
        {"LiveModeMutationGuards", TestLiveModeMutationGuards},
    };
} // namespace

u32 RunStreamVaultTests(SArena* arena, u32* ioChecks, u32* ioFailures);
u32 RunMatchingMicrostructureTests(SArena* arena, u32* ioChecks, u32* ioFailures);

int main()
{
    g_testArena = SArena_Create({.Name = "ObsidianEngineTests"});
    constexpr u32 total = (u32)(sizeof(c_tests) / sizeof(c_tests[0]));
    u32 failedCases = 0;

    for (u32 i = 0; i < total; i++)
    {
        g_currentTest = c_tests[i].Name;
        const u32 before = g_failures;
        c_tests[i].Fn();
        const bool ok = (g_failures == before);
        if (!ok) ++failedCases;
        printf("%s %s\n", ok ? "PASS" : "FAIL", c_tests[i].Name);
    }

    const u32 extraTotal = 4 + 10;
    failedCases += RunStreamVaultTests(g_testArena, &g_checks, &g_failures);
    failedCases += RunMatchingMicrostructureTests(g_testArena, &g_checks, &g_failures);

    printf("%u of %u engine test suites passed (%u checks)\n", (total + extraTotal) - failedCases, total + extraTotal, g_checks);
    SArena_Release(g_testArena);
    g_testArena = nullptr;
    return failedCases == 0 ? 0 : 1;
}
