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
                                p.RealBaseQty = 0.0;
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

    void CloneRealAccountToMirror(EngineState* eng, u64 nowSec)
    {
        (void)nowSec;
        PaperLedger& mirror = eng->Ledgers[(u8)LedgerKind::Mirror];
        const OkxRealSnapshot& real = eng->RealOkx;

        mirror.OpenOrderCount = 0;
        mirror.PositionCount = 0;
        mirror.RealizedPnlUsdt = 0.0;
        mirror.TotalFeesUsdt = 0.0;
        mirror.WinningTrades = 0;
        mirror.ClosedTrades = 0;
        mirror.TableRevision++;

        f64 cashUsdt = 0.0;

        for (u32 i = 0; i < real.BalanceCount; i++)
        {
            const RealAssetItem& b = real.Balances[i];
            if (b.TotalBal <= 1e-8) continue;

            if (SStr_CompareIgnoreCaseAscii(b.Ccy, S("USDT")) == 0 || SStr_CompareIgnoreCaseAscii(b.Ccy, S("USDC")) == 0 ||
                SStr_CompareIgnoreCaseAscii(b.Ccy, S("USDG")) == 0)
            {
                cashUsdt += b.TotalBal;
                continue;
            }

            // Map non-stablecoin spot holding into a simulated spot position
            SChar spotInst[32];
            SStr_Format(spotInst, S("%s-USDT"), b.Ccy);
            const f64 impliedPx = (b.UsdValue > 0.0 && b.TotalBal > 1e-8) ? (b.UsdValue / b.TotalBal) : 1.0;
            const i32 instIdx = EnsureInstrument(eng, spotInst, InstType::Spot, impliedPx);
            const f64 px = (instIdx >= 0 && eng->Instruments[instIdx].LastPrice > 0.0) ? eng->Instruments[instIdx].LastPrice : impliedPx;

            if (px * b.TotalBal < 0.50 || mirror.PositionCount >= MaxPositions) continue;

            PaperPosition& p = mirror.Positions[mirror.PositionCount++];
            p = {};
            p.Id = mirror.NextPositionId++;
            SStr_Copy(p.InstId, spotInst);
            p.Type = InstType::Spot;
            p.Side = PosSide::Long;
            p.Quantity = b.TotalBal;
            p.RealBaseQty = b.TotalBal;
            p.AvgEntry = px;
            p.MarkPrice = px;
            p.Leverage = 1.0;
        }

        // Import real SWAP / margin positions
        for (u32 i = 0; i < real.PositionCount && mirror.PositionCount < MaxPositions; i++)
        {
            const RealPositionItem& rp = real.Positions[i];
            if (rp.Quantity <= 1e-8) continue;

            EnsureInstrument(eng, rp.InstId, rp.Type, rp.MarkPrice > 0.0 ? rp.MarkPrice : rp.AvgEntry);

            PaperPosition& p = mirror.Positions[mirror.PositionCount++];
            p = {};
            p.Id = mirror.NextPositionId++;
            SStr_Copy(p.InstId, rp.InstId);
            p.Type = rp.Type;
            p.Side = rp.Side;
            p.Quantity = rp.Quantity;
            p.RealBaseQty = rp.Quantity;
            p.AvgEntry = rp.AvgEntry > 0.0 ? rp.AvgEntry : rp.MarkPrice;
            p.MarkPrice = rp.MarkPrice > 0.0 ? rp.MarkPrice : rp.AvgEntry;
            p.Leverage = EngineDetail::Max64(1.0, rp.Leverage);
            p.MarginUsed = rp.MarginUsed;
        }

        // If the real account has 0 free USDT (e.g. funds in Earn or empty account), ensure usable cash or mirror exact valuation
        if (cashUsdt <= 0.01 && real.TotalValuationUsdt > 0.0 && mirror.PositionCount == 0)
            cashUsdt = real.TotalValuationUsdt;
        else if (cashUsdt <= 0.01 && !real.Synced)
            cashUsdt = 25000.0;

        mirror.CashUsdt = cashUsdt;
        EngineDetail::RefreshLedgerValuation(eng, &mirror);
        mirror.InitialEquityUsdt = EngineDetail::Max64(1.0, mirror.TotalEquityUsdt);
        mirror.CurveCount = 0;
        for (u32 k = 0; k < 24; k++)
            EngineDetail::PushEquityPoint(&mirror, mirror.TotalEquityUsdt, mirror.InitialEquityUsdt);

        EngineDetail::SyncLocalizedEngineNames(eng);
        SaveEngineState(eng);
        EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("实盘镜像已同步"), S("MIRROR LEDGER SYNCED")),
                                EngineDetail::PickLang(eng, S("已将 OKX 只读现货与合约持仓克隆至本地镜像账本。"),
                                                       S("Cloned read-only OKX holdings & positions into local mirror ledger.")));
    }

    void ResetSandboxLedger(EngineState* eng, f64 initialUsdt, u64 nowSec)
    {
        (void)nowSec;
        PaperLedger& sb = eng->Ledgers[(u8)LedgerKind::Sandbox];
        const u64 nextOrd = sb.NextOrderId > 5001 ? sb.NextOrderId : 5001;
        memset(&sb, 0, sizeof(PaperLedger));
        sb.Kind = LedgerKind::Sandbox;
        SStr_Copy(sb.Name, LedgerDisplayName(LedgerKind::Sandbox, eng->Language));
        sb.InitialEquityUsdt = EngineDetail::Max64(100.0, initialUsdt);
        sb.CashUsdt = sb.InitialEquityUsdt;
        sb.NextOrderId = nextOrd;
        sb.NextPositionId = 1;
        sb.TableRevision = 1;
        for (u32 k = 0; k < 24; k++)
            EngineDetail::PushEquityPoint(&sb, sb.InitialEquityUsdt, sb.InitialEquityUsdt);
        EngineDetail::RefreshLedgerValuation(eng, &sb);
        SaveEngineState(eng);
        EngineDetail::PushToast(eng, 1, EngineDetail::PickLang(eng, S("沙盒账本已重置"), S("SANDBOX RESET")),
                                EngineDetail::PickLang(eng, S("独立虚拟沙盒账本已恢复为初始 USDT 资金。"),
                                                       S("Standalone virtual ledger reset to initial USDT capital.")));
    }
} // namespace Trade
