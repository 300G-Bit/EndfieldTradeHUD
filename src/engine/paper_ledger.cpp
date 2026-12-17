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
            return (std::isfinite(ord.LockedCash) && ord.LockedCash > 0.0) ? ord.LockedCash : 0.0;
        }

        i32 FindLedgerPositionIndex(const PaperLedger& ledger, const SChar* instId, InstType type)
        {
            if (!instId || !instId[0]) return -1;
            for (u32 i = 0; i < ledger.PositionCount; i++)
            {
                if (ledger.Positions[i].Type == type && SStr_Compare(ledger.Positions[i].InstId, instId) == 0) return (i32)i;
            }
            return -1;
        }

        f64 HeldSpotQty(const PaperLedger& ledger, const SChar* instId)
        {
            f64 held = 0.0;
            for (u32 i = 0; i < ledger.PositionCount; i++)
            {
                if (ledger.Positions[i].Type == InstType::Spot && SStr_Compare(ledger.Positions[i].InstId, instId) == 0)
                    held += ledger.Positions[i].Quantity;
            }
            return held;
        }

        f64 ReservedSpotSellQty(const PaperLedger& ledger, const SChar* instId, u64 excludeOrderId)
        {
            f64 reserved = 0.0;
            for (u32 i = 0; i < ledger.OpenOrderCount; i++)
            {
                const PaperOrder& o = ledger.OpenOrders[i];
                if (o.OrderId == excludeOrderId) continue;
                if (o.Type == InstType::Spot && o.Side == OrderSide::Sell && SStr_Compare(o.InstId, instId) == 0) reserved += o.Quantity;
            }
            return reserved;
        }

        f64 ReservedSwapReduceOnlyQty(const PaperLedger& ledger, const SChar* instId, OrderSide closeSide, u64 excludeOrderId)
        {
            f64 reserved = 0.0;
            for (u32 i = 0; i < ledger.OpenOrderCount; i++)
            {
                const PaperOrder& o = ledger.OpenOrders[i];
                if (o.OrderId == excludeOrderId) continue;
                if (o.Type == InstType::Swap && o.ReduceOnly && o.Side == closeSide && SStr_Compare(o.InstId, instId) == 0)
                    reserved += o.Quantity;
            }
            return reserved;
        }

        bool HasPositionSlotForOrder(const PaperLedger& ledger, const SChar* instId, InstType type, OrderSide side, bool reduceOnly,
                                     bool countOpenOrders, u64 excludeOrderId)
        {
            if (FindLedgerPositionIndex(ledger, instId, type) >= 0) return true;
            if (reduceOnly || (type == InstType::Spot && side == OrderSide::Sell)) return true;

            u32 usedSlots = ledger.PositionCount;
            if (countOpenOrders)
            {
                for (u32 i = 0; i < ledger.OpenOrderCount; i++)
                {
                    const PaperOrder& o = ledger.OpenOrders[i];
                    if (o.OrderId == excludeOrderId) continue;
                    if (o.ReduceOnly || (o.Type == InstType::Spot && o.Side == OrderSide::Sell)) continue;
                    if (o.Type == type && SStr_Compare(o.InstId, instId) == 0) continue;
                    if (FindLedgerPositionIndex(ledger, o.InstId, o.Type) >= 0) continue;

                    bool duplicateSym = false;
                    for (u32 prev = 0; prev < i; prev++)
                    {
                        const PaperOrder& po = ledger.OpenOrders[prev];
                        if (po.OrderId == excludeOrderId) continue;
                        if (po.ReduceOnly || (po.Type == InstType::Spot && po.Side == OrderSide::Sell)) continue;
                        if (po.Type == o.Type && SStr_Compare(po.InstId, o.InstId) == 0)
                        {
                            duplicateSym = true;
                            break;
                        }
                    }
                    if (!duplicateSym) usedSlots++;
                }
            }
            return usedSlots < MaxPositions;
        }

        f64 ComputeRestingOrderLock(const EngineState* eng, const PaperLedger& ledger, const PaperOrder& ord, u64 excludeOrderId)
        {
            if (ord.ReduceOnly || ord.Price <= 0.0 || ord.Quantity <= 0.0) return 0.0;
            const f64 notional = ord.Price * ord.Quantity;
            const f64 makerFeeRate = Max64(0.0, LookupFeeRate(eng, ord.Type, true));
            const f64 makerFee = notional * makerFeeRate;

            if (ord.Type == InstType::Spot)
            {
                return (ord.Side == OrderSide::Buy) ? (notional + makerFee) : 0.0;
            }

            const f64 lev = Max64(1.0, ord.Leverage);
            const PosSide orderDir = (ord.Side == OrderSide::Buy) ? PosSide::Long : PosSide::Short;
            const i32 posIdx = FindLedgerPositionIndex(ledger, ord.InstId, InstType::Swap);
            if (posIdx < 0)
            {
                return (notional / lev) + makerFee;
            }

            const PaperPosition& p = ledger.Positions[posIdx];
            if (p.Side == orderDir)
            {
                const f64 newTotalMargin = (p.AvgEntry * p.Quantity + notional) / lev;
                const f64 deltaMargin = Max64(0.0, newTotalMargin - p.MarginUsed);
                return deltaMargin + makerFee;
            }

            // Opposite-side SWAP resting order: offset closing portion against uncovered opposite position qty
            f64 priorOppQty = 0.0;
            for (u32 i = 0; i < ledger.OpenOrderCount; i++)
            {
                const PaperOrder& o = ledger.OpenOrders[i];
                if (o.OrderId == excludeOrderId || o.OrderId == ord.OrderId) continue;
                if (o.Type == InstType::Swap && o.Side == ord.Side && SStr_Compare(o.InstId, ord.InstId) == 0) priorOppQty += o.Quantity;
            }
            const f64 availCover = Max64(0.0, p.Quantity - priorOppQty);
            const f64 closePart = Min64(ord.Quantity, availCover);
            const f64 excessFlipQty = Max64(0.0, ord.Quantity - closePart);

            if (excessFlipQty <= 1e-9)
            {
                const f64 releasedMargin = p.MarginUsed * (closePart / Max64(1e-9, p.Quantity));
                const f64 estPnl = (p.Side == PosSide::Long) ? (ord.Price - p.AvgEntry) * closePart : (p.AvgEntry - ord.Price) * closePart;
                const f64 closeProceeds = Max64(0.0, releasedMargin + estPnl);
                return Max64(0.0, makerFee - closeProceeds);
            }
            return (ord.Price * excessFlipQty) / lev + makerFee;
        }

        f64 ComputeImmediateCashNeeded(const PaperLedger& ledger, InstType type, const SChar* instId, OrderSide side, f64 execPx, f64 qty,
                                       f64 leverage, f64 feeUsdt, bool reduceOnly)
        {
            if (execPx <= 0.0 || qty <= 0.0) return 0.0;
            if (type == InstType::Spot)
            {
                if (side == OrderSide::Buy) return reduceOnly ? 0.0 : (execPx * qty + Max64(0.0, feeUsdt));
                return Max64(0.0, feeUsdt - execPx * qty);
            }

            const f64 lev = Max64(1.0, leverage);
            const PosSide orderDir = (side == OrderSide::Buy) ? PosSide::Long : PosSide::Short;
            const i32 posIdx = FindLedgerPositionIndex(ledger, instId, InstType::Swap);
            if (posIdx < 0)
            {
                return reduceOnly ? 0.0 : ((execPx * qty) / lev + Max64(0.0, feeUsdt));
            }

            const PaperPosition& p = ledger.Positions[posIdx];
            if (p.Side == orderDir)
            {
                if (reduceOnly) return 0.0;
                const f64 newTotalMargin = (p.AvgEntry * p.Quantity + execPx * qty) / lev;
                const f64 deltaMargin = newTotalMargin - p.MarginUsed;
                return Max64(0.0, deltaMargin + feeUsdt);
            }

            const f64 closeQty = Min64(p.Quantity, qty);
            const f64 releasedMargin = p.MarginUsed * (closeQty / Max64(1e-9, p.Quantity));
            const f64 rawPnl = (p.Side == PosSide::Long) ? (execPx - p.AvgEntry) * closeQty : (p.AvgEntry - execPx) * closeQty;
            const f64 remFlip = reduceOnly ? 0.0 : Max64(0.0, qty - closeQty);
            const f64 flipMargin = (execPx * remFlip) / lev;
            const f64 effFee = reduceOnly ? (feeUsdt * (closeQty / Max64(1e-12, qty))) : feeUsdt;
            return Max64(0.0, flipMargin + effFee - (releasedMargin + rawPnl));
        }

        void ReconcileOpenOrdersForInstrument(EngineState* eng, PaperLedger* ledger, const SChar* instId, InstType type)
        {
            if (!eng || !ledger || !instId || !instId[0]) return;

            auto removeOpenOrderAt = [&](u32 idx)
            {
                ledger->CashUsdt += OrderLockedCash(ledger->OpenOrders[idx]);
                for (u32 k = idx + 1; k < ledger->OpenOrderCount; k++)
                    ledger->OpenOrders[k - 1] = ledger->OpenOrders[k];
                ledger->OpenOrderCount--;
            };

            if (type == InstType::Spot)
            {
                const f64 held = HeldSpotQty(*ledger, instId);
                f64 coveredSell = 0.0;
                u32 i = 0;
                while (i < ledger->OpenOrderCount)
                {
                    PaperOrder& o = ledger->OpenOrders[i];
                    if (o.Type != InstType::Spot || o.Side != OrderSide::Sell || SStr_Compare(o.InstId, instId) != 0)
                    {
                        i++;
                        continue;
                    }
                    const f64 room = Max64(0.0, held - coveredSell);
                    if (room <= 1e-7)
                    {
                        removeOpenOrderAt(i);
                        continue;
                    }
                    if (o.Quantity > room + 1e-7) o.Quantity = room;
                    coveredSell += o.Quantity;
                    i++;
                }
                return;
            }

            // SWAP: 1. Trim or cancel orphaned ReduceOnly orders
            const i32 posIdx = FindLedgerPositionIndex(*ledger, instId, InstType::Swap);
            f64 coveredReduce = 0.0;
            u32 i = 0;
            while (i < ledger->OpenOrderCount)
            {
                PaperOrder& o = ledger->OpenOrders[i];
                if (o.Type != InstType::Swap || !o.ReduceOnly || SStr_Compare(o.InstId, instId) != 0)
                {
                    i++;
                    continue;
                }
                if (posIdx < 0)
                {
                    removeOpenOrderAt(i);
                    continue;
                }
                const PaperPosition& p = ledger->Positions[posIdx];
                const OrderSide validCloseSide = (p.Side == PosSide::Long) ? OrderSide::Sell : OrderSide::Buy;
                if (o.Side != validCloseSide)
                {
                    removeOpenOrderAt(i);
                    continue;
                }
                const f64 room = Max64(0.0, p.Quantity - coveredReduce);
                if (room <= 1e-7)
                {
                    removeOpenOrderAt(i);
                    continue;
                }
                if (o.Quantity > room + 1e-7) o.Quantity = room;
                coveredReduce += o.Quantity;
                i++;
            }

            // SWAP: 2. Ensure remaining non-ReduceOnly open orders stay fully collateralized if opposite position shrank
            i = 0;
            while (i < ledger->OpenOrderCount)
            {
                PaperOrder& o = ledger->OpenOrders[i];
                if (o.Type != InstType::Swap || o.ReduceOnly || SStr_Compare(o.InstId, instId) != 0)
                {
                    i++;
                    continue;
                }
                const f64 reqLock = ComputeRestingOrderLock(eng, *ledger, o, o.OrderId);
                const f64 curLock = OrderLockedCash(o);
                if (reqLock > curLock + 1e-4)
                {
                    const f64 extra = reqLock - curLock;
                    if (extra <= ledger->CashUsdt + 1e-4)
                    {
                        ledger->CashUsdt = Max64(0.0, ledger->CashUsdt - extra);
                        o.LockedCash = reqLock;
                    }
                    else
                    {
                        removeOpenOrderAt(i);
                        continue;
                    }
                }
                i++;
            }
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
                    // Maintenance margin ~ 0.5% (capped at 50% of 1/lev so EstLiqPrice stays strictly inside bankruptcy at all leverages)
                    const f64 initMarginRate = 1.0 / lev;
                    const f64 mmr = Min64(0.005, initMarginRate * 0.5);
                    const f64 maintFactor = Max64(0.0001, initMarginRate - mmr);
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
            if (fillPx <= 0.0 || qty <= 1e-9) return;
            const f64 lev = ord->Type == InstType::Spot ? 1.0 : Max64(1.0, ord->Leverage);

            const i32 existingIdx = FindLedgerPositionIndex(*ledger, ord->InstId, ord->Type);

            if (ord->Type == InstType::Spot)
            {
                if (ord->Side == OrderSide::Buy)
                {
                    if (ord->ReduceOnly) return;
                    if (existingIdx < 0 && ledger->PositionCount >= MaxPositions) return;

                    const f64 cost = fillPx * qty + ord->FeeUsdt;
                    ledger->CashUsdt -= cost;
                    if (existingIdx >= 0)
                    {
                        PaperPosition& p = ledger->Positions[existingIdx];
                        const f64 totalQty = p.Quantity + qty;
                        p.AvgEntry = (p.AvgEntry * p.Quantity + fillPx * qty) / totalQty;
                        p.Quantity = totalQty;
                        p.UnamortizedOpenFee += ord->FeeUsdt;
                        if (ord->TpPrice > 0.0) p.TpPrice = ord->TpPrice;
                        if (ord->SlPrice > 0.0) p.SlPrice = ord->SlPrice;
                    }
                    else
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
                        p.UnamortizedOpenFee = ord->FeeUsdt;
                    }
                    ord->RealizedPnl = 0.0;
                }
                else // SPOT Sell
                {
                    if (existingIdx < 0) return;
                    PaperPosition& p = ledger->Positions[existingIdx];
                    const f64 closeQty = Min64(p.Quantity, qty);
                    if (closeQty <= 1e-9) return;

                    if (closeQty + 1e-9 < qty)
                    {
                        ord->FeeUsdt *= (closeQty / qty);
                        ord->Quantity = closeQty;
                    }

                    const f64 posCloseFrac = closeQty / Max64(1e-12, p.Quantity);
                    const f64 entryFeeShare = p.UnamortizedOpenFee * posCloseFrac;
                    p.UnamortizedOpenFee = Max64(0.0, p.UnamortizedOpenFee - entryFeeShare);

                    const f64 grossProceeds = closeQty * fillPx;
                    const f64 pnl = (fillPx - p.AvgEntry) * closeQty - ord->FeeUsdt - entryFeeShare;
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
                    ReconcileOpenOrdersForInstrument(eng, ledger, ord->InstId, InstType::Spot);
                }
            }
            else // SWAP (Net-mode perpetual futures)
            {
                const PosSide orderDir = (ord->Side == OrderSide::Buy) ? PosSide::Long : PosSide::Short;
                if (existingIdx < 0)
                {
                    if (ord->ReduceOnly || ledger->PositionCount >= MaxPositions) return;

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
                    p.UnamortizedOpenFee = ord->FeeUsdt;
                    ord->RealizedPnl = 0.0;
                }
                else
                {
                    PaperPosition& p = ledger->Positions[existingIdx];
                    if (p.Side == orderDir)
                    {
                        if (ord->ReduceOnly) return;

                        // Add to same-side position with atomic whole-position re-margining
                        const f64 newQty = p.Quantity + qty;
                        const f64 newNotional = p.AvgEntry * p.Quantity + fillPx * qty;
                        const f64 newAvgEntry = newNotional / newQty;
                        f64 targetLev = lev;
                        f64 newTotalMargin = newNotional / targetLev;
                        f64 deltaMargin = newTotalMargin - p.MarginUsed;

                        // Fallback to blended effective leverage only if a resting limit order lacks free cash to lower whole-position lev
                        if (deltaMargin + ord->FeeUsdt > ledger->CashUsdt + 1e-4)
                        {
                            const f64 addMargin = (fillPx * qty) / lev;
                            newTotalMargin = p.MarginUsed + addMargin;
                            targetLev = Max64(1.0, newNotional / Max64(1e-9, newTotalMargin));
                            deltaMargin = addMargin;
                        }

                        ledger->CashUsdt -= (deltaMargin + ord->FeeUsdt);
                        p.AvgEntry = newAvgEntry;
                        p.Quantity = newQty;
                        p.Leverage = targetLev;
                        p.MarginUsed = newTotalMargin;
                        p.UnamortizedOpenFee += ord->FeeUsdt;
                        if (ord->TpPrice > 0.0) p.TpPrice = ord->TpPrice;
                        if (ord->SlPrice > 0.0) p.SlPrice = ord->SlPrice;
                        ord->RealizedPnl = 0.0;
                    }
                    else
                    {
                        // Reduce or flip opposite-side position with pro-rata entry & flip fee split
                        const f64 closeQty = Min64(p.Quantity, qty);
                        if (closeQty <= 1e-9) return;

                        if (ord->ReduceOnly && closeQty + 1e-9 < qty)
                        {
                            ord->FeeUsdt *= (closeQty / qty);
                            ord->Quantity = closeQty;
                        }

                        const f64 effOrderQty = ord->Quantity;
                        const f64 posCloseFrac = closeQty / Max64(1e-12, p.Quantity);
                        const f64 ordCloseFrac = closeQty / Max64(1e-12, effOrderQty);
                        const f64 releasedMargin = p.MarginUsed * posCloseFrac;
                        const f64 entryFeeShare = p.UnamortizedOpenFee * posCloseFrac;
                        const f64 closeExitFee = ord->FeeUsdt * ordCloseFrac;
                        const f64 flipOpenFee = Max64(0.0, ord->FeeUsdt - closeExitFee);
                        const f64 rawPnl = (p.Side == PosSide::Long) ? (fillPx - p.AvgEntry) * closeQty : (p.AvgEntry - fillPx) * closeQty;
                        const f64 netClosePnl = rawPnl - closeExitFee - entryFeeShare;

                        ledger->CashUsdt += releasedMargin + rawPnl - ord->FeeUsdt;
                        ledger->RealizedPnlUsdt += netClosePnl;
                        ord->RealizedPnl = netClosePnl;
                        ledger->ClosedTrades++;
                        if (netClosePnl > 0.0) ledger->WinningTrades++;

                        p.Quantity -= closeQty;
                        p.MarginUsed = Max64(0.0, p.MarginUsed - releasedMargin);
                        p.UnamortizedOpenFee = Max64(0.0, p.UnamortizedOpenFee - entryFeeShare);

                        const f64 remFlip = ord->ReduceOnly ? 0.0 : Max64(0.0, effOrderQty - closeQty);
                        if (p.Quantity <= 1e-7)
                        {
                            if (remFlip > 1e-7)
                            {
                                const f64 flipMargin = (fillPx * remFlip) / lev;
                                if (flipMargin <= ledger->CashUsdt + 1e-4)
                                {
                                    ledger->CashUsdt -= flipMargin;
                                    p.Side = orderDir;
                                    p.Quantity = remFlip;
                                    p.AvgEntry = fillPx;
                                    p.MarkPrice = fillPx;
                                    p.Leverage = lev;
                                    p.MarginUsed = flipMargin;
                                    p.TpPrice = ord->TpPrice;
                                    p.SlPrice = ord->SlPrice;
                                    p.UnamortizedOpenFee = flipOpenFee;
                                }
                                else
                                {
                                    ledger->CashUsdt += flipOpenFee;
                                    ord->FeeUsdt = closeExitFee;
                                    ord->Quantity = closeQty;
                                    for (u32 k = (u32)existingIdx + 1; k < ledger->PositionCount; k++)
                                        ledger->Positions[k - 1] = ledger->Positions[k];
                                    ledger->PositionCount--;
                                }
                            }
                            else
                            {
                                for (u32 k = (u32)existingIdx + 1; k < ledger->PositionCount; k++)
                                    ledger->Positions[k - 1] = ledger->Positions[k];
                                ledger->PositionCount--;
                            }
                        }
                        ReconcileOpenOrdersForInstrument(eng, ledger, ord->InstId, InstType::Swap);
                    }
                }
            }

            if (ledger->CashUsdt < 0.0 && ledger->CashUsdt > -1e-3) ledger->CashUsdt = 0.0;
            ledger->TotalFeesUsdt += ord->FeeUsdt;
            ledger->TableRevision++;
            RefreshLedgerValuation(eng, ledger);
        }

        void LiquidateSwapPositionAt(EngineState* eng, PaperLedger* ledger, u32 posIdx, f64 execPx, f64 tickSize, u64 nowSec)
        {
            if (!eng || !ledger || posIdx >= ledger->PositionCount) return;
            const PaperPosition p = ledger->Positions[posIdx];
            const f64 rawLoss = (p.Side == PosSide::Long) ? (p.AvgEntry - execPx) * p.Quantity : (execPx - p.AvgEntry) * p.Quantity;
            const f64 maxRemMargin = Max64(0.0, p.MarginUsed - Max64(0.0, rawLoss));
            const f64 takerRate = Max64(0.0, LookupFeeRate(eng, InstType::Swap, false));
            const f64 liqFee = Min64(maxRemMargin, execPx * p.Quantity * takerRate);
            const f64 refundMargin = Max64(0.0, maxRemMargin - liqFee);
            const f64 netLiqPnl = refundMargin - p.MarginUsed - p.UnamortizedOpenFee;

            ledger->CashUsdt += refundMargin;
            if (ledger->CashUsdt < 0.0) ledger->CashUsdt = 0.0;
            ledger->RealizedPnlUsdt += netLiqPnl;
            ledger->TotalFeesUsdt += liqFee;
            ledger->ClosedTrades++;

            for (u32 k = posIdx + 1; k < ledger->PositionCount; k++)
                ledger->Positions[k - 1] = ledger->Positions[k];
            ledger->PositionCount--;

            ReconcileOpenOrdersForInstrument(eng, ledger, p.InstId, InstType::Swap);

            PaperOrder liqOrd = {};
            liqOrd.OrderId = ledger->NextOrderId++;
            SStr_Copy(liqOrd.InstId, p.InstId);
            liqOrd.Type = InstType::Swap;
            liqOrd.Side = (p.Side == PosSide::Long) ? OrderSide::Sell : OrderSide::Buy;
            liqOrd.OrdType = OrderType::Market;
            liqOrd.Source = OrderSource::Liquidation;
            liqOrd.Price = execPx;
            liqOrd.FilledPrice = execPx;
            liqOrd.Quantity = p.Quantity;
            liqOrd.Leverage = p.Leverage;
            liqOrd.ReduceOnly = true;
            liqOrd.FeeUsdt = liqFee;
            liqOrd.RealizedPnl = netLiqPnl;
            liqOrd.Status = OrderStatus::Filled;
            liqOrd.CreatedSec = nowSec;
            RecordFill(ledger, liqOrd);

            if (eng->Mode == TradingMode::Sim)
            {
                SChar msg[160], pxBuf[32];
                FormatPrice(pxBuf, 32, execPx, tickSize);
                if (eng->Language == UiLang::EnUS)
                    SStr_Format(msg, S("%s %s %.0fx liquidated @ %s USDT (isolated margin capped)"), p.InstId,
                                p.Side == PosSide::Long ? S("LONG") : S("SHORT"), p.Leverage, pxBuf);
                else
                    SStr_Format(msg, S("%s %s %.0fx 于标记价 %s USDT 触发强制平仓（损失上限已锁定为仓位保证金）"), p.InstId,
                                p.Side == PosSide::Long ? S("多单") : S("空单"), p.Leverage, pxBuf);
                PushToast(eng, 4, PickLang(eng, S("触发强制平仓"), S("POSITION LIQUIDATED")), msg);
            }
        }
    } // namespace EngineDetail

    void ResetSimLedger(EngineState* eng, f64 initialUsdt, u64 nowSec)
    {
        (void)nowSec;
        if (!eng) return;
        f64 clamped = std::isfinite(initialUsdt) ? initialUsdt : 100000.0;
        if (clamped < 1.0) clamped = 1.0;
        if (clamped > 1000000000000.0) clamped = 1000000000000.0;

        eng->Prefs.SimInitialUsdt = clamped;
        eng->Confirm = {};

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
