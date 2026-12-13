#include "engine/engine_internal.h"
#include <string.h>

namespace Trade
{
    namespace EngineDetail
    {
        void PushEquityPoint(PaperLedger* ledger, f64 equity, f64 baseline)
        {
            if (equity <= 0.0) equity = 0.0;
            if (baseline <= 0.0) baseline = equity;
            if (ledger->CurveCount < MaxEquitySamples)
            {
                ledger->EquityCurve[ledger->CurveCount] = equity;
                ledger->BaselineCurve[ledger->CurveCount] = baseline;
                ledger->CurveCount++;
            }
            else
            {
                for (u32 i = 1; i < MaxEquitySamples; i++)
                {
                    ledger->EquityCurve[i - 1] = ledger->EquityCurve[i];
                    ledger->BaselineCurve[i - 1] = ledger->BaselineCurve[i];
                }
                ledger->EquityCurve[MaxEquitySamples - 1] = equity;
                ledger->BaselineCurve[MaxEquitySamples - 1] = baseline;
            }
        }

        void RecordFill(PaperLedger* ledger, const PaperOrder& filled)
        {
            if (ledger->FillCount >= MaxFills)
            {
                for (u32 i = 1; i < MaxFills; i++)
                    ledger->FillHistory[i - 1] = ledger->FillHistory[i];
                ledger->FillHistory[MaxFills - 1] = filled;
            }
            else
            {
                ledger->FillHistory[ledger->FillCount++] = filled;
            }
            ledger->TableRevision++;
        }

        f64 LookupFeeRate(const EngineState* eng, InstType type, bool isMaker)
        {
            if (type == InstType::Spot) return isMaker ? eng->RealOkx.SpotMakerFee : eng->RealOkx.SpotTakerFee;
            return isMaker ? eng->RealOkx.SwapMakerFee : eng->RealOkx.SwapTakerFee;
        }

        f64 OrderLockedCash(const PaperOrder& ord)
        {
            if (ord.ReduceOnly) return 0.0;
            if (ord.Type == InstType::Spot) return ord.Side == OrderSide::Buy ? (ord.Price * ord.Quantity) : 0.0;
            return (ord.Price * ord.Quantity) / Max64(1.0, ord.Leverage);
        }

        void RefreshLedgerValuation(EngineState* eng, PaperLedger* ledger)
        {
            f64 totalMargin = 0.0;
            f64 totalSpotVal = 0.0;
            f64 totalUpnl = 0.0;

            for (u32 i = 0; i < ledger->PositionCount; i++)
            {
                PaperPosition& pos = ledger->Positions[i];
                const i32 idx = FindInstrumentIndex(eng, pos.InstId);
                if (idx >= 0)
                {
                    const f64 px =
                        eng->Instruments[idx].MarkPrice > 0.0 ? eng->Instruments[idx].MarkPrice : eng->Instruments[idx].LastPrice;
                    if (px > 0.0) pos.MarkPrice = px;
                }

                if (pos.Type == InstType::Spot)
                {
                    const f64 mktVal = pos.Quantity * pos.MarkPrice;
                    const f64 costVal = pos.Quantity * pos.AvgEntry;
                    pos.UnrealizedPnl = mktVal - costVal;
                    pos.MarginUsed = costVal;
                    pos.UnrealizedRoePct = costVal > 1e-6 ? (pos.UnrealizedPnl / costVal) * 100.0 : 0.0;
                    pos.EstLiqPrice = 0.0;
                    totalSpotVal += mktVal;
                    totalUpnl += pos.UnrealizedPnl;
                }
                else
                {
                    const f64 lev = Max64(1.0, pos.Leverage);
                    const f64 notional = pos.Quantity * pos.MarkPrice;
                    const f64 entryNotional = pos.Quantity * pos.AvgEntry;
                    pos.MarginUsed = entryNotional / lev;
                    pos.UnrealizedPnl = (pos.Side == PosSide::Long) ? (notional - entryNotional) : (entryNotional - notional);
                    pos.UnrealizedRoePct = pos.MarginUsed > 1e-6 ? (pos.UnrealizedPnl / pos.MarginUsed) * 100.0 : 0.0;
                    // Maintenance margin ~ 0.5% approx
                    const f64 maintFactor = Max64(0.01, (1.0 / lev) - 0.005);
                    pos.EstLiqPrice =
                        (pos.Side == PosSide::Long) ? Max64(0.0, pos.AvgEntry * (1.0 - maintFactor)) : (pos.AvgEntry * (1.0 + maintFactor));
                    totalMargin += pos.MarginUsed;
                    totalUpnl += pos.UnrealizedPnl;
                }
            }

            // Include locked cash/margin in resting open orders
            f64 lockedOpenOrders = 0.0;
            for (u32 i = 0; i < ledger->OpenOrderCount; i++)
            {
                lockedOpenOrders += OrderLockedCash(ledger->OpenOrders[i]);
            }

            ledger->TotalMarginUsed = totalMargin + lockedOpenOrders;
            ledger->TotalSpotValue = totalSpotVal;
            ledger->TotalUnrealizedPnl = totalUpnl;
            ledger->TotalEquityUsdt = ledger->CashUsdt + totalSpotVal + totalMargin + lockedOpenOrders + totalUpnl;
        }

        void ApplyFillToPositions(EngineState* eng, PaperLedger* ledger, PaperOrder* ord)
        {
            const f64 fillPx = ord->FilledPrice;
            const f64 qty = ord->Quantity;
            const f64 lev = ord->Type == InstType::Spot ? 1.0 : Max64(1.0, ord->Leverage);

            // Locate existing position for this InstId
            i32 existingIdx = -1;
            for (u32 i = 0; i < ledger->PositionCount; i++)
            {
                if (SStr_Compare(ledger->Positions[i].InstId, ord->InstId) == 0 && ledger->Positions[i].Type == ord->Type)
                {
                    existingIdx = (i32)i;
                    break;
                }
            }

            if (ord->Type == InstType::Spot)
            {
                if (ord->Side == OrderSide::Buy)
                {
                    const f64 cost = fillPx * qty + ord->FeeUsdt;
                    ledger->CashUsdt -= cost;
                    if (existingIdx >= 0)
                    {
                        PaperPosition& p = ledger->Positions[existingIdx];
                        const f64 totalQty = p.Quantity + qty;
                        p.AvgEntry = (p.AvgEntry * p.Quantity + fillPx * qty) / totalQty;
                        p.Quantity = totalQty;
                        if (ord->TpPrice > 0.0) p.TpPrice = ord->TpPrice;
                        if (ord->SlPrice > 0.0) p.SlPrice = ord->SlPrice;
                    }
                    else if (ledger->PositionCount < MaxPositions)
                    {
                        PaperPosition& p = ledger->Positions[ledger->PositionCount++];
                        p = {};
                        p.Id = ledger->NextPositionId++;
                        SStr_Copy(p.InstId, ord->InstId);
                        p.Type = InstType::Spot;
                        p.Side = PosSide::Long;
                        p.Quantity = qty;
                        p.AvgEntry = fillPx;
                        p.MarkPrice = fillPx;
                        p.Leverage = 1.0;
                        p.TpPrice = ord->TpPrice;
                        p.SlPrice = ord->SlPrice;
                    }
                }
                else // SPOT Sell
                {
                    if (existingIdx >= 0)
                    {
                        PaperPosition& p = ledger->Positions[existingIdx];
                        const f64 closeQty = Min64(p.Quantity, qty);
                        const f64 grossProceeds = closeQty * fillPx;
                        const f64 pnl = (fillPx - p.AvgEntry) * closeQty - ord->FeeUsdt;
                        ledger->CashUsdt += grossProceeds - ord->FeeUsdt;
                        ledger->RealizedPnlUsdt += pnl;
                        ord->RealizedPnl = pnl;
                        ledger->ClosedTrades++;
                        if (pnl > 0.0) ledger->WinningTrades++;

                        p.Quantity -= closeQty;
                        if (p.Quantity <= 1e-7)
                        {
                            for (u32 k = (u32)existingIdx + 1; k < ledger->PositionCount; k++)
                                ledger->Positions[k - 1] = ledger->Positions[k];
                            ledger->PositionCount--;
                        }
                    }
                }
            }
            else // SWAP (Net-mode perpetual futures)
            {
                const PosSide orderDir = (ord->Side == OrderSide::Buy) ? PosSide::Long : PosSide::Short;
                if (existingIdx < 0)
                {
                    if (!ord->ReduceOnly && ledger->PositionCount < MaxPositions)
                    {
                        const f64 margin = (fillPx * qty) / lev;
                        ledger->CashUsdt -= (margin + ord->FeeUsdt);
                        PaperPosition& p = ledger->Positions[ledger->PositionCount++];
                        p = {};
                        p.Id = ledger->NextPositionId++;
                        SStr_Copy(p.InstId, ord->InstId);
                        p.Type = InstType::Swap;
                        p.Side = orderDir;
                        p.Quantity = qty;
                        p.AvgEntry = fillPx;
                        p.MarkPrice = fillPx;
                        p.Leverage = lev;
                        p.MarginUsed = margin;
                        p.TpPrice = ord->TpPrice;
                        p.SlPrice = ord->SlPrice;
                    }
                }
                else
                {
                    PaperPosition& p = ledger->Positions[existingIdx];
                    if (p.Side == orderDir)
                    {
                        // Add to same-side position
                        const f64 addMargin = (fillPx * qty) / lev;
                        ledger->CashUsdt -= (addMargin + ord->FeeUsdt);
                        const f64 newQty = p.Quantity + qty;
                        p.AvgEntry = (p.AvgEntry * p.Quantity + fillPx * qty) / newQty;
                        p.Quantity = newQty;
                        p.Leverage = lev;
                        p.MarginUsed += addMargin;
                        if (ord->TpPrice > 0.0) p.TpPrice = ord->TpPrice;
                        if (ord->SlPrice > 0.0) p.SlPrice = ord->SlPrice;
                    }
                    else
                    {
                        // Reduce or flip opposite-side position
                        const f64 closeQty = Min64(p.Quantity, qty);
                        const f64 releasedMargin = p.MarginUsed * (closeQty / Max64(1e-9, p.Quantity));
                        const f64 rawPnl = (p.Side == PosSide::Long) ? (fillPx - p.AvgEntry) * closeQty : (p.AvgEntry - fillPx) * closeQty;
                        const f64 netPnl = rawPnl - ord->FeeUsdt;

                        ledger->CashUsdt += releasedMargin + rawPnl - ord->FeeUsdt;
                        ledger->RealizedPnlUsdt += netPnl;
                        ord->RealizedPnl = netPnl;
                        ledger->ClosedTrades++;
                        if (netPnl > 0.0) ledger->WinningTrades++;

                        p.Quantity -= closeQty;
                        p.MarginUsed -= releasedMargin;

                        const f64 remFlip = ord->ReduceOnly ? 0.0 : (qty - closeQty);
                        if (p.Quantity <= 1e-7)
                        {
                            if (remFlip > 1e-7)
                            {
                                const f64 flipMargin = (fillPx * remFlip) / lev;
                                ledger->CashUsdt -= flipMargin;
                                p.Side = orderDir;
                                p.Quantity = remFlip;
                                p.AvgEntry = fillPx;
                                p.Leverage = lev;
                                p.MarginUsed = flipMargin;
                                p.TpPrice = ord->TpPrice;
                                p.SlPrice = ord->SlPrice;
                            }
                            else
                            {
                                for (u32 k = (u32)existingIdx + 1; k < ledger->PositionCount; k++)
                                    ledger->Positions[k - 1] = ledger->Positions[k];
                                ledger->PositionCount--;
                            }
                        }
                    }
                }
            }

            ledger->TotalFeesUsdt += ord->FeeUsdt;
            ledger->TableRevision++;
            RefreshLedgerValuation(eng, ledger);
        }
    } // namespace EngineDetail

    void ResetSimLedger(EngineState* eng, f64 initialUsdt, u64 nowSec)
    {
        (void)nowSec;
        f64 clamped = initialUsdt;
        if (clamped < 1.0) clamped = 1.0;
        if (clamped > 1000000000000.0) clamped = 1000000000000.0;

        eng->Prefs.SimInitialUsdt = clamped;

        PaperLedger& sim = eng->SimLedger;
        const u64 nextOrd = sim.NextOrderId > 5001 ? sim.NextOrderId : 5001;
        memset(&sim, 0, sizeof(PaperLedger));
        SStr_Copy(sim.Name, SimLedgerDisplayName(eng->Language));
        sim.InitialEquityUsdt = clamped;
        sim.CashUsdt = clamped;
        sim.NextOrderId = nextOrd;
        sim.NextPositionId = 1;
        sim.TableRevision = 1;
        for (u32 k = 0; k < 24; k++)
            EngineDetail::PushEquityPoint(&sim, clamped, clamped);
        EngineDetail::RefreshLedgerValuation(eng, &sim);
        SaveEngineState(eng);

        SChar msg[140];
        if (eng->Language == UiLang::EnUS)
            SStr_Format(msg, S("Simulation account reset to %.2f USDT."), clamped);
        else
            SStr_Format(msg, S("模拟盘已按 %.2f USDT 初始本金重置。"), clamped);
        EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("模拟盘资金已更新"), S("SIM CAPITAL UPDATED")), msg);
    }
} // namespace Trade
